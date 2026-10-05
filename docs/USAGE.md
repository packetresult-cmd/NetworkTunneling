# 사용 가이드 (assm-tunnel.exe)

ARK 서버를 집 PC(게임 PC)에서 돌리면서 **외부 공개 IP는 VPS(Azure Windows)** 로 보이게 하는 WireGuard 전체 터널 도구입니다.

```
[플레이어] ──► VPS 공인 IP ──(WireGuard 10.8.0.0/24)──► 게임 PC(10.8.0.2)
                              게임 PC의 모든 IPv4 트래픽도 VPS 를 거쳐 나감
```

- 두 PC 모두 **Windows**, **관리자 권한**이 필요합니다. exe 를 실행하면 UAC 창이 자동으로 뜹니다.
- WireGuard 가 없으면 프로그램이 **자동 설치**합니다(공식 MSI, 서명 검증). 인터넷 연결이 필요합니다.
- 빌드 방법은 [BUILD.md](BUILD.md) 를 보세요.

## 실행 방법
- **메뉴 모드**: `assm-tunnel.exe` 더블클릭(인자 없음). 번호를 고르면 필요한 값을 물어봅니다.
- **명령 모드**: 관리자 PowerShell/cmd 에서 `assm-tunnel.exe <명령> [옵션]`. 자동화/스크립트에 적합합니다.
- `assm-tunnel.exe help` 로 전체 명령과 옵션을 볼 수 있습니다. 더블클릭으로 연 창은 끝나면 Enter 를 기다립니다.
- 종료 코드: `0` 성공, `1` 실패, `2` 인자 오류.

## 전체 흐름

### 1단계 — VPS (Azure Windows) 에서
```
assm-tunnel.exe vps-setup
```
수행 내용: WireGuard 서버 터널(`assm-gw`, 10.8.0.1), IP 포워딩, WinNAT(SNAT + 게임 포트 DNAT → 10.8.0.2), 방화벽, 키 생성, 게임 PC용 설정 파일 생성.

공인 IP 는 Azure 메타데이터로 자동 감지합니다. 안 되면 `-public-ip 20.1.2.3` 으로 지정하세요.
포트를 바꾸려면: `-udp 7777,7778,27015 -tcp 27020 -wg-port 51820`

그다음 **Azure 포털 → VM → 네트워킹 → 인바운드 포트 규칙**에서 UDP `51820` 과 게임 UDP 포트(기본 7777, 7778, 27015)를 허용하세요. (프로그램이 끝날 때 목록을 다시 알려줍니다.)

생성된 파일: `C:\ProgramData\ASSM-Tunnel\client-gamepc.conf` (**개인키 포함**)

### 2단계 — 설정 파일을 게임 PC 로 옮기기
RDP 클립보드/드라이브 리디렉션 등 안전한 방법으로 옮기세요. 메신저/메일 첨부는 피하고, 옮긴 뒤 임시 복사본은 지우세요.

### 3단계 — 게임 PC 에서
```
assm-tunnel.exe gamepc-install -config C:\경로\client-gamepc.conf   # 최초 1회
assm-tunnel.exe gamepc-up
```
`gamepc-up` 은 터널을 켜고 핸드셰이크(최대 30초)를 기다린 뒤 **출구 IP 가 VPS IP 와 같은지** 확인합니다. "성공" 메시지가 나온 뒤에 ARK 서버를 시작하세요.
핸드셰이크가 안 되면 Azure NSG 의 UDP 51820 과 VPS 에서 `vps-setup` 이 끝났는지 확인하세요. 인터넷이 끊겼다면 `gamepc-down` 으로 복구합니다.

ARK 실행 인자에 `MultiHome=10.8.0.2` 를 넣어야 서버가 터널 주소로 뜹니다. (제거할 때는 원래 값으로 되돌리세요.)

### 4단계 — 검증
```
# VPS 에서: 터널 + 게임 PC 방화벽 + 서버 쿼리 확인
assm-tunnel.exe verify -target 10.8.0.2

# 아무 외부 PC 에서: NSG + DNAT 확인 (+ Steam 서버 목록 등록 확인)
assm-tunnel.exe verify -target <VPS 공인IP>
assm-tunnel.exe verify -target <VPS 공인IP> -steam-key <Steam Web API 키>
```
Steam 목록에는 서버 시작 후 5~10분 뒤에 나타날 수 있습니다. 쿼리 포트 기본값은 27015(`-query-port` 로 변경).

