# 코드 설계 — 주소 검증 게이트웨이

- **대상**: ASSM Tunnel Manager (packetresult-cmd/NetworkTunneling)
- **작성일**: 2026-10-13
- **성격**: 구현 설계. [보안 기획서](SECURITY-DESIGN.md)의 "주소 검증 게이트웨이 + 트래픽 계량"을 **기존 코드베이스 규약 안에서** 실제 코드로 어떻게 넣을지 정한다.
- **불변 규약 (기존 레포 준수)**: Win32 + Winsock2만 사용, **외부 라이브러리 없음**, 정적 링크, 소스는 `src/*.c` **평면(flat)** 배치(CMake가 `src/*.c`만 glob), 전역 옵션 구조체 `Opts O`, 명령은 `commands.h` 선언 + `cli.c` `dispatch()` 분배 + `menu.c` 대화형 항목.

---

## 0. 요약

새 명령 `gateway` 하나와 평면 모듈 `guard_*.c` 묶음을 추가한다. 게이트웨이는 **플레이어 포트 앞단의 유저스페이스 프로세스**로, `recvfrom → 검증 → sendto` 루프를 돈다. 검증을 통과(왕복 완료)한 소스만 **기존 WinNAT DNAT/터널로 흘린다**. 특정 게임에 특화되지 않도록 **generic 검증이 토대**이고, per-game 모듈은 플러그인으로 얹는다(없으면 generic fallback). 모든 패킷을 만지므로 **계량(§6)·레이트리밋**을 같은 루프에서 저비용으로 처리한다.

핵심 설계 원칙 3가지(보안·법률·BM이 공통으로 요구):
1. **콘텐츠 비열람·무저장**: 검증은 헤더/핸드셰이크/왕복 관찰만 본다. 페이로드를 파싱·저장하지 않는다(통신비밀보호법·개인정보보호법 완화, [BM](BUSINESS-MODEL.md) 법률 설계와 정합).
2. **generic 우선**: 게임 프로토콜을 몰라도 동작. per-game은 옵션 강화.
3. **계량이 과금의 훅**: 세션·포트·방향별 바이트가 [과금 모델](PRICING.md)의 청구 단위이자 Free 상한(cap) enforce 지점.

---

## 1. 기존 코드와의 접점 (재사용 · 삽입)

| 지점 | 기존 코드 | 변경 |
|---|---|---|
| **재사용: A2S 챌린지** | `src/cmd_verify.c` — `if (n>=9 && resp[4]==0x41) { memcpy(req+25, resp+5, 4); reqlen=29; }` | Source 엔진 왕복 검증 로직을 `game_source.c`로 **추출·공유** |
| **삽입: 데이터 경로** | `src/cmd_vps.c` — `Add-NetNatStaticMapping`(DNAT) | DNAT 대상을 **게이트웨이 리슨 포트**로 돌림(플레이어 → 게이트웨이 → DNAT/터널) |
| **명령 추가** | `src/cli.c` `dispatch()`, `src/menu.c`, `src/commands.h` | `gateway` 명령 1개 추가 |
| **옵션 추가** | `src/common.h` `Opts`, `src/cli.c` `parse_opts()` | 게이트웨이 설정 필드/플래그 |
| **상태 노출** | `vps-status`(`cmd_vps.c`) | 게이트웨이 세션 수·드롭·사용량 출력 추가 |

> **빌드 주의(교차 점검에서 발견)**: [보안 기획서 §8](SECURITY-DESIGN.md)은 `src/guard/` 디렉터리를 제안했지만, `CMakeLists.txt`는 `file(GLOB … src/*.c)`로 **하위 디렉터리를 포함하지 않는다.** 따라서 본 설계는 **평면 `src/guard_*.c`**로 둔다(빌드 변경 0). 디렉터리를 쓰려면 glob에 `src/guard/*.c`를 추가해야 하며, 이 경우 보안 기획서 §8과 본 문서를 함께 고쳐야 한다. → 평면 채택으로 두 문서를 일치시킴.

