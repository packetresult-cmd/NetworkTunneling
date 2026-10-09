# 사용 가이드 (assm-tunnel / assm-tunnel.exe)

ARK 서버를 집 PC(게임 PC)에서 돌리면서 **외부 공개 IP는 VPS(Azure Windows)** 로 보이게 하는 WireGuard 전체 터널 도구입니다.

```
[플레이어] ──► VPS 공인 IP ──(WireGuard 10.8.0.0/24)──► 게임 PC(10.8.0.2)
                              게임 PC의 모든 IPv4 트래픽도 VPS 를 거쳐 나감
```

- VPS 와 게임 PC 는 **Windows 든 Linux 든 상관없습니다**(서로 달라도 됨). 이 문서의 명령은 두 OS 에서 같고, 실행 파일 이름만 다릅니다: Windows `assm-tunnel.exe`, Linux `assm-tunnel`.
- 관리자 권한이 필요합니다. Windows 는 UAC 창이 자동으로 뜨고, Linux 는 root 가 아니면 `sudo` 로 자동 재실행합니다.
- WireGuard 가 없으면 프로그램이 **자동 설치**합니다(Windows: 공식 MSI + 서명 검증, Linux: 배포판 패키지). 인터넷 연결이 필요합니다.
- **VPS 는 Linux 를 권장**합니다. Windows VPS 는 WinNAT 이 없는 이미지에서 `잘못된 클래스입니다` 오류가 날 수 있습니다(아래 문제 해결).
- 빌드 방법은 [BUILD.md](BUILD.md) 를 보세요.

## GUI 로 쓰기 (assm-tunnel-gui)
`assm-tunnel-gui`(.exe)를 실행하면 아래 기능을 버튼으로 쓸 수 있습니다. **CLI(`assm-tunnel`)와 같은 폴더**에 두세요.
1. 오른쪽 **열 포트** 패널에서 열 포트를 고릅니다. 기본 체크박스(7777/7778/27015, RCON 27020) + "추가 UDP/TCP" 칸(예: `7779-7782,27016-27017`). 개수와 오류가 바로 표시됩니다.
2. **VPS 탭**(VPS 에서): `1. 사전 점검` → `2. 설치 / 다시 적용`. 끝나면 실행 기록에 게임 PC 설정 파일 위치가 나옵니다.
3. **게임 PC 탭**(게임 PC 에서): `찾아보기` 로 `client-gamepc.conf` 선택 → `1. 설정 설치` → `2. 터널 켜기`.
4. 포트를 나중에 바꾸려면 포트를 고친 뒤 `포트 변경만 바로 적용` (VPS 와 게임 PC 양쪽에서).
5. **검증 탭**: 서버 쿼리(A2S)와 Steam 목록 등록 확인.

권한: Windows 는 실행할 때 UAC 창이 뜹니다. Linux 는 root 가 아니면 버튼을 누를 때마다 관리자 인증 창(`pkexec`)이 뜹니다(또는 `sudo assm-tunnel-gui`).
"제거" 버튼은 확인 창을 띄운 뒤 실행합니다. 실행 기록은 `복사` 버튼으로 클립보드에 복사할 수 있습니다(문의할 때 붙여 넣으세요).

## 실행 방법
- **메뉴 모드**: `assm-tunnel.exe` 더블클릭(인자 없음). 번호를 고르면 필요한 값을 물어봅니다.
- **명령 모드**: 관리자 PowerShell/cmd 에서 `assm-tunnel.exe <명령> [옵션]`. 자동화/스크립트에 적합합니다.
- `assm-tunnel.exe help` 로 전체 명령과 옵션을 볼 수 있습니다. 더블클릭으로 연 창은 끝나면 Enter 를 기다립니다.
- 종료 코드: `0` 성공, `1` 실패, `2` 인자 오류.

## 전체 흐름

### 1단계 — VPS 에서
```
assm-tunnel vps-check      # 설치 전 점검 (시스템을 바꾸지 않음). Windows VPS 는 꼭 먼저 실행하세요
assm-tunnel vps-setup
```
수행 내용: WireGuard 서버 터널(`assm-gw`, 10.8.0.1), IP 포워딩, NAT(SNAT + 게임 포트 DNAT → 10.8.0.2), 방화벽, 키 생성, 게임 PC용 설정 파일 생성.
Windows 는 WinNAT, Linux 는 iptables(`MASQUERADE` + `DNAT`)를 씁니다. Linux 에서는 규칙이 터널 설정의 `PostUp/PostDown` 에 들어가 재부팅 후에도 자동 복구되고, 제거하면 함께 사라집니다.
Linux 에서 인터넷 쪽 인터페이스를 자동 감지하지 못하면 `-ext-iface eth0` 처럼 지정하세요.