## 평소 사용
| 하고 싶은 일 | 명령 |
|---|---|
| 서버 돌리기 전 터널 켜기 | `gamepc-up` |
| 서버를 안 돌릴 때 끄기(집 회선 복귀) | `gamepc-down` |
| 상태(서비스, 핸드셰이크, 출구 IP) | `gamepc-status` |
| VPS 상태(터널, NAT, 방화벽) | `vps-status` |

터널 서비스는 켜 두면 재부팅 후에도 자동으로 다시 켜집니다.

## 제거 (순서 중요)
1. **게임 PC 먼저**: `assm-tunnel.exe gamepc-uninstall` (`-keep-config` 로 설정 보존, `-force` 로 질문 생략)
2. ARK 실행 인자 `MultiHome` 을 원래 값으로 복구
3. **그다음 VPS**: `assm-tunnel.exe vps-uninstall` (`-purge` 키/설정 삭제, `-disable-routing` IP 포워딩 끔)
4. Azure 인바운드 규칙은 직접 삭제

VPS 를 먼저 지우면 게임 PC 의 인터넷이 끊깁니다. 프로그램이 이를 경고하고 확인을 묻습니다.

## 옵션 요약
| 옵션 | 기본값 | 쓰이는 명령 |
|---|---|---|
| `-config <경로>` | — | gamepc-install |
| `-public-ip <IP>` | 자동 감지 | vps-setup |
| `-wg-port <N>` | 51820 | vps-setup |
| `-udp a,b,..` / `-tcp a,b,..` | 7777,7778,27015 / 없음 | vps-setup, gamepc-install |
| `-subnet` `-server-ip` `-client-ip` | 10.8.0.0/24, .1, .2 | vps-setup |
| `-dns` `-mtu` | 1.1.1.1, 1420 | vps-setup |
| `-regenerate` | — | vps-setup (키 재생성, 게임 PC 설정도 새로 설치해야 함) |
| `-purge` `-disable-routing` | — | vps-uninstall |
| `-keep-config` | — | gamepc-uninstall |
| `-force` | — | uninstall 계열 (확인 질문 생략) |
| `-target` `-query-port` `-steam-key` `-timeout` | — / 27015 / — / 3000ms | verify |
| `-wg-version X.Y.Z` | 최신 | install-wireguard 및 자동 설치 |
| `-no-auto-install` | — | WireGuard 자동 설치 끄기 |

`-name 값` 과 `--name=값` 형식 모두 가능합니다.

## 파일 위치
| 항목 | 위치 |
|---|---|
| 키, 설정 | `C:\ProgramData\ASSM-Tunnel\` (Administrators/SYSTEM 만 접근) |
| VPS 터널 서비스 | `WireGuardTunnel$assm-gw` |
| 게임 PC 터널 서비스 | `WireGuardTunnel$assm` |
| WinNAT / 방화벽 그룹 | `ASSM-Tunnel` / `ASSM Tunnel` |
| WireGuard | `C:\Program Files\WireGuard\` |

기존 PowerShell 스크립트와 같은 이름/경로를 쓰므로 섞어 써도 됩니다.

## 문제 해결
- **핸드셰이크 없음**: Azure NSG UDP 51820, VPS `vps-status`, 게임 PC `gamepc-status` 확인.
- **출구 IP 가 VPS 와 다름**: Azure 공인 IP 가 바뀌었는지(고정 IP 권장) 확인. 이때는 서버를 시작하지 마세요.
- **verify 응답 없음**: `10.8.0.2` 대상 실패 → 터널/게임 PC 방화벽/ARK 쿼리 포트. VPS 공인 IP 대상 실패 → NSG, VPS 방화벽, NAT 매핑.
- **vps-setup 이 "다른 NAT 존재"로 중단**: WinNAT 은 하나만 지원합니다. 기존 NAT 을 정리한 뒤 다시 실행하세요.
- **SmartScreen/백신 경고**: 서명되지 않은 관리자 권한 도구라 나올 수 있습니다. 직접 빌드한 파일인지 확인하세요.
- **WireGuard 자동 설치 실패**: 인터넷/프록시 확인, 또는 https://www.wireguard.com/install/ 에서 수동 설치 후 재실행. 서명 검증이 실패하면 설치를 중단합니다.

## 보안 주의
- `client-gamepc.conf` 와 `keys.json` 은 개인키입니다. 공유하거나 저장소에 올리지 마세요.
- 키를 새로 만들면(`-regenerate`) 이전 게임 PC 설정은 더 이상 동작하지 않습니다.