---

## 2. 모듈 구성 (평면, `src/`)

```
src/
  cmd_gateway.c   ← 명령 진입점: 설정 로드 → guard_run() 시작/정지
  guard.c/.h      ← 이벤트 루프(소켓 다중화), recvfrom→검증→sendto 디스패치
  guard_session.c ← 세션 테이블(해시맵), 상태 머신(UNVERIFIED/VERIFIED), 토큰버킷, 타임아웃
  guard_rl.c      ← 신규 소스 레이트리밋(서브넷 버킷) — generic UDP 누수를 묶는 핵심
  guard_meter.c   ← 계량(§6): 세션/포트/방향별 카운터, 롤링 윈도우, 로그 오프로드, cap enforce 훅
  gameproto.h     ← per-game 플러그인 인터페이스(함수 포인터)
  game_source.c   ← (옵션) Source/A2S 챌린지 — cmd_verify.c에서 추출
  game_raknet.c   ← (옵션, 후순위) Minecraft Bedrock
```
`assm.h`에 `guard.h`/`gameproto.h`를 추가 포함. 플랫폼 독립 로직(세션 테이블·토큰버킷·레이트리밋 계산)은 Winsock 호출과 분리해 **단위 테스트 가능**하게 둔다.

---

## 3. 핵심 자료구조 (초안)

```c
/* guard_session.h */
typedef enum { ST_UNVERIFIED = 0, ST_VERIFIED } sess_state;

typedef struct {               /* 소스별 토큰버킷 (pps/bps 제한) */
    double tokens, rate, burst;
    DWORD  last_ms;
} bucket;

typedef struct {
    unsigned ip;               /* src IPv4 (네트워크 바이트オーダー) */
    unsigned short port;       /* src port */
    unsigned short game_port;  /* 어느 공개 포트로 들어왔나 */
    unsigned char  proto;      /* IPPROTO_UDP / TCP */
    sess_state state;
    DWORD      last_seen_ms;
    bucket     tb;
    /* 계량(§6): 방향별 누적 */
    unsigned long long in_bytes, out_bytes, in_pkts, out_pkts;
    void      *game_ctx;       /* per-game 모듈 상태(옵션) */
} session;

/* 오픈 어드레싱 해시맵: key=(ip,port,game_port,proto) */
typedef struct { session *slots; size_t cap, used; } sess_table;
```

```c
/* 멀티테넌트 라우트 — 공유 IP + 포트 멀티플렉싱의 핵심(기본 설계).
 * 공개 리슨 포트(범위) → 해당 테넌트의 백엔드(WireGuard 피어)로 라우팅.
 * BYO-VPS      = 라우트 1개(모든 포트 → 자기 게임 PC) = 단일 테넌트(degenerate).
 * 관리형 공유 릴레이 = 라우트 N개(테넌트별 포트 범위 → 각 테넌트 터널).
 * 공인 IP는 소수만 쓰고 고객은 포트로 분리 → IP 조달 규제 회피(BUSINESS-MODEL §5). */
typedef struct {
    unsigned short pub_lo, pub_hi;        /* 이 테넌트에 배정된 공개 포트 범위 */
    unsigned char  proto;                 /* IPPROTO_UDP / TCP */
    char  backend_ip[32];                 /* 테넌트 WireGuard 터널 IP */
    unsigned short backend_port_base;     /* 포트 오프셋 매핑 시 기준 */
    char  game[16];                       /* per-game 모듈: generic|source|raknet */
    unsigned long long cap_bytes;         /* 테넌트/플랜 egress 상한(0=무제한) */
    unsigned tenant_id;
} route;

typedef struct {
    route *routes; size_t n_routes;       /* 공개 포트 → 테넌트 라우팅 테이블 */
    int   newsrc_per_sec_per_24;          /* 신규 소스 레이트리밋 */
    int   sess_timeout_ms;                /* 공격적 타임아웃(초 단위) */
    char  meter_dir[MAX_PATH];            /* 계량 로그 적재 위치 */
} guard_cfg;

route *route_for(guard_cfg *c, unsigned short pub_port, unsigned char proto);
```
> **기본값**: 공유 IP + 포트 멀티플렉싱. 하나의 공인 IP 뒤에서 고객은 **포트 범위로 분리**되고, 세션은 `route`로 테넌트를 찾는다. BYO-VPS는 라우트 1개짜리 특수 경우일 뿐, 동일 코드 경로를 쓴다. 전용 IP는 라우트를 전용 IP에 바인딩하는 **예외 옵션**이다.