공인 IP 는 Azure 메타데이터로 자동 감지합니다. 안 되면 `-public-ip 20.1.2.3` 으로 지정하세요.
포트를 바꾸려면: `-udp 7777,7778,27015 -tcp 27020 -wg-port 51820`

그다음 클라우드 방화벽(**Azure 포털 → VM → 네트워킹 → 인바운드 포트 규칙**, AWS 보안 그룹 등)에서 UDP `51820` 과 게임 UDP 포트(기본 7777, 7778, 27015)를 허용하세요. (프로그램이 끝날 때 목록을 다시 알려줍니다.)

생성된 파일: Windows `C:\ProgramData\ASSM-Tunnel\client-gamepc.conf`, Linux `/etc/assm-tunnel/client-gamepc.conf` (**개인키 포함**)

### 2단계 — 설정 파일을 게임 PC 로 옮기기
RDP 클립보드/드라이브 리디렉션, `scp` 등 안전한 방법으로 옮기세요. 메신저/메일 첨부는 피하고, 옮긴 뒤 임시 복사본은 지우세요.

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

## 열 포트 정하기 (UDP/TCP)
어떤 포트를 열지는 `-udp` / `-tcp` 로 정하고, **한 번 정하면 `settings.conf` 에 저장되어 다음 실행에도 유지**됩니다.
개수 제한은 프로토콜별 256개이고, 범위(`7777-7790`)를 쓸 수 있습니다.

| 용도 (ARK 기준) | 기본 포트 | 프로토콜 |
|---|---|---|
| 게임 | 7777 | UDP |
| Raw UDP (게임 + 1) | 7778 | UDP |
| 서버 목록 쿼리 | 27015 | UDP |
| RCON (선택) | 27020 | TCP |

서버를 여러 대(클러스터) 돌리면 서버마다 포트를 다르게 주고 모두 열어야 합니다. 예: 3대 → `-udp 7777-7782,27015-27017`.

