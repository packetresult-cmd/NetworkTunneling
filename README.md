# ASSM Tunnel Manager (C / Win32) + ARK Relay (Linux)

ARK 서버를 공인 IP 없는 집 게임 PC에서 돌리면서, 외부에는 중계 서버의 공인 IP로
노출되게 하는 WireGuard 터널 도구 모음입니다.

구성 요소가 둘입니다:

| 경로 | 무엇 | 대상 |
|---|---|---|
| 루트(`src/`, `assm-tunnel.exe`) | Windows C 도구. 중계 VPS(Windows/WinNAT) + 게임 PC를 모두 다룸. **전체 터널**. | Windows |
| [`relay/`](relay/) | **리눅스 중계 CLI** (`relay`). 고객 리눅스 VPS에서 게임 포트만 넘기는 **부분 터널**. `--json`·멱등·systemd. | Linux VPS |

기획서(ARK 터널 서비스)의 1·2단계는 `relay/` 의 리눅스 CLI로 진행합니다. VPS가 죽어도
게임 PC 인터넷이 끊기지 않는 부분 터널이 핵심 차이입니다. 아래는 기존 Windows 도구 설명입니다.

---

## ASSM Tunnel Manager (Windows)

기존 PowerShell 스크립트 5종(`vps-setup`, `vps-uninstall`, `gamepc-tunnel`, `gamepc-uninstall`, `verify`)을
하나의 **관리자 권한 자동 실행** C 프로그램으로 합친 도구입니다. WireGuard 가 없으면 **자동 설치**합니다.

## 문서

- [빌드 가이드 (Linux / Windows)](docs/BUILD.md)
- [사용 가이드 (빌드된 exe 사용법)](docs/USAGE.md)

## 소스 구성 (src/)

`main.c` 진입점 · `cli.c`/`menu.c` 옵션·메뉴 · `cmd_*.c` 명령별 구현 · `wireguard.c` 설치/키 · `service.c` 터널 서비스 · `netcfg.c` 방화벽/포워딩 · `http.c` WinHTTP · `process.c` 프로세스/PowerShell · `console.c` 콘솔 · `fsutil.c`/`textutil.c` 유틸 · `admin.c` 권한. 각 `.h` 에 공개 함수가 정리되어 있고 `assm.h` 가 전부 포함합니다.

## 빌드 (CMake)
```
# Linux/macOS 크로스 컴파일 (mingw-w64 필요: apt install gcc-mingw-w64-x86-64)
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake
cmake --build build                     # -> build/assm-tunnel.exe (정적 링크, 의존 DLL 없음)

# 32비트: apt install gcc-mingw-w64-i686
cmake -S . -B build-x86 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DMINGW_TRIPLET=i686-w64-mingw32

# Windows 네이티브 (MSYS2 mingw64 / Visual Studio): 툴체인 파일 불필요
cmake -S . -B build && cmake --build build --config Release
```
`MINGW_TRIPLET` 으로 `x86_64-w64-mingw32`(기본), `i686-w64-mingw32`, `aarch64-w64-mingw32`(llvm-mingw)를 고를 수 있습니다.
MSVC 설정(`/MT`, `/MANIFEST:NO`)은 포함했지만 이 환경에서는 MinGW 빌드만 검증했습니다.

## 관리자 권한
`assm_tunnel.manifest` 의 `requireAdministrator` 가 exe 에 포함되어 더블클릭/실행 시 UAC 가 자동으로 뜹니다.
매니페스트가 무시된 환경이면 프로그램이 `runas` 로 스스로 재실행합니다.

## 사용
인자 없이 실행하면 메뉴, 인자를 주면 명령 모드입니다.

| 명령 | 원본 스크립트 | 설명 |
|---|---|---|
| `install-wireguard` | (신규) | 공식 MSI 다운로드 → Authenticode 서명(WireGuard LLC) 검증 → 무인 설치 |
| `vps-setup` | vps-setup.ps1 | 서버 터널, IP 포워딩, WinNAT(SNAT+DNAT), 방화벽, `client-gamepc.conf` 생성 |
| `vps-status` | (신규) | 터널/NAT/방화벽 상태 |
| `vps-uninstall` | vps-uninstall.ps1 | `-purge` `-disable-routing` `-force` |
| `gamepc-install` | gamepc-tunnel -Action Install | `-config client-gamepc.conf` 복사 + 방화벽 |
| `gamepc-up` / `gamepc-down` / `gamepc-status` | gamepc-tunnel -Action Up/Down/Status | 핸드셰이크 대기, 출구 IP 확인 |
| `gamepc-uninstall` | gamepc-uninstall.ps1 | `-keep-config` `-force` |
| `verify` | verify.ps1 | `-target IP` A2S_INFO 쿼리, `-steam-key KEY` 마스터 목록 확인 |

공통 옵션: `-wg-port -udp 7777,7778,27015 -tcp ... -subnet -server-ip -client-ip -dns -mtu -public-ip -regenerate -wg-version X.Y.Z -no-auto-install`
(`-name value` / `--name=value` 모두 가능). 설정/키 위치와 규칙 이름은 원본 스크립트와 동일해서(`C:\ProgramData\ASSM-Tunnel`, 방화벽 그룹 `ASSM Tunnel`, NAT `ASSM-Tunnel`) 서로 섞어 써도 됩니다.

```
assm-tunnel.exe vps-setup -public-ip 20.1.2.3 -tcp 27020
assm-tunnel.exe gamepc-install -config client-gamepc.conf
assm-tunnel.exe gamepc-up
assm-tunnel.exe verify -target 10.8.0.2
```

## 라이브러리 / 보안
- 외부 라이브러리 **없음**: Win32, WinHTTP, WinTrust/Crypt32, Winsock, IP Helper 만 사용.
- 외부에서 받는 것은 WireGuard 공식 배포처(`download.wireguard.com`)의 MSI 뿐이며, 서명이 유효하고 서명자가 WireGuard 가 아니면 설치하지 않습니다.
- 개인키 폴더는 SID(Administrators/SYSTEM) 기준으로 접근 제한합니다(현지화된 그룹명 문제 없음).
- NAT/방화벽/포워딩 설정은 Windows 에 C API 가 없어 원본 스크립트와 같은 PowerShell cmdlet 을 `-EncodedCommand` 로 호출합니다(사용자 입력은 모두 검증 후 삽입).

## 참고
- Windows 에서 실제 터널 구성은 직접 검증하지 못했습니다(빌드 + wine 에서 A2S/CLI 동작만 확인). VPS/게임 PC 실제 환경에서 먼저 시험해 보세요.