---

## 4. 제어 흐름 (의사코드)

### 4.1 메인 루프 (UDP, generic)
```
guard_run(cfg):
  열기: 각 listen_udp 포트에 UDP 소켓, 백엔드로 보낼 소켓
  루프 (WSAPoll/select 다중화):
    pkt, pub_port = recvfrom(public_sock)       # 플레이어 → 게이트웨이
    rt = route_for(cfg, pub_port, UDP)          # 공개 포트 → 테넌트(멀티테넌트 라우팅)
    if !rt: drop; continue                      # 배정 안 된 포트
    s = session_find_or_new(table, src, pub_port, UDP)   # 세션 키에 공개 포트 포함
    meter_in(s, rt, len)                        # §6 카운터(테넌트별, 패킷당 로그 아님)
    switch s.state:
      UNVERIFIED:
        if !rl_allow_new_source(src):           # 서브넷 레이트리밋
            drop; continue
        game = proto_for(cfg.game)
        verdict = game ? game->on_packet(s, pkt)  # per-game 챌린지
                       : OBSERVE                   # generic: 양방향 관찰
        forward_min(s, pkt)                      # 최소 패킷만 백엔드로
      VERIFIED:
        if rt.cap_bytes && tenant_egress(rt) >= rt.cap_bytes: drop; continue  # 테넌트/플랜 cap
        if !bucket_take(&s.tb, len): drop; continue   # pps/bps 제한
        forward(s, rt.backend_ip, pkt)           # 그 테넌트의 백엔드로 포워딩
    # 백엔드 → 플레이어 역방향: recvfrom(backend_sock) → sendto(player)
    #   generic: 역방향 응답을 본 뒤 후속 정방향이 오면 VERIFIED 승격(양방향 관찰)
    meter_out(s, rlen)
  주기적: session_sweep(table, now)             # last_seen 초과 제거
           meter_roll(cfg.meter_dir)             # §6.4 롤링/오프로드
```

### 4.2 TCP (generic, 강함)
TCP는 3-way 핸드셰이크가 내장이라 **별도 accept 루프**로 처리: 게이트웨이가 `listen()`/`accept()`로 **핸드셰이크 완료된 연결만** 받고, 백엔드로 연결을 이어 양방향 relay. 위조 소스는 accept 단계에서 걸러진다. OS SYN cookie(§5)와 병행. 프로토콜 파싱 불필요 → 모든 TCP 게임 커버.

---

## 5. per-game 플러그인 인터페이스 (`gameproto.h`)

```c
typedef enum { GV_DROP, GV_OBSERVE, GV_VERIFY } gverdict;

typedef struct GameProto {
    const char *name;                                   /* "source","raknet" */
    int  (*on_new_source)(session *s);                  /* 챌린지 전송 트리거 등 */
    gverdict (*on_packet)(session *s, const unsigned char *buf, int len);
} GameProto;

const GameProto *proto_for(const char *name);  /* 없으면 NULL → generic */
```
- `game_source.c`: `cmd_verify.c`의 A2S 챌린지(`0x41` 응답→챌린지 숫자 echo) 로직을 **게이트웨이 측(서버 역할)**으로 재구성 — "챌린지를 올바로 되돌린 소스만 `GV_VERIFY`".
- 모듈이 NULL이면 §4.1의 generic 양방향 관찰로 동작 → **전 게임 지원 불변**.

