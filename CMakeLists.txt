cmake_minimum_required(VERSION 3.16)
project(assm_tunnel VERSION 1.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)          # POSIX API(fork, strtok_r 등)를 위해 GNU 확장 허용

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "빌드 종류" FORCE)
endif()

# 공통 코드 + 플랫폼 코드(src/win 또는 src/posix)
file(GLOB COMMON_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)

if(WIN32)
  enable_language(RC)
  file(GLOB PLATFORM_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/win/*.c)
  # assm_tunnel.rc 가 assm_tunnel.manifest(requireAdministrator)를 exe 에 포함한다.
  add_executable(assm-tunnel ${COMMON_SOURCES} ${PLATFORM_SOURCES} assm_tunnel.rc)
  set_source_files_properties(assm_tunnel.rc PROPERTIES OBJECT_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/assm_tunnel.manifest)
  target_compile_definitions(assm-tunnel PRIVATE _WIN32_WINNT=0x0601)
  target_link_libraries(assm-tunnel PRIVATE
    winhttp ws2_32 iphlpapi wintrust crypt32 advapi32 shell32)
elseif(UNIX)
  file(GLOB PLATFORM_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/posix/*.c)
  add_executable(assm-tunnel ${COMMON_SOURCES} ${PLATFORM_SOURCES})
else()
  message(FATAL_ERROR "지원하지 않는 플랫폼입니다 (Windows 또는 Linux 만 지원).")
endif()

target_include_directories(assm-tunnel PRIVATE src)
if(NOT WIN32)
  target_include_directories(assm-tunnel PRIVATE src/posix)
endif()

if(MSVC)
  target_compile_options(assm-tunnel PRIVATE /W4 /utf-8)
  target_compile_definitions(assm-tunnel PRIVATE _CRT_SECURE_NO_WARNINGS)
  set_property(TARGET assm-tunnel PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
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
