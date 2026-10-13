# 운영·테스트 가이드 — 주소 검증 게이트웨이

- **대상**: packetresult-cmd/NetworkTunneling 의 `gateway` 명령
- **작성일**: 2026-10-13
- **전제**: Windows 전용(Win32/Winsock). 현재 로드맵 **C-0~C-2 코어**이며 **실기 동작 검증은 미완**([CODE-DESIGN §13](CODE-DESIGN.md)). 지금은 BYO-VPS 단일 테넌트 경로로 동작(관리형 멀티테넌트 설정 로딩 미구현).

---

## 1. 토폴로지

```
[플레이어(임의 인터넷)]
   │  UDP/TCP → VPS 공개 IP:게임포트
   ▼
[VPS] assm-tunnel gateway   ← 리슨·검증(위조 드롭)·레이트리밋·계량
   │  검증 통과분만
   ▼  WireGuard 터널(VPS↔게임PC)
[게임 PC] 게임 서버(백엔드, 기본 10.8.0.2)
```

게이트웨이는 **VPS에서** 실행한다. 플레이어가 접속하는 공개 포트를 리슨하고, 왕복(또는 핸드셰이크)을 완료한 소스만 백엔드로 중계한다.

---

## 2. 빌드

```
# 리눅스 크로스(mingw-w64)
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake
cmake --build build            # -> build/assm-tunnel.exe

# Windows 네이티브(MSYS2/VS)
cmake -S . -B build && cmake --build build --config Release
```

---

## 3. 빠른 시작 — VPS · 게임 PC · 플레이어 (게이트웨이 모드)

전제: 공인 IP를 가진 Windows VPS 1대 + 집 게임 PC 1대. 둘 다 `assm-tunnel.exe` 준비, **관리자 권한**으로 실행.

### (1) VPS에서
```
# 1) WireGuard 없으면 설치
assm-tunnel.exe install-wireguard

# 2) 게이트웨이 모드로 구성 (커널 DNAT 생략 → 게이트웨이가 실제 경로 + 스플릿 터널 conf)
assm-tunnel.exe vps-setup -gateway -public-ip <VPS공인IP> -udp 7777,7778,27015 -tcp 27020
```
- `C:\ProgramData\ASSM-Tunnel\client-gamepc.conf` 가 생성된다 → **안전한 방법(RDP 클립보드/드라이브)으로 게임 PC에 복사**.
- 클라우드 방화벽(예: Azure NSG)에서 **UDP wg포트(기본 51820) + 게임 UDP/TCP 포트**를 인바운드 허용.
- 명령 끝에 실행할 `gateway ...` 명령이 그대로 안내된다.

### (2) 게임 PC에서
```
assm-tunnel.exe gamepc-install -config <복사한 client-gamepc.conf 경로>
assm-tunnel.exe gamepc-up        # 핸드셰이크·출구 IP 확인
```
그다음 **게임 서버를 평소대로 실행**(ARK 등). 게임 서버가 해당 포트로 리슨 중이어야 한다.

### (3) VPS로 돌아와 게이트웨이 실행
```
assm-tunnel.exe gateway -udp 7777,7778,27015 -tcp 27020 -backend-ip 10.8.0.2
```
- `10.8.0.2` = 게임 PC 터널 IP(= `vps-setup` 의 `-client-ip` 기본값).
- "게이트웨이 시작: UDP n포트, TCP m포트" 출력 후 포그라운드 유지(Ctrl+C 중지). 작업 스케줄러로 상주시켜도 된다.

### (4) 플레이어
게임에서 **`<VPS공인IP>:게임포트`** 로 평소처럼 접속. **별도 설치 없음**(이게 메시 VPN 대비 강점).

### 확인
- 접속 시 게이트웨이 콘솔에 세션 생성·정상 플레이. `meter.log` 에 10초마다 사용량.
- 위조 UDP 드롭은 격리 랩(§5)에서 실측.

> **딸깍 수준 요약**: 플레이어 = 딸깍(IP:포트). 운영자 = VPS 2단계(`vps-setup -gateway` → `gateway`) + 게임 PC 2단계(`gamepc-install` → `gamepc-up`) + conf 1회 복사. "가입 한 번 → 에이전트 딸깍" 전자동(enroll/agent)은 아직 미구현([AUTOMATION-DESIGN](AUTOMATION-DESIGN.md)).

> **일반(비게이트웨이) 모드**: `-gateway` 없이 `vps-setup` 하면 기존 커널 DNAT 방식(전체 터널, 방어 없음)이다. 방어 게이트웨이를 쓰려면 반드시 `-gateway`.

## 4. 게이트웨이 옵션 (상세)

```
assm-tunnel.exe gateway -udp 7777,7778,27015 -tcp 27020 -backend-ip 10.8.0.2 -game generic -cap 0
```

| 옵션 | 설명 | 기본 |
|---|---|---|
| `-udp a,b,..` | 방어할 공개 UDP 포트 | 7777,7778,27015 |
| `-tcp a,b,..` | 방어할 공개 TCP 포트 | 없음 |
| `-backend-ip <IP>` | 백엔드(게임 PC 터널 IP) | 10.8.0.2 |
| `-game generic\|source` | per-game 모듈(없으면 generic) | generic |
| `-cap <MB>` | 테넌트 egress 상한(0=무제한, Free 플랜 enforce) | 0 |