---

## 6. 계량 연동 (보안 기획서 §6 매핑)

| §6 요구 | 코드 |
|---|---|
| 측정 2지점 (NIC 총유입 vs 게이트웨이 정상분) | NIC: IP Helper(`GetIfTable2`) 주기 폴링 / 게이트웨이: 세션 카운터 합 |
| 포트·세션·방향별 | `session.{in,out}_{bytes,pkts}` + 포트별 집계 |
| 롤링 윈도우(최근 N초 bps/pps) | 링버퍼 카운터, 급증 감지 |
| 패킷당 로그 금지 | `meter_in/out`은 **카운터 증가만**, 주기 flush |
| 로그 오프로드(§6.4) | append → atomic `rename(.sending)` → 전송 → **성공 확인 → 삭제**, 보관 상한(디스크 포화 방지) |
| 과금/상한 | `route.cap_bytes`(테넌트별) 초과 시 신규 포워딩 중단(Free cap enforce) → [PRICING](PRICING.md) |

---

## 7. 동시성 · 성능

- **MVP**: 단일 스레드 이벤트 루프(`WSAPoll`로 UDP/TCP 소켓 다중화). 가정용 서버 규모(수천~수만 pps)엔 충분.
- **확장**: IOCP 멀티스레드는 필요 시. 초고pps는 **본선 리눅스 데이터플레인(nftables/conntrack + XDP)**로 이전([보안 기획서 §4](SECURITY-DESIGN.md)) — 본 Windows 유저스페이스 설계의 범위 밖.
- 세션 테이블은 고정 용량 + LRU/타임아웃 축출로 메모리 상한(플러드 시 폭주 방지).

---

## 8. 설정 · CLI 연동

- `Opts`(또는 전용 `guard_cfg`)에 §3 필드 추가. `cli.c parse_opts()`에 옵션:
  `-gw-udp a,b` `-gw-tcp a,b` `-backend-ip` `-game source|raknet|generic` `-meter-dir` `-port-cap <bytes>` `-newsrc-rate <n>` `-sess-timeout <ms>`.
- `cli.c dispatch()`에 `if (!_stricmp(cmd,"gateway")) return cmd_gateway();`, `usage()`에 설명 1줄, `menu.c`에 항목 추가.
- **`vps-setup` 연동**: `cmd_vps.c`의 DNAT를 게이트웨이 리슨 포트로 향하게(플레이어 → 게이트웨이 → DNAT/터널). 기존 `-udp/-tcp` 포트 옵션 재사용.
- **자동화 연동(`enroll`/`agent`)**: 위 CLI 옵션을 사람이 입력하는 대신 **원격 설정으로 채워 기존 `cmd_*`를 호출**하는 오케스트레이션 레이어는 [자동화·웹 동작 설계](AUTOMATION-DESIGN.md). 본 게이트웨이(`guard_*`)·계량(`guard_meter.c`)이 그 대시보드·과금의 데이터 원천이다.

---

## 9. 빌드 · 의존성

- 새 소스는 `src/*.c` 평면이라 **CMake 변경 불필요**(glob 자동 포함).
- 추가 라이브러리 없음: Winsock(`ws2_32`, 이미 링크), IP Helper(`iphlpapi`, 이미 링크)로 계량까지 커버.
- 플랫폼 독립 로직(세션/버킷/레이트리밋)은 `#ifdef`로 Winsock과 분리해 호스트에서도 컴파일·테스트 가능하게.

---

## 10. 테스트 계획 (보안 기획서 §10과 정합)

