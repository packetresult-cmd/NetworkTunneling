# 빌드 가이드

같은 소스로 **Windows 용(`assm-tunnel.exe`)** 과 **Linux 용(`assm-tunnel`)** 을 모두 만들 수 있습니다.
Linux 에서는 Linux 용 **네이티브 빌드** 또는 Windows 용 **크로스 컴파일**, Windows 에서는 **네이티브 빌드**를 합니다.
외부 라이브러리는 필요 없고(Win32 API 만 사용) 컴파일러와 CMake 만 있으면 됩니다.

| 필요한 것 | 버전 |
|---|---|
| CMake | 3.16 이상 |
| 컴파일러 | GCC 또는 Clang (Linux), MinGW-w64 GCC 또는 MSVC (Windows). 모두 CI 에서 빌드 확인 |
| 빌드 도구 | Ninja 권장 (make 도 가능) |

---

## A0. Linux 에서 Linux 용 빌드 (네이티브)

```bash
# Debian / Ubuntu                                  # Fedora                       # Arch
sudo apt install -y cmake ninja-build gcc          # sudo dnf install -y cmake ninja-build gcc    # sudo pacman -S cmake ninja gcc

git clone https://github.com/packetresult-cmd/NetworkTunneling.git
cd NetworkTunneling
cmake -S . -B build -G Ninja
cmake --build build                                # -> build/assm-tunnel
sudo install -m 0755 build/assm-tunnel /usr/local/bin/      # (선택) 설치
```
Linux 용 실행 파일은 libc 외 라이브러리에 의존하지 않습니다. 실행할 때 필요한 `wg`, `iptables`, `ip`, `curl` 은 없으면 프로그램이 배포판 패키지 관리자로 설치합니다.
회귀 테스트: `sudo apt install -y wireguard-tools && sudo tests/linux/run.sh build/assm-tunnel`

---

## A. Linux 에서 Windows 용 빌드 (크로스 컴파일)

### 1) 도구 설치
```bash
# Debian / Ubuntu
sudo apt update
sudo apt install -y cmake ninja-build gcc-mingw-w64-x86-64          # 64비트
sudo apt install -y gcc-mingw-w64-i686                              # (선택) 32비트

# Fedora
sudo dnf install -y cmake ninja-build mingw64-gcc                   # 32비트: mingw32-gcc

# Arch
sudo pacman -S cmake ninja mingw-w64-gcc
```
설치 확인: `x86_64-w64-mingw32-gcc --version`, `x86_64-w64-mingw32-windres --version`

### 2) 빌드
```bash
git clone https://github.com/packetresult-cmd/NetworkTunneling.git
cd NetworkTunneling

cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake
cmake --build build
```
결과물: `build/assm-tunnel.exe` (약 90 KB, 정적 링크라 별도 DLL 없이 실행됩니다)

### 3) 32비트 / ARM64
```bash
# 32비트 (x86)
cmake -S . -B build-x86 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DMINGW_TRIPLET=i686-w64-mingw32
cmake --build build-x86

# ARM64 (llvm-mingw 설치 필요, aarch64-w64-mingw32-gcc 가 PATH 에 있어야 함 / 미검증)
cmake -S . -B build-arm64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DMINGW_TRIPLET=aarch64-w64-mingw32
```

### 4) 동작 확인 (선택)
실제 터널 구성은 Windows 에서만 되지만, wine 으로 CLI 와 `verify` 정도는 확인할 수 있습니다.
```bash
wine build/assm-tunnel.exe help
file build/assm-tunnel.exe        # PE32+ executable (console) x86-64
```

---

## B. Windows 에서 빌드

### 방법 1: MSYS2 + MinGW-w64 (권장)
1. https://www.msys2.org 에서 MSYS2 를 설치합니다.
2. 시작 메뉴의 **MSYS2 MINGW64** 터미널을 열고:
```bash
pacman -Syu                      # 창이 닫히면 다시 열고 한 번 더
pacman -S --needed git mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja

git clone https://github.com/packetresult-cmd/NetworkTunneling.git
cd NetworkTunneling
cmake -S . -B build -G Ninja
cmake --build build
```
결과물: `build\assm-tunnel.exe`  (툴체인 파일은 쓰지 않습니다)