```
assm-tunnel ports                                  # 저장된 설정 + 실제 적용된 포트 전달/방화벽 보기
assm-tunnel ports -udp 7777-7782,27015-27017       # 바로 변경 적용 (VPS: 같은 키로 재구성, 게임 PC: 방화벽만)
assm-tunnel ports -tcp 27020                       # TCP 추가 ('-' 를 주면 없음)
```
포트를 바꾸면 **VPS 와 게임 PC 양쪽**, 그리고 클라우드 방화벽(Azure NSG 등)에도 같은 포트를 열어야 합니다.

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
| `-udp 목록` / `-tcp 목록` | 7777,7778,27015 / 없음 | vps-setup, gamepc-install, ports (범위 `7777-7790` 가능, 최대 256개, `-` = 없음, 저장됨) |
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
| 키, 설정 | Windows `C:\ProgramData\ASSM-Tunnel\` (Administrators/SYSTEM 만) · Linux `/etc/assm-tunnel/` (0700) |
| VPS 터널 | Windows 서비스 `WireGuardTunnel$assm-gw` · Linux `wg-quick@assm-gw`, `/etc/wireguard/assm-gw.conf` |
| 게임 PC 터널 | Windows 서비스 `WireGuardTunnel$assm` · Linux `wg-quick@assm`, `/etc/wireguard/assm.conf` |
| NAT / 방화벽 | Windows: WinNAT `ASSM-Tunnel`, 방화벽 그룹 `ASSM Tunnel` · Linux: iptables 규칙(터널 설정 안), `/etc/assm-tunnel/firewall.rules`(ufw/firewalld 기록), `/etc/sysctl.d/99-assm-tunnel.conf` |
| WireGuard | Windows `C:\Program Files\WireGuard\` · Linux 배포판 패키지 `wireguard-tools` |

기존 PowerShell 스크립트와 같은 이름/경로를 쓰므로 섞어 써도 됩니다.

## 문제 해결

### 잘못된 클래스입니다 (오류 0x80041010)
`vps-setup`/`vps-check` 중 `잘못된 클래스입니다`(영문 `Invalid class`)가 나오면 PowerShell 이 WMI 클래스(`MSFT_NetNat` 등)를 찾지 못한 것입니다.
**같은 PC 의 관리자 PowerShell 에서 `Get-NetNat` 이 잘 되는데 이 프로그램에서만 난다면 "기능이 없는 Windows" 가 아니라 실행 환경 문제**입니다. 가능한 원인 순서:

1. **32비트 프로세스/32비트 PowerShell** — 64비트 Windows 의 NetNat/NetTCPIP WMI 공급자는 64비트 전용이라 32비트 PowerShell 에서는 이 오류가 납니다.
   32비트 빌드(`i686`)를 쓰면 `System32` 가 `SysWOW64` 로 리디렉션되어 32비트 PowerShell 이 뜨던 것이 원인입니다. **현재 버전은 32비트 프로세스에서도 64비트 PowerShell(`Sysnative`)을 띄웁니다.** 그래도 64비트 Windows 에서는 **x86_64 빌드를 쓰세요.**
   확인 방법(관리자 PowerShell): `& "$env:windir\SysWOW64\WindowsPowerShell\v1.0\powershell.exe" -Command Get-NetNat` → 이게 `잘못된 클래스입니다` 이고 일반 `Get-NetNat` 은 된다면 이 원인입니다.
2. **PSModulePath 오염** — PowerShell 7/MSYS2 등에서 실행하면 부모 셸의 모듈 경로가 5.1 로 전달됩니다. 현재 버전은 시스템 기본 경로로 초기화해서 PowerShell 을 실행합니다.
3. **그 Windows 에 WinNAT 이 없음** — NAT 를 제공하는 기능(Hyper-V 등)이 없는 에디션/VPS 이미지. 관리자 PowerShell 에서도 `Get-NetNat` 이 같은 오류를 냅니다.
   - Hyper-V 설치 후 재부팅 (Server: `Install-WindowsFeature Hyper-V -IncludeManagementTools`, Windows 10/11: `Enable-WindowsOptionalFeature -Online -FeatureName Microsoft-Hyper-V-All`)
   - 또는 **Linux VPS** 에서 같은 명령 실행 (`assm-tunnel vps-check` → `vps-setup`, iptables 기반이라 WinNAT 이 필요 없음)
4. **WMI 저장소 손상** — 마지막 수단(WMI 데이터가 초기화됨). 관리자 cmd: `net stop winmgmt /y` → `winmgmt /salvagerepository` → `winmgmt /resetrepository` → 재부팅.

`vps-check` 는 실패할 때 **진단 정보**(PowerShell 버전, 64비트 프로세스 여부, 실제 오류 메시지)를 함께 출력합니다. 원인을 모르겠으면 그 출력을 그대로 알려주세요.
이전 버전으로 `vps-setup` 을 하다 실패했다면 일부(터널/포워딩)가 적용된 상태입니다: `assm-tunnel.exe vps-uninstall -force` 로 되돌린 뒤 다시 시도하세요.

### Linux 관련
- **`iptables nat 테이블을 쓸 수 없습니다`**: 컨테이너/OpenVZ 등 제한된 VPS 는 NAT 모듈이 없을 수 있습니다. KVM 기반 VPS 를 쓰세요.
- **`WireGuard 커널 모듈`**: 오래된 커널(5.6 미만)은 `wireguard-dkms` 설치가 필요할 수 있습니다. `modprobe wireguard` 로 확인.
- **인터페이스 자동 감지 실패**: `-ext-iface eth0` 로 지정.
- **게임 PC(Linux)의 DNS**: `resolvconf` 가 없으면 설정의 `DNS` 줄을 빼고 설치합니다(시스템 DNS 사용).
- systemd 가 없는 환경(컨테이너 등)에서는 `wg-quick` 으로 직접 켜므로 재부팅 후 자동으로 켜지지 않습니다.

### 공통
- **핸드셰이크 없음**: Azure NSG UDP 51820, VPS `vps-status`, 게임 PC `gamepc-status` 확인.
- **출구 IP 가 VPS 와 다름**: Azure 공인 IP 가 바뀌었는지(고정 IP 권장) 확인. 이때는 서버를 시작하지 마세요.
- **verify 응답 없음**: `10.8.0.2` 대상 실패 → 터널/게임 PC 방화벽/ARK 쿼리 포트. VPS 공인 IP 대상 실패 → NSG, VPS 방화벽, NAT 매핑.
- **vps-setup 이 "다른 NAT 존재"로 중단 (Windows)**: WinNAT 은 하나만 지원합니다. 기존 NAT 을 정리한 뒤 다시 실행하세요.
- **SmartScreen/백신 경고**: 서명되지 않은 관리자 권한 도구라 나올 수 있습니다. 직접 빌드한 파일인지 확인하세요.
- **WireGuard 자동 설치 실패**: 인터넷/프록시 확인, 또는 https://www.wireguard.com/install/ 에서 수동 설치 후 재실행. 서명 검증이 실패하면 설치를 중단합니다.

## 보안 주의
- `client-gamepc.conf` 와 `keys.json` 은 개인키입니다. 공유하거나 저장소에 올리지 마세요.
- 키를 새로 만들면(`-regenerate`) 이전 게임 PC 설정은 더 이상 동작하지 않습니다.