- **단위**: 세션 테이블 삽입/축출, 토큰버킷 소비/회복, 레이트리밋 경계, 롤링 윈도우 — 플랫폼 독립부만 호스트에서.
- **통합(격리 랩)**: ① 실제 클라 정상 접속 통과 ② 위조 출발지 UDP → **백엔드 도달 0** ③ 응답 못 받는 소스 VERIFIED 미승격 ④ 단일 소스 고pps → 버킷 상한 제한 ⑤ 계량 수치 = 실제 전송량 대조.
- ⚠️ **합법 범위**: 공격 트래픽은 **본인 격리망에서 자기 게이트웨이 대상으로만**.

---

## 11. 구현 순서 (로드맵 매핑 — 세 문서 일치)

| 코드 단계 | 내용 | 보안 §9 | BM(M) |
|---|---|---|---|
| C-0 | passthrough 게이트웨이(검증 없이 recvfrom→sendto, TCP+UDP) | G-0 | M1 |
| C-1 | generic 토대(세션·TCP 핸드셰이크·UDP 양방향 관찰·신규소스 RL) | G-1 | M2 |
| C-2 | 계량(§6) + cap enforce 훅 | G-2 | M3 |
| C-3 | SYN cookie·공격적 타임아웃·소스 RL 통합 | G-3 | — |
| C-4 | `vps-status` 노출 + 스크러빙 연계 지점 | G-4 | M4 |
| C-5 | (옵션) per-game 모듈 — Source(A2S 재사용)부터 | G-5 | M5 |
| C-6 | (스케일) 리눅스 데이터플레인 이전 | G-6 | M6 |

---

## 12. 열린 결정사항

- **TCP 처리 방식**: 유저스페이스 accept-relay(MVP, 이식 쉬움) vs WFP 콜아웃(고성능·복잡). → MVP는 accept-relay.
- **IOCP 전환 시점**: 세션 수·pps가 단일 스레드 한계에 닿을 때.
- **Windows vs 리눅스 데이터플레인 분기**: 본선 전환 비용은 BM 리스크로 기록됨([BUSINESS-MODEL](BUSINESS-MODEL.md)).
- **콘텐츠 비열람 불변식**: per-game 모듈도 검증에 필요한 최소 바이트만 보고 저장 금지 — 코드 리뷰 체크리스트 항목으로 고정.

---

## 13. 구현 현황 (코드 ↔ 설계 대조)

현재 레포 구현(`src/guard*.c`, `src/game_source.c`, `src/cmd_gateway.c`)과 설계의 대조. 범위는 로드맵 **C-0~C-2 코어**다.

| 설계 항목 | 상태 | 비고 |
|---|---|---|
| 멀티테넌트 route(공개 포트→테넌트) | ✅ | `rt_match`. BYO=라우트 1개. 관리형 다중 라우트 **설정파일 로딩은 미구현** |
| UDP 왕복 중계(세션별 백엔드 소켓) | ✅ | `guard.c` |
| generic 양방향 관찰 승격 | ✅ | `saw_backend_reply` → VERIFIED |
| 신규 소스 레이트리밋(/24) | ✅ | `guard_rl.c` |
| 소스별 토큰버킷(pps) — UNVERIFIED 포함 | ✅ | **이 점검에서 UNVERIFIED 미제한 버그 발견·수정** |
| 세션 타임아웃 축출 | ✅ | `st_sweep` |
| TCP accept-relay(핸드셰이크 완료분만) | ✅ | 연결별 스레드 |
| 테넌트 egress cap enforce | ✅ | `meter_over_cap` |
| 계량: 세션·테넌트·방향 카운터 + 10초 집계 + 1시간 롤링 | ✅ | `guard_meter.c` |
| 계량: **NIC 2지점(총유입 vs 게이트웨이)** | ❌ 미구현 | `GetIfTable2` 폴링 필요 → 공격량(a−b) 탐지 (C-2 잔여) |
| 계량: **롤링 윈도우(최근 N초 bps/pps 급증)** | ❌ 미구현 | 누적 카운터만 (C-2 잔여) |
| 로그 오프로드 **전송→확인→삭제 + 보관상한** | ❌ 미구현 | 컨트롤 플레인 전제 → 현재 로컬 롤링까지만 |
| per-game **A2S airtight 강화** | 📋 인터페이스만 | `game_source`는 현재 OBSERVE(generic 위임) — C-5 |
| SYN cookie | OS 설정 | 코드 아님(SECURITY §5, VPS OS 설정) |
| `vps-status` 게이트웨이 통계 노출 | ❌ 미구현 | 게이트웨이가 상태를 공유 안 함 → 서비스화 후 (C-4) |
| 관리형 멀티테넌트 설정파일 로딩 | 📋 | `cmd_gateway`는 BYO 단일 라우트만(AUTOMATION BYO 우선) |
| `vps-setup` ↔ gateway 경로 배선 | ✅ | `vps-setup -gateway`: 커널 DNAT 생략 + 스플릿 터널 conf → gateway가 실제 데이터 경로(이전엔 DNAT가 우회) |
| enroll/agent 자동화·웹 컨트롤 플레인 | 📋 범위 밖 | [AUTOMATION-DESIGN](AUTOMATION-DESIGN.md)(별도 스택) |
| 리눅스 데이터플레인(XDP) | 📋 | C-6 |

