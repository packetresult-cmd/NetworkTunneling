cmake_minimum_required(VERSION 3.16)
project(assm_tunnel VERSION 1.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)          # POSIX API(fork, strtok_r 등)를 위해 GNU 확장 허용

# MSVC: 모든 대상(CLI, GUI, 받아 온 SDL3/SDL3_ttf/FreeType)을 정적 CRT(/MT)로 통일한다.
# 섞이면 링크 오류(__imp_strtol 등)가 나고, 동적 CRT 는 VC++ 재배포 패키지가 없는 서버에서 실행되지 않는다.
# FreeType 의 CMake 는 정책 버전이 낮아(3.10) CMP0091 을 기본값 NEW 로 지정해야 이 설정을 따른다.
if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "빌드 종류" FORCE)
endif()

# 소스는 OS 와 관계없이 전부 넘긴다. Windows 전용(src/win) / Linux 전용(src/posix) 코드는
# 각 파일이 src/platform.h 의 ASSM_OS_WINDOWS / ASSM_OS_LINUX 로 스스로 켜고 끈다.
if(NOT WIN32 AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR "지원하지 않는 플랫폼입니다 (Windows 또는 Linux 만 지원).")
endif()
file(GLOB ASSM_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c
  ${CMAKE_CURRENT_SOURCE_DIR}/src/win/*.c
  ${CMAKE_CURRENT_SOURCE_DIR}/src/posix/*.c)

if(WIN32)
  enable_language(RC)
  # assm_tunnel.rc 가 assm_tunnel.manifest(requireAdministrator)를 exe 에 포함한다.
  add_executable(assm-tunnel ${ASSM_SOURCES} assm_tunnel.rc)
  set_source_files_properties(assm_tunnel.rc PROPERTIES OBJECT_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/assm_tunnel.manifest)
  target_compile_definitions(assm-tunnel PRIVATE _WIN32_WINNT=0x0601)
  target_link_libraries(assm-tunnel PRIVATE
    winhttp ws2_32 iphlpapi wintrust crypt32 advapi32 shell32)
else()
  add_executable(assm-tunnel ${ASSM_SOURCES})
endif()

target_include_directories(assm-tunnel PRIVATE src src/posix)

if(MSVC)
  target_compile_options(assm-tunnel PRIVATE /W4 /utf-8)
  target_compile_definitions(assm-tunnel PRIVATE _CRT_SECURE_NO_WARNINGS)
  target_link_options(assm-tunnel PRIVATE /MANIFEST:NO)   # 우리 매니페스트와 중복 방지
else()
  target_compile_options(assm-tunnel PRIVATE -Wall -Wextra)
  if(WIN32)
    target_link_options(assm-tunnel PRIVATE -static $<$<CONFIG:Release,MinSizeRel>:-s>)
  elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
    target_link_options(assm-tunnel PRIVATE -s)
  endif()
endif()

install(TARGETS assm-tunnel RUNTIME DESTINATION bin)

# ---------------------------------------------------------------- GUI (선택)
# cmake -DASSM_BUILD_GUI=ON ...  → assm-tunnel-gui (SDL3 + SDL3_ttf)
# 외부 라이브러리는 공식 libsdl-org 저장소의 고정 릴리스 태그만 받는다 (FreeType 도 SDL_ttf 가 libsdl-org 미러로 포함).
# 이미 설치된 SDL3 / SDL3_ttf 를 쓰려면 -DASSM_USE_SYSTEM_SDL=ON
option(ASSM_BUILD_GUI "Build the SDL3 GUI (assm-tunnel-gui)" OFF)
option(ASSM_USE_SYSTEM_SDL "Use installed SDL3/SDL3_ttf instead of fetching them" OFF)

if(ASSM_BUILD_GUI)
  if(ASSM_USE_SYSTEM_SDL)
    find_package(SDL3 REQUIRED CONFIG)
    find_package(SDL3_ttf REQUIRED CONFIG)
  else()
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL3
      GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
      GIT_TAG        release-3.4.18
      GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(SDL3)

    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(SDLTTF_VENDORED ON CACHE BOOL "" FORCE)
    set(SDLTTF_HARFBUZZ OFF CACHE BOOL "" FORCE)   # 한글(완성형)은 HarfBuzz 없이도 정상 표시
    set(SDLTTF_PLUTOSVG OFF CACHE BOOL "" FORCE)
    set(SDLTTF_SAMPLES OFF CACHE BOOL "" FORCE)
    set(SDLTTF_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL3_ttf
      GIT_REPOSITORY https://github.com/libsdl-org/SDL_ttf.git
      GIT_TAG        release-3.2.2
      GIT_SHALLOW    TRUE
      GIT_SUBMODULES external/freetype)
    FetchContent_MakeAvailable(SDL3_ttf)
  endif()

  file(GLOB GUI_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/gui/*.c)
  if(WIN32)
    # GUI 도 관리자 권한(requireAdministrator) 매니페스트를 포함한다 → 실행한 CLI 가 권한을 물려받는다
    add_executable(assm-tunnel-gui WIN32 ${GUI_SOURCES} assm_tunnel.rc)
  else()
    add_executable(assm-tunnel-gui ${GUI_SOURCES})
  endif()
  target_link_libraries(assm-tunnel-gui PRIVATE SDL3_ttf::SDL3_ttf SDL3::SDL3)
  target_include_directories(assm-tunnel-gui PRIVATE src)   # platform.h (OS 구분 매크로)
  if(MSVC)
    target_compile_options(assm-tunnel-gui PRIVATE /W4 /utf-8)
    target_compile_definitions(assm-tunnel-gui PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_link_options(assm-tunnel-gui PRIVATE /MANIFEST:NO)
  else()
    target_compile_options(assm-tunnel-gui PRIVATE -Wall -Wextra)
    if(WIN32)
      target_link_options(assm-tunnel-gui PRIVATE -static)
    endif()
  endif()
  # GUI 는 같은 폴더의 CLI 를 실행하므로 함께 빌드되게 한다
  add_dependencies(assm-tunnel-gui assm-tunnel)
  install(TARGETS assm-tunnel-gui RUNTIME DESTINATION bin)
endif()