- **관리자 권한** 필요(매니페스트가 UAC 자동). 인자 없이 실행하면 메뉴 → `g) 게이트웨이`.
- **중지**: `Ctrl+C`. (진행 중 TCP 연결은 graceful drain 미구현이라 끊길 수 있음.)
- 내부 고정 상수(현재): 신규소스 20/초(/24), 세션 타임아웃 30초, VERIFIED 소스당 200pps. (옵션화는 TODO.)
- 용량 상한: 라우트 32, 리슨 포트 256, 세션 4096, RL /24 1024(에이징).

---

## 5. 테스트 (격리 랩) — ⚠️ 반드시 본인 격리망에서, 자기 게이트웨이 대상으로만

> 공격 트래픽 주입 테스트는 타 시스템 대상 금지. 자신의 VM/랩에서만.

랩 구성(권장): VM 2~3대 — ① 게이트웨이(VPS 역), ② 더미 백엔드(UDP echo), ③ 공격/정상 클라.

| # | 목적 | 방법 | 기대 결과 |
|---|---|---|---|
| A | **정상 접속 통과** | 실제 게임 클라(또는 `ncat -u <GW> 27015`)로 접속 | 플레이/에코 정상, 세션 VERIFIED 승격, 계량에 기록 |
| B | **위조 UDP 드롭(핵심)** | scapy로 랜덤 src IP UDP 플러드 주입(아래 예) | 백엔드 수신량 ≪ 주입량. /24당·세션당 레이트에서 묶임, 왕복 없는 소스는 플러드 못 함 |
| C | **왕복 검증** | 응답을 받지 못하는(한 방향) 소스 | VERIFIED 승격 안 됨 → pps 상한에 묶임 |
| D | **소스 레이트리밋** | 단일 소스 고pps | 토큰버킷 상한(200pps) 초과분 드롭 |
| E | **신규소스 RL** | 한 /24에서 다수 신규 소스 생성 | 초당 20개 초과 신규 소스 드롭 |
| F | **TCP** | 정상 TCP 접속 vs 위조 SYN | 핸드셰이크 완료분만 relay, 위조 SYN은 OS(SYN cookie, §5)에서 |
| G | **계량** | 트래픽 발생 후 로그 확인 | `C:\ProgramData\ASSM-Tunnel\meter.log` 에 10초마다 테넌트별 in/out 집계 1줄, 1시간마다 `meter-<ts>.log` 롤링 |

**도구 예시**
```
# 더미 UDP 백엔드(게임 PC 역, 에코)
ncat -u -l -k -p 27015 -e /bin/cat        # 또는 작은 파이썬 echo 서버

# 위조 소스 UDP 플러드(root, 격리망)  — scapy
from scapy.all import *
send(IP(src=RandIP(), dst="<GW_IP>")/UDP(dport=27015)/Raw("x"*64), count=5000, inter=0)

# 정상 클라
ncat -u <GW_IP> 27015
```

**리눅스에서 지금 할 수 있는 것**: 게이트웨이 코드는 Windows 전용이라 직접 실행 불가 → **Windows VM**에서 위 랩 권장. 리눅스 호스트에서는 플랫폼 독립 로직(세션 테이블·토큰버킷·RL)을 추출해 **단위 테스트**만 가능(현재 분리 안 됨 — TODO).

---

## 6. 운영

- **배포**: VPS에 exe 복사 → `vps-setup`으로 WireGuard/터널 구성 → `gateway` 실행. 서비스 상주화는 미구현이라 수동 실행 또는 작업 스케줄러 등록.
- **모니터링**: `meter.log`(테넌트별 egress=비용·과금 근거). 세션 수·드롭 통계의 `vps-status` 노출은 미구현(C-4).
- **egress cap**: `-cap <MB>`로 테넌트 egress 상한. 초과 시 신규 포워딩 중단(Free 플랜 enforce). 로그로 소비량 추적.
- **백엔드 확인**: `assm-tunnel verify -target 10.8.0.2 -query-port 27015` 로 게임 서버 응답 점검.

---

## 7. 트러블슈팅

| 증상 | 점검 |
|---|---|
| "UDP/TCP 포트 바인드 실패" | 포트 점유(다른 프로세스)·권한 → 관리자 실행, 충돌 포트 변경 |
| 플레이어가 접속 못 함 | 백엔드 응답 없으면 승격이 안 돼 pps 상한에 묶임 → 게임 PC 서버 실행·방화벽·WireGuard 핸드셰이크 확인(`verify`) |
| 재실행 시 즉시 종료 | 수정됨(`g_stop` 리셋). 구버전이면 최신 빌드 사용 |
| 메뉴에서 다시 실행 안 됨 | 위와 동일 — 최신 빌드 |

---

## 8. 알려진 한계 (운영 유의)

- **실기 검증 미완** — 위 랩 검증(§5) 전까지는 방어 동작이 코드상 설계대로일 뿐 실측되지 않음. `vps-setup -gateway` 경로도 mingw 빌드까지만 확인(Windows 실측 전).
- **볼류메트릭은 자체 불가** — 회선 포화는 상단 스크러빙 구매([SECURITY §7](SECURITY-DESIGN.md)).
- **미구현**: 관리형 멀티테넌트 설정 로딩, `vps-status` 통계, per-game A2S 강화, NIC 2지점·롤링윈도우 계량, 리눅스 데이터플레인([CODE-DESIGN §13](CODE-DESIGN.md)).
- **품질**: 백엔드 응답 디먹스 O(세션수), TCP 스레드 graceful drain 미구현.
