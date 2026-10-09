# ASSM Tunnel Manager (C, Windows + Linux)

기존 PowerShell 스크립트 5종(`vps-setup`, `vps-uninstall`, `gamepc-tunnel`, `gamepc-uninstall`, `verify`)을
하나의 C 프로그램으로 합친 WireGuard 전체 터널(Type C) 도구입니다. **Windows 와 Linux 모두** 같은 명령으로 동작하고,
WireGuard 가 없으면 **자동 설치**하며, 권한이 부족하면 **자동으로 상승**합니다(Windows: UAC, Linux: `sudo`).

| | Windows | Linux |
|---|---|---|
| 권한 | `requireAdministrator` 매니페스트 → UAC 자동 | root 아니면 `sudo` 로 자동 재실행 |
| WireGuard 설치 | 공식 MSI + Authenticode 서명 검증 | 배포판 패키지(apt/dnf/yum/zypper/pacman/apk) |
| VPS NAT | WinNAT (`New-NetNat`) | iptables MASQUERADE + DNAT (wg-quick PostUp/PostDown) |
| 터널 | WireGuard 터널 서비스 | `wg-quick@<이름>` (systemd) |
| 방화벽 | Windows 방화벽 | ufw / firewalld (활성일 때) |

> Windows 에서 `vps-setup` 이 **"잘못된 클래스입니다"(0x80041010)** 로 실패하면: 32비트 빌드/32비트 PowerShell, PSModulePath 오염, WinNAT 부재, WMI 손상 중 하나입니다.
> **64비트 Windows 에서는 x86_64 빌드를 쓰세요.** `vps-check` 가 설치 전에 점검하고 진단 정보를 출력합니다. 자세한 내용은 [사용 가이드](docs/USAGE.md#잘못된-클래스입니다-오류-0x80041010).

## GUI (SDL3)
`assm-tunnel-gui` 는 같은 기능을 버튼으로 쓰는 화면입니다. 실제 작업은 같은 폴더의 `assm-tunnel` CLI 가 하고, 출력은 "실행 기록" 에 실시간으로 나옵니다.
- **열 포트 패널**: ARK 기본 포트(7777 게임, 7778 Raw UDP, 27015 쿼리, 27020 RCON) 체크박스 + 추가 UDP/TCP 칸(여러 개·범위, 최대 256개). 입력하는 즉시 개수/오류를 보여주고, 현재 적용된 포트(`settings.conf`)를 함께 표시합니다.
- **VPS 탭**: 사전 점검 → 설치/다시 적용, 상태, 포트 보기, 제거 · **게임 PC 탭**: conf 파일 찾아보기 → 설정 설치, 터널 켜기/끄기, 상태, 제거 · **검증 탭**: A2S 쿼리, Steam 목록
- 권한: Windows 는 GUI 가 관리자 권한(UAC)으로 실행되고, Linux 는 root 가 아니면 동작마다 `pkexec` 인증을 받습니다.
- 외부 라이브러리는 공식 libsdl-org 저장소의 SDL3 / SDL3_ttf(+ 포함된 FreeType)만 쓰고, 빌드 옵션 `-DASSM_BUILD_GUI=ON` 일 때만 받습니다. CLI 는 여전히 의존성이 없습니다.

## 문서
- [빌드 가이드 (Linux / Windows)](docs/BUILD.md)
- [사용 가이드 (빌드된 파일 사용법, 문제 해결)](docs/USAGE.md)

## 빌드 (CMake)
```bash
# Linux 용 실행 파일 (Linux 에서 네이티브 빌드)
cmake -S . -B build -G Ninja && cmake --build build            # -> build/assm-tunnel

# Windows 용 exe 를 Linux 에서 크로스 빌드 (mingw-w64 필요)
cmake -S . -B build-win -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake
cmake --build build-win                                         # -> build-win/assm-tunnel.exe

# Windows 에서 네이티브 빌드 (MSYS2 mingw64 또는 Visual Studio)
cmake -S . -B build && cmake --build build --config Release
```
GUI 까지 빌드하려면 `-DASSM_BUILD_GUI=ON` 을 추가하세요 ([빌드 가이드](docs/BUILD.md#gui-sdl3-빌드)).
CI(GitHub Actions)가 Linux 네이티브, Linux→Windows 크로스(x86_64/i686), Windows MinGW/MSVC, Windows 실기 E2E, GUI(Linux/Windows)를 매번 빌드·검증하고, 빌드된 exe 를 아티팩트로 올립니다.

## 사용
인자 없이 실행하면 메뉴, 인자를 주면 명령 모드입니다. (Windows: `assm-tunnel.exe`, Linux: `assm-tunnel`)

| 명령 | 원본 스크립트 | 설명 |
|---|---|---|
| `install-wireguard` | (신규) | WireGuard 설치(없을 때만) |
| `vps-check` | (신규) | **설치 전 점검**: WinNAT/WMI(Windows), iptables/인터페이스(Linux). 시스템을 바꾸지 않음 |
| `vps-setup` | vps-setup.ps1 | 서버 터널, IP 포워딩, NAT(SNAT+DNAT), 방화벽, `client-gamepc.conf` 생성 |
| `vps-status` | (신규) | 터널/NAT/방화벽 상태 |
| `ports` | (신규) | 열 포트 보기(저장된 설정 + 실제 적용 상태), `-udp`/`-tcp` 를 주면 바로 변경 |
| `vps-uninstall` | vps-uninstall.ps1 | `-purge` `-disable-routing` `-force` |
| `gamepc-install` | gamepc-tunnel -Action Install | `-config client-gamepc.conf` 설치 + 방화벽 |
| `gamepc-up` / `gamepc-down` / `gamepc-status` | gamepc-tunnel -Action Up/Down/Status | 핸드셰이크 대기, 출구 IP 확인 |
| `gamepc-uninstall` | gamepc-uninstall.ps1 | `-keep-config` `-force` |
| `verify` | verify.ps1 | `-target IP` A2S_INFO 쿼리, `-steam-key KEY` 마스터 목록 확인 |

공통 옵션: `-wg-port -udp 7777,7778,27015 -tcp ... -subnet -server-ip -client-ip -dns -mtu -public-ip -regenerate -wg-version X.Y.Z -no-auto-install -ext-iface <이름>(Linux)`
(`-name value` / `--name=value` 모두 가능). 설정/키는 Windows `C:\ProgramData\ASSM-Tunnel`, Linux `/etc/assm-tunnel`(0700)에 저장됩니다.
VPS 와 게임 PC 의 OS 는 서로 달라도 됩니다(예: Linux VPS + Windows 게임 PC). `client-gamepc.conf` 는 어느 쪽에서 만들어도 양쪽에서 읽힙니다.

```
assm-tunnel vps-check
assm-tunnel vps-setup -public-ip 20.1.2.3 -tcp 27020
assm-tunnel gamepc-install -config client-gamepc.conf
assm-tunnel gamepc-up
assm-tunnel verify -target 10.8.0.2
```

## 소스 구성 (src/)
- 공통(플랫폼 무관): `main.c` 진입점 · `cli.c`/`menu.c` 옵션·메뉴 · `cmd_*.c` 명령별 구현 · `wireguard.c` 키/핸드셰이크 · `http.c` · `fsutil.c` · `textutil.c` · `ui.c` · `config.c`
- 플랫폼 계층(같은 헤더, 다른 구현): `win/` (WinHTTP, 서비스, WinNAT, PowerShell, 콘솔 API) · `posix/` (curl, wg-quick, iptables, ufw/firewalld, fork/exec)
- 각 `.h` 에 공개 함수가 정리되어 있고 `assm.h` 가 전부 포함합니다. 새 OS 를 추가하려면 `win/` 의 파일들에 대응하는 구현만 만들면 됩니다.
- GUI: `gui/` (`main.c` 화면, `ui.c` 위젯, `runner.c`/`spawn_*.c` CLI 실행, `ports.c`, `fonts.c`)
- 테스트: `tests/linux/run.sh` (커널/네트워크 도구를 가짜로 대체해 vps/gamepc 전체 흐름 검증), `tests/gui/run.sh` (오프스크린 GUI → CLI)

## 라이브러리 / 보안
- 외부 라이브러리 **없음**. Windows: Win32/WinHTTP/WinTrust/Winsock/IP Helper, Linux: libc + 시스템 도구(`wg`, `wg-quick`, `iptables`, `ip`, `curl`).
- 외부에서 받는 것은 WireGuard 공식 배포처(Windows MSI, 서명 검증 필수) 또는 배포판 공식 저장소의 패키지뿐입니다.
- 개인키 폴더는 관리자/root 만 접근 가능하게 제한합니다(Windows: SID 기준 ACL, Linux: 0700/0600).
- 외부 명령에 들어가는 사용자 입력(IP, 포트, 인터페이스 이름, API 키 등)은 모두 검증 후 사용합니다.

## 검증 상태
- Linux: `tests/linux/run.sh` 가 vps-check/setup/status/uninstall 과 gamepc 전 과정을 CI 에서 통과합니다(커널 WireGuard·iptables 호출은 가짜 도구로 대체). 실제 커널 NAT 동작은 실제 VPS 에서 확인이 필요합니다.
- Windows: CI 에서 MinGW/MSVC 빌드와 `help`/`vps-check` 실행까지 확인합니다. 실제 터널·NAT 구성은 실제 Windows VPS/게임 PC 에서 먼저 시험해 보세요.