**아직 실기(Windows VPS↔게임 PC) 동작 검증은 안 됨** — mingw-w64 크로스 빌드(경고 0)까지만 확인. 위조 UDP 드롭·왕복 승격·레이트리밋은 격리 랩 검증(§10)이 남았다.

### 정합성 리뷰에서 수정한 버그
코드 정밀 리뷰로 다음 실제 결함을 수정(설계 위반/런타임 버그):
1. **UNVERIFIED 소스 무제한 포워딩** → 토큰버킷을 미검증에도 적용(forward_min).
2. **UDP 리스너 블로킹** → 드레인 루프가 빈 큐에서 영구 블로킹(행). 넌블록(FIONBIO)으로.
3. **타임아웃 축출 재삽입 시 소켓/주소 유실** → `*ns = tmp`로 전 필드 보존(핸들 누수·세션 파손 제거).
4. **신규 세션 실패 경로의 오픈 어드레싱 체인 훼손** → 백엔드 소켓을 삽입 전 확보, 실패 시 미삽입.
5. **TCP relay 백엔드 포트 오류**(클라 임시포트 사용) → 리슨 포트로 연결.
6. **`g_stop` 미리셋** → Ctrl+C 후 재실행 시 즉시 종료되던 것 수정.
7. **RL(/24) 테이블 에이징 부재** → 서로 다른 /24 를 1024개 본 뒤 **모든 신규 소스 영구 거부**(정상 클라 차단)되던 것 수정. 바운드 프로브(16) + 유휴 슬롯 재활용 + 초기 슬롯 evict 로 영구 거부 제거.
8. **라우트 상한 초과 조용히 버림** → 경고 출력 추가.
9. **세션 타임아웃 축출 시 백엔드 소켓 미닫음(핸들 누수)** → 축출 경로(`remove_and_heal`)에서 `closesocket`. 장시간 운영 시 소켓 고갈로 이어지던 "영구" 성격의 누수 제거.
10. **세션 테이블 플러드 락아웃** → 포화 시 가장 오래된 **UNVERIFIED** 세션 축출(VERIFIED=검증된 플레이어 보호)로 정상 신규 접속이 막히지 않도록. 위조 플러드가 테이블을 점유하는 상황 완화.

남은 알려진 한계:
- TCP relay 스레드의 graceful drain(중지 시 소켓 정리 레이스)은 미구현(MVP).
- 백엔드 응답 디먹스가 O(세션수)(fd→세션 맵 없음) — 대량 세션 시 성능 저하(기능엔 영향 없음).
- RL evict 시 /24 스프레이 공격자가 정상 /24 버킷을 리셋시킬 여지(generic 한계; per-game·상단 방어로 보완).
- 라우트/리슨 포트 상한(라우트 32, 리슨 256).
