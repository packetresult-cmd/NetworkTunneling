# ARK Relay (Linux CLI)

고객 소유 **리눅스 VPS**를 중계 서버로 삼아, 공인 IP 없는 집 게임 PC의 **ARK 게임 포트만**
밖에서 접속 가능하게 만드는 CLI. Steam/EOS 서버 목록에는 VPS 공인 IP로 노출된다.

기존 Windows 도구(`assm-tunnel.exe`, 저장소 루트)의 `vps-*` 경로를 리눅스 + 단일
정적 바이너리 구조로 옮긴 것이다. 기획서 1·2단계(목록 노출 검증 → 리눅스 CLI)에 해당한다.

## 핵심: 부분 터널

```
[플레이어] ──► VPS 공인 IP:7777 ──(WireGuard)──► 게임 PC 10.8.0.2:7777
                  │  DNAT + MASQUERADE                 ▲
                  └── 게임 PC의 응답만 터널로 돌아감 ───┘

게임 PC의 웹/업데이트 등 나머지 트래픽은 집 회선으로 그대로 나간다.
```

- 게임 PC 쪽 WireGuard `AllowedIPs` 는 **서버 터널 주소 하나(/32)** 뿐이다. 그래서
  일반 트래픽은 터널을 타지 않는다(**T-01**).
- 중계 VPS나 라이선스 서버가 죽어도 **게임 서버만 안 보일 뿐, 집 PC 인터넷은 안 끊긴다**
  (**T-02 / L-01**). relay 터널은 라이선스에 의존하지 않는다.
- 공개 포트 ↔ 게임 PC 포트는 1:1 DNAT (**T-04**). 여러 PC(클러스터)는 피어별 포트
  배정으로 지원(**T-05**).

## 명령

| 명령 | 하는 일 |
|---|---|
| `relay setup` | WireGuard 키/인터페이스, nftables DNAT·SNAT, IP 포워딩, systemd 등록. **멱등**. |
| `relay add-peer` | 게임 PC 공개키 등록 + 게임 PC용 `.conf` 출력(부분 터널 설정). |
| `relay status` | 핸드셰이크, 포트별 패킷 수, 서비스·라이선스 상태. |
| `relay check` | 게임 서버 A2S 응답을 VPS 쪽에서 점검(피어 직접 + 공인 IP 경유). |
| `relay activate <키>` | 라이선스 키 등록(`ARK-XXXX-XXXX-XXXX`). *서버 검증은 3단계.* |
| `relay update` | 최신 버전 확인. *업데이트 서버는 3단계.* |
| `relay uninstall` | 규칙·서비스·인터페이스 제거. `--purge` 로 키·설정까지. |

모든 명령은 **종료 코드**(0 성공 / 1 실패 / 2 인자 오류)와 **`--json`** 을 지원한다.
`--dry-run` 으로 실제 실행 없이 적용될 내용을 미리 볼 수 있다. Windows 앱(기획 3단계)은
이 `--json` 출력을 읽는다.

## 빠른 시작

```bash
# 중계 VPS(새 Ubuntu 등)에서, root 로:
sudo ./install.sh                         # 의존 패키지 설치 + 바이너리 배치 + setup
#   또는 포트 지정:  sudo ./install.sh -public-ip 203.0.113.9 -udp 7777,7778,27015 -tcp 27020

# 클라우드 보안그룹/방화벽에서 UDP 51820(WireGuard)과 게임 포트를 연다.

# 게임 PC 공개키를 등록하고 게임 PC용 설정을 받는다:
sudo relay add-peer --name gamepc --pubkey <게임 PC WireGuard 공개키>

# 점검:
relay status
relay check
```

출력된 `.conf` 를 게임 PC의 WireGuard 로 가져가 터널을 켜고, ARK 실행 인자에
`MultiHome=10.8.0.2` 를 넣으면 서버가 VPS 공인 IP로 목록에 뜬다.

## 빌드

```bash
make            # build/relay (네이티브)
make static     # 배포용 정적 바이너리
make arm64      # aarch64 크로스 (gcc-aarch64-linux-gnu 필요)
make test       # 자체 점검(스텁 기반, 네트워크 미접촉)
```

외부 라이브러리 없음(C11 + POSIX). 런타임 의존은 `wireguard-tools`, `nftables`, `iproute2`
이며 `install.sh` 가 설치한다.

## 보안

- 서버 WireGuard 개인키는 `/etc/ark-relay/server.key`(0600, root 전용).
- 게임 PC 공개키만 등록한다. **게임 PC 개인키·VPS 비밀번호·SSH 키는 다루지도, 외부로
  보내지도 않는다**(L-02). `add-peer --genkey` 로 키를 즉석 생성할 경우에도 개인키는
  표준출력으로 한 번 보여줄 뿐 저장하지 않는다.
- nftables 는 전용 테이블 `ip ark_relay` 하나만 쓴다. `setup` 은 이 테이블을 통째로
  다시 쓰고(멱등), `uninstall` 은 이 테이블만 지운다(원상복구, X-03).

## 상태 / 경로

| 항목 | 위치 |
|---|---|
| 설정·피어 | `/etc/ark-relay/relay.conf` |
| 서버 키 | `/etc/ark-relay/server.key` (0600) · `server.pub` |
| 라이선스 토큰 | `/etc/ark-relay/token.json` |
| systemd 유닛 | `/etc/systemd/system/ark-relay.service` |
| IP 포워딩 | `/etc/sysctl.d/99-ark-relay.conf` |
| nftables 테이블 | `ip ark_relay` |

자세한 사용법은 [docs/USAGE.md](docs/USAGE.md).
