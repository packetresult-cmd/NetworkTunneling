# ASSM Tunnel Manager

**집에서 돌리는 게임 서버(ARK 등)를 VPS 의 공인 IP 로 외부에 공개**해 주는 프로그램입니다.
게임 PC 와 VPS 사이에 WireGuard 터널을 만들고, VPS 로 들어온 게임 포트를 게임 PC 로 넘겨 줍니다.
공유기 포트포워딩이나 공인 IP 가 없어도 됩니다.

```
[친구들] ──인터넷──> [VPS 공인 IP : 7777, 27015 ...] ══WireGuard 터널══> [집 게임 PC 10.8.0.2]
```

- WireGuard 가 없으면 **자동으로 설치**합니다(공식 배포처, 서명 확인).
- 관리자 권한이 필요하면 **자동으로 요청**합니다(Windows: UAC 창, Linux: 비밀번호).
- **Windows 와 Linux 모두** 지원합니다. VPS 와 게임 PC 의 OS 가 달라도 됩니다.
- 버튼으로 쓰는 **GUI 프로그램**(`assm-tunnel-gui`)과 명령어 프로그램(`assm-tunnel`)이 함께 들어 있습니다.

---

## 목차
1. [준비물](#1-준비물)
2. [프로그램 받기 (빌드 필요 없음)](#2-프로그램-받기-빌드-필요-없음)
3. [직접 빌드하기 — Windows](#3-직접-빌드하기--windows)
4. [직접 빌드하기 — Linux](#4-직접-빌드하기--linux)
5. [사용하기 (GUI)](#5-사용하기-gui)
6. [포트가 열렸는지 확인하기 (예: 27015)](#6-포트가-열렸는지-확인하기)
7. [파일 위치](#7-파일-위치)
8. [자주 생기는 문제](#8-자주-생기는-문제)
9. [명령어로 쓰기 (고급)](#9-명령어로-쓰기-고급)

---

## 1. 준비물

| 무엇 | 설명 |
|---|---|
| **VPS** 1대 | 공인 IP 가 있는 서버. **Linux VPS(Ubuntu 등)를 추천**합니다. Windows VPS 도 되지만 Hyper-V 를 켜야 합니다([8번](#잘못된-클래스입니다--new-netnat-실패)). |
| **게임 PC** 1대 | 실제 게임 서버가 돌아가는 집 PC (Windows 또는 Linux) |
| VPS 의 클라우드 방화벽 | AWS/Azure/오라클 등 **VPS 업체 관리 화면**에서 아래 포트를 열어야 합니다. 이 프로그램은 VPS 안쪽(OS) 방화벽만 엽니다. |

VPS 업체 관리 화면에서 열어야 하는 포트 (ARK 기준):

| 포트 | 프로토콜 | 용도 |
|---|---|---|
| 51820 | UDP | WireGuard 터널 (필수) |
| 7777, 7778 | UDP | 게임 접속 |
| 27015 | UDP | 서버 목록/쿼리 |
| 27020 | TCP | RCON (원격 관리, 필요할 때만) |

---

## 2. 프로그램 받기 (빌드 필요 없음)

1. 이 저장소 오른쪽의 **Releases** → 가장 위(최신) 버전을 엽니다.
2. **Assets** 에서 받습니다.

   | OS | 받을 파일 |
   |---|---|
   | Windows | **`assm-tunnel.exe`** 와 **`assm-tunnel-gui.exe`** 둘 다 (또는 둘이 들어 있는 `assm-tunnel-windows-x64.zip`) |
   | Linux | `assm-tunnel-linux-x86_64.tar.gz` |

3. **두 파일을 같은 폴더에** 둡니다. (GUI 는 옆에 있는 `assm-tunnel` 을 불러 씁니다)
4. 실행
   - **Windows**: `assm-tunnel-gui.exe` 더블클릭 → UAC 창에서 **예**
   - **Linux**: 터미널에서
     ```bash
     tar xzf assm-tunnel-linux-x86_64.tar.gz
     ./assm-tunnel-gui            # 화면 없는 VPS 라면: sudo ./assm-tunnel
     ```

> Windows 에서 "Windows의 PC 보호" 파란 창이 뜨면 **추가 정보 → 실행** 을 누르세요(코드 서명 인증서가 없는 프로그램이라 뜨는 창입니다).
> 받은 파일이 손상되지 않았는지 확인하고 싶으면 같은 Release 의 `SHA256SUMS.txt` 와 비교하세요 (Windows: `certutil -hashfile assm-tunnel.exe SHA256`).

---

## 3. 직접 빌드하기 — Windows

Release 파일을 쓰면 이 단계는 필요 없습니다. 처음 한 번만 설치하면 되고, 마우스로 따라 할 수 있게 적었습니다.

### 3-1. 필요한 프로그램 설치 (3개)
1. **Git** — https://git-scm.com/download/win → 기본 옵션 그대로 Next 만 눌러 설치.
   *(없으면 GUI 빌드 중 "Error in configuration process" 가 납니다)*
2. **Visual Studio Community** (무료) — https://visualstudio.microsoft.com/ko/downloads/
   설치 화면에서 **"C++를 사용한 데스크톱 개발"** 에 체크 → 설치.
3. **CMake** — https://cmake.org/download/ → *Windows x64 Installer* → 설치 중 "Add CMake to the PATH" 선택.

설치 후 **PC 를 한 번 재시작**하세요.

### 3-2. 소스 받기
이 저장소 첫 화면의 초록색 **Code → Download ZIP** → 원하는 곳(예: `C:\assm`)에 압축 풀기.

### 3-3. CMake GUI 로 빌드
1. 시작 메뉴에서 **CMake (cmake-gui)** 실행.
2. **Where is the source code**: 압축 푼 폴더 (예: `C:\assm`)
   **Where to build the binaries**: 그 안의 `build` 폴더 (예: `C:\assm\build`, 없으면 자동 생성)
3. **Configure** 클릭 → 뜨는 창에서
   - 첫 칸: 설치한 **Visual Studio 버전** 선택
   - **Optional platform for generator: `x64`** ← 꼭 선택 (비워 두면 32비트가 될 수 있음)
   - **Finish**
4. 목록이 빨갛게 뜨면 정상입니다. **`ASSM_BUILD_GUI` 에 체크** → 다시 **Configure**.
   (GUI 부품을 인터넷에서 받느라 **몇 분** 걸립니다. 아래 로그가 `Configuring done` 으로 끝날 때까지 기다리세요)
5. **Generate** → **Open Project** (Visual Studio 가 열림)
6. Visual Studio 위쪽의 `Debug` 를 **`Release`** 로 바꾸고, 메뉴 **빌드 → 솔루션 빌드**.
7. 완료되면 `C:\assm\build\Release\` 에 **`assm-tunnel.exe`** 와 **`assm-tunnel-gui.exe`** 가 생깁니다. 이 두 파일만 쓰면 됩니다.

> 명령 프롬프트가 편하면 3-3 대신:
> ```bat
> cd C:\assm
> cmake -S . -B build -A x64 -DASSM_BUILD_GUI=ON
> cmake --build build --config Release
> ```

### 빌드가 안 될 때
| 증상 | 해결 |
|---|---|
| `Error in configuration process`, 로그에 git 관련 오류 | Git 설치 → PC 재시작 → `build` 폴더 삭제 후 다시 |
| 로그/경로에 `Program Files (x86)` 이 보이거나 32비트로 잡힘 | cmake-gui 메뉴 **File → Delete Cache** (또는 `build` 폴더 삭제) → 3번부터 다시, `x64` 선택 |
| `No CMAKE_C_COMPILER could be found` | Visual Studio 설치 때 "C++를 사용한 데스크톱 개발" 이 빠졌음 → Visual Studio Installer 에서 추가 |
| `assm-tunnel-gui.exe` 가 안 생김 | `ASSM_BUILD_GUI` 체크 후 **Configure → Generate** 를 다시 하지 않았음 |

---

## 4. 직접 빌드하기 — Linux

터미널에 그대로 복사해 붙여 넣으면 됩니다. (Ubuntu/Debian 기준)

```bash
# 1) 필요한 도구 설치
sudo apt update
sudo apt install -y git cmake ninja-build gcc fonts-nanum \
  libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxfixes-dev libxtst-dev \
  libxkbcommon-dev libwayland-dev wayland-protocols libegl-dev libgl-dev

# 2) 소스 받기
git clone https://github.com/packetresult-cmd/NetworkTunneling.git
cd NetworkTunneling

# 3) 빌드 (GUI 포함, 처음엔 몇 분 걸림)
cmake -S . -B build -G Ninja -DASSM_BUILD_GUI=ON
cmake --build build
# 결과: build/assm-tunnel, build/assm-tunnel-gui
```

**화면이 없는 VPS** 라면 GUI 없이 명령어 프로그램만 빌드하는 게 간단합니다:
```bash
sudo apt install -y git cmake ninja-build gcc
git clone https://github.com/packetresult-cmd/NetworkTunneling.git && cd NetworkTunneling
cmake -S . -B build -G Ninja && cmake --build build
sudo ./build/assm-tunnel          # 메뉴가 뜹니다
```

다른 배포판(Fedora, Arch 등)이나 Linux 에서 Windows 용 exe 만들기는 [빌드 가이드](docs/BUILD.md) 를 보세요.

---

## 5. 사용하기 (GUI)

`assm-tunnel-gui` 를 실행하면 위쪽에 **VPS / 게임 PC / 검증** 탭이 있고, 아래 **실행 기록** 에 진행 상황이 나옵니다.
순서는 **① VPS 에서 설치 → ② 파일 하나 복사 → ③ 게임 PC 에서 설치** 입니다.

### ① VPS 에서
1. **VPS** 탭의 **열 포트** 에서 열 포트를 고릅니다.
   ARK 기본 포트(7777, 7778, 27015, 27020)는 체크박스로, 그 밖의 포트는 추가 칸에 `7779,7780` 이나 `8000-8010` 처럼 적습니다(여러 개, 범위 가능).
2. **VPS 공인 IP** 는 비워 두면 자동으로 찾습니다.
3. **1. 사전 점검** → 문제가 없으면 **2. 설치 / 다시 적용**.
4. 완료되면 아래 파일이 생깁니다. 이 파일을 **게임 PC 로 복사**하세요(USB, 원격 데스크톱 복사 등).
   - Windows VPS: `C:\ProgramData\ASSM-Tunnel\client-gamepc.conf`
   - Linux VPS: `/etc/assm-tunnel/client-gamepc.conf`

> `C:\ProgramData` 는 숨김 폴더입니다. 탐색기 주소창에 직접 붙여 넣으세요. 관리자만 열 수 있으니 "계속" 을 눌러 권한을 허용합니다.
> `client-gamepc.conf` 에는 **비밀 키**가 들어 있습니다. 다른 사람에게 보내지 마세요.

### ② 게임 PC 에서
1. **게임 PC** 탭 → **찾아보기** 로 복사해 온 `client-gamepc.conf` 를 고릅니다.
2. **1. 설정 설치** → **2. 터널 켜기**.
3. 기록에 핸드셰이크 성공과 출구 IP(= VPS 공인 IP)가 나오면 연결된 것입니다.
4. 게임 서버를 터널 주소로 띄웁니다. ARK 는 실행 옵션에 **`?MultiHome=10.8.0.2`** 를 추가하세요.

### 나중에 포트를 바꾸고 싶으면
VPS 의 **VPS** 탭에서 체크/입력을 바꾸고 **포트 변경만 바로 적용** 을 누르세요. 게임 PC 방화벽도 바꾸려면 게임 PC 탭에서 같은 포트로 **1. 설정 설치** 를 한 번 더 누릅니다.

### 끄기 / 지우기
- 잠깐 끄기: 게임 PC 탭 **터널 끄기**
- 완전히 지우기: 게임 PC 에서 **게임 PC 설정 제거** → VPS 에서 **VPS 구성 제거**

---

## 6. 포트가 열렸는지 확인하기

예: **27015** 가 열렸는지 확인하려면 먼저 **게임 서버가 켜져 있어야** 합니다(게임 서버가 대답해야 확인됩니다).

**GUI**: **검증** 탭 → *확인할 주소* 와 *쿼리 포트*(27015) 입력 → **검증 실행**

| 어디서 확인? | 확인할 주소 | 무엇을 확인하나 |
|---|---|---|
| VPS 에서 | `10.8.0.2` | 터널을 통해 게임 PC 의 게임 서버까지 닿는지 |
| 외부 PC(친구 PC 등)에서 | **VPS 공인 IP** | 인터넷 → VPS → 게임 PC 전체 경로 (친구들이 실제로 접속하는 경로) |

결과:
- `OK: 쿼리 응답 수신` + 서버 이름/맵/인원 → **열려 있음**
- `응답 없음: 응답 시간 초과` → 아래 순서로 확인
  1. 게임 서버가 켜져 있나? 쿼리 포트가 정말 27015 인가?
  2. VPS 에서 `10.8.0.2` 로는 되는데 외부에서 안 되면 → **VPS 업체 관리 화면의 방화벽**에서 UDP 27015 가 열렸는지
  3. VPS 에서 `10.8.0.2` 도 안 되면 → 게임 PC 탭 **상태 보기** 로 터널 연결 확인, ARK 의 `MultiHome=10.8.0.2` 확인
  4. VPS 탭 **포트 보기** 로 27015 가 실제로 적용됐는지 확인

명령어로는:
```
assm-tunnel verify -target 10.8.0.2 -query-port 27015        # VPS 에서
assm-tunnel verify -target <VPS공인IP> -query-port 27015     # 외부에서
assm-tunnel ports                                            # VPS 에서, 적용된 포트 목록
```

> 참고: 인터넷의 "포트 열림 확인" 사이트는 대부분 **TCP** 만 확인합니다. 27015 는 UDP 라서 열려 있어도 "닫힘" 으로 나오니, 위의 검증 기능을 쓰세요.

---

## 7. 파일 위치

| | Windows | Linux |
|---|---|---|
| 설정·키 폴더 | `C:\ProgramData\ASSM-Tunnel\` | `/etc/assm-tunnel/` |
| VPS 가 만드는 게임 PC 용 파일 | `...\client-gamepc.conf` | `.../client-gamepc.conf` |
| 저장된 포트 등 설정 | `...\settings.conf` | `.../settings.conf` |
| WireGuard 터널 설정 | `...\assm-gw.conf`(VPS), `...\assm.conf`(게임 PC) | `/etc/wireguard/assm-gw.conf`, `/etc/wireguard/assm.conf` |

- 폴더는 관리자(root)만 읽을 수 있습니다.
- `client-gamepc.conf` 는 **VPS 설치가 끝까지 성공해야** 생깁니다. `assm-gw.conf` 만 있다면 설치 도중 실패한 것이니 실행 기록의 오류를 확인하세요.

---

## 8. 자주 생기는 문제

### "잘못된 클래스입니다" / New-NetNat 실패
**Windows VPS** 에서 Hyper-V 가 꺼져 있어 Windows 의 NAT 기능(WinNAT)을 쓸 수 없는 상태입니다.
1. GUI **검증** 탭의 **WinNAT 기능 켜기 (재부팅 필요)** 버튼을 누릅니다. 명령어로는 관리자 명령 프롬프트에서 `assm-tunnel.exe winnat-enable`
   (직접 하려면 관리자 PowerShell 에서 `Enable-WindowsOptionalFeature -Online -FeatureName Microsoft-Hyper-V -All`)
2. **재부팅**
3. 다시 **사전 점검 → 설치 / 다시 적용**

- Windows **Pro / Enterprise / Server** 에서 됩니다. **Home** 에는 Hyper-V 가 없어 안 될 수 있습니다.
- VPS 업체가 중첩 가상화를 막아 두었으면 Hyper-V 를 켤 수 없습니다. 이럴 때는 **Linux VPS 를 쓰세요**(가장 확실함).

### "알 수 없는 명령: winnat-enable"
예전 버전 파일입니다. [Releases](#2-프로그램-받기-빌드-필요-없음)에서 최신 버전을 받거나 최신 소스로 다시 빌드하세요.

### GUI 가 `assm-tunnel` 을 찾을 수 없다고 함
`assm-tunnel-gui` 와 `assm-tunnel` 을 **같은 폴더**에 두세요.

### 실행했는데 아무 반응이 없음 (Windows)
UAC 창에서 **예** 를 눌러야 합니다. 관리자 권한이 없는 계정(회사 PC 등)에서는 쓸 수 없습니다.

### GUI 글자가 네모(□)로 나옴 (Linux)
한글 글꼴이 없습니다: `sudo apt install fonts-nanum` (또는 `fonts-noto-cjk`).

### 터널은 켜졌는데 친구들이 접속을 못 함
[6번](#6-포트가-열렸는지-확인하기)의 순서대로 확인하세요. 대부분 **VPS 업체 관리 화면의 방화벽**(UDP 51820 + 게임 포트) 문제입니다.

더 자세한 내용은 [사용 가이드의 문제 해결](docs/USAGE.md) 을 보세요.

---

## 9. 명령어로 쓰기 (고급)

인자 없이 실행하면 번호 메뉴가 뜨고, 인자를 주면 바로 실행됩니다. (Windows: `assm-tunnel.exe`, Linux: `assm-tunnel`)

```
assm-tunnel vps-check                                  # VPS: 사전 점검 (아무것도 바꾸지 않음)
assm-tunnel vps-setup -udp 7777,7778,27015 -tcp 27020  # VPS: 설치
assm-tunnel gamepc-install -config client-gamepc.conf  # 게임 PC: 설정 설치
assm-tunnel gamepc-up                                  # 게임 PC: 터널 켜기
assm-tunnel verify -target 10.8.0.2 -query-port 27015  # 확인
```

| 명령 | 설명 |
|---|---|
| `install-wireguard` | WireGuard 설치(없을 때만) |
| `vps-check` | 설치 전 점검 (시스템을 바꾸지 않음) |
| `winnat-enable` | (Windows) WinNAT 를 쓰기 위한 Hyper-V 기능 켜기, 재부팅 필요 |
| `vps-setup` | VPS 터널·포워딩·NAT·방화벽 설치, `client-gamepc.conf` 생성 |
| `vps-status` / `ports` | 상태 보기 / 열린 포트 보기 (`ports -udp ... -tcp ...` 로 바로 변경) |
| `vps-uninstall` | VPS 구성 제거 (`-purge` 키까지 삭제, `-disable-routing`, `-force`) |
| `gamepc-install` | `-config <파일>` 로 게임 PC 설정 설치 |
| `gamepc-up` / `gamepc-down` / `gamepc-status` | 터널 켜기 / 끄기 / 상태 |
| `gamepc-uninstall` | 게임 PC 설정 제거 (`-keep-config`, `-force`) |
| `verify` | `-target <IP> [-query-port 27015] [-steam-key KEY]` 게임 서버 쿼리, Steam 목록 확인 |

주요 옵션: `-udp`/`-tcp` (쉼표로 구분, `8000-8010` 범위 가능, `-` 는 없음), `-public-ip`, `-wg-port`(기본 51820), `-subnet`, `-server-ip`, `-client-ip`, `-dns`, `-mtu`, `-regenerate`.
전체 설명: [사용 가이드](docs/USAGE.md) · 빌드 세부/크로스 빌드: [빌드 가이드](docs/BUILD.md)

---

## 개발자용 정보

- 원본 PowerShell 스크립트 5종(`vps-setup`, `vps-uninstall`, `gamepc-tunnel`, `gamepc-uninstall`, `verify`)을 C11 로 옮긴 것입니다.
- 소스: `src/` 공통 코드 + `src/win/`, `src/posix/` 플랫폼 계층 · `gui/` SDL3 GUI(CLI 를 하위 프로세스로 실행) · `tests/linux`, `tests/gui` 회귀 테스트.
- Windows / Linux 구분은 **전처리기 정의**로 합니다. `src/platform.h` 가 `ASSM_OS_WINDOWS` / `ASSM_OS_LINUX` 를 정하고, `src/win/*.c` 는 파일 전체가 `#if ASSM_OS_WINDOWS`, `src/posix/*.c` 와 `gui/spawn_posix.c` 는 `#if ASSM_OS_LINUX` 로 감싸져 있습니다. 공통 코드의 OS 별 부분도 같은 매크로로 나눕니다(`_WIN32` 를 직접 쓰지 않음). CMake 는 모든 소스를 넘기기만 하므로, Linux 에서 빌드하면 Wine 없이 그대로 실행되는 Linux 네이티브 실행 파일이 나옵니다.
- 외부 라이브러리: CLI 는 **없음**(Win32 API / libc + 시스템 도구). GUI 만 공식 libsdl-org 저장소의 SDL3 3.4.18, SDL3_ttf 3.2.2 를 고정 태그로 받습니다.
- WireGuard 는 공식 배포처 MSI(Authenticode 서명자 "WireGuard LLC" 확인) 또는 배포판 공식 패키지로만 설치합니다.
- CI(GitHub Actions): Linux 네이티브 + 회귀 테스트, Linux→Windows 크로스(x86_64/i686), Windows MinGW/MSVC, Windows 실기 E2E(WireGuard 설치·WinNAT), GUI(Linux/Windows).
- 검증 상태
  - **실제 환경 확인 완료 (Windows VPS + Windows 게임 PC)**: Hyper-V(WinNAT) 활성화 후 `vps-setup` → `gamepc-install`/`gamepc-up` → 외부에서 VPS 공인 IP:27015 로 A2S_INFO 쿼리 시 ARK 서버 응답 수신.
  - Linux: `tests/linux/run.sh` 가 vps/gamepc 전 과정을 CI 에서 통과(커널 WireGuard·iptables 는 가짜 도구로 대체). 실제 Linux VPS 에서의 NAT 동작은 아직 실기 확인 전입니다.
- 릴리스: `v*` 태그를 push 하면 `.github/workflows/release.yml` 이 Windows x64 / Linux x86_64 바이너리를 빌드해 GitHub Release 에 올립니다(SHA256SUMS 포함).