### 방법 2: Visual Studio
"C++를 사용한 데스크톱 개발" 워크로드가 설치된 상태에서 **x64 Native Tools Command Prompt** 를 열고:
```bat
cmake -S . -B build -G Ninja
cmake --build build --config Release
```
MSVC 용으로 `/MT`(정적 CRT), `/MANIFEST:NO`(관리자 매니페스트 중복 방지)를 설정해 두었고 CI(GitHub Actions)에서 빌드가 확인됩니다.

---

## GUI (SDL3) 빌드
GUI 는 선택 사항입니다. `-DASSM_BUILD_GUI=ON` 을 주면 CMake 가 공식 저장소에서 **SDL3 3.4.18** 과 **SDL3_ttf 3.2.2**(FreeType 포함)를 고정 태그로 받아 정적으로 함께 빌드합니다. 처음 빌드는 몇 분 걸립니다.
결과물: `assm-tunnel-gui`(.exe) — **CLI(`assm-tunnel`)와 같은 폴더에 있어야** 합니다(함께 빌드됨).

```bash
# Linux (Debian/Ubuntu): SDL3 의 X11/Wayland 개발 헤더 + 한글 글꼴
sudo apt install -y cmake ninja-build gcc fonts-nanum \
  libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxfixes-dev libxtst-dev \
  libxkbcommon-dev libwayland-dev wayland-protocols libegl-dev libgl-dev
cmake -S . -B build -G Ninja -DASSM_BUILD_GUI=ON
cmake --build build                 # -> build/assm-tunnel, build/assm-tunnel-gui
```
```bat
:: Windows (Visual Studio 의 x64 Native Tools 명령 프롬프트)
cmake -S . -B build -A x64 -DASSM_BUILD_GUI=ON
cmake --build build --config Release   :: -> build\Release\assm-tunnel.exe, assm-tunnel-gui.exe
```
```bash
# Windows (MSYS2 MINGW64)
cmake -S . -B build -G Ninja -DASSM_BUILD_GUI=ON && cmake --build build
```
- 이미 설치된 SDL3 / SDL3_ttf 를 쓰려면 `-DASSM_USE_SYSTEM_SDL=ON`.
- 한글 글꼴: Windows 는 맑은 고딕을 자동 사용. Linux 는 Noto Sans CJK / 나눔고딕을 찾고, 없으면 `ASSM_GUI_FONT=/경로/글꼴.ttf` 로 지정.
- 화면 없이 확인: `SDL_VIDEO_DRIVER=offscreen assm-tunnel-gui --demo --screenshot shot.png`

## 빌드 옵션

| 옵션 | 설명 |
|---|---|
| `-DCMAKE_BUILD_TYPE=Debug` | 디버그 빌드 (기본은 Release, 심볼 제거) |
| `-DMINGW_TRIPLET=...` | 크로스 빌드 대상 (툴체인 파일 사용 시) |
| `cmake --install build --prefix out` | `out/bin/assm-tunnel.exe` 로 복사 |

## 문제 해결
- `x86_64-w64-mingw32-gcc: not found` → mingw-w64 패키지 미설치, 또는 이름이 다른 배포판입니다. 위 설치 명령을 확인하세요.
- `windres: not found` / RC 컴파일러 오류 → mingw-w64 binutils 가 빠진 경우입니다(보통 gcc 패키지에 포함).
- Linux 에서 `.exe` 가 아니라 Linux 용 파일이 만들어졌다 → Windows 용을 원하면 `-DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake` 를 빠뜨리지 마세요.
- 빌드 폴더를 바꿔서 다시 시도: `rm -rf build` 후 재구성.
- 안티바이러스가 새로 빌드한 exe 를 의심할 수 있습니다(서명 없는 관리자 권한 도구). 소스에서 직접 빌드한 파일임을 확인하고 예외 처리하세요.
