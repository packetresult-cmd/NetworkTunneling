cmake_minimum_required(VERSION 3.16)
project(assm_tunnel VERSION 1.0.0 LANGUAGES C RC)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT WIN32)
  message(FATAL_ERROR "Windows 전용 프로그램입니다. 크로스 빌드: "
                      "-DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake")
endif()

file(GLOB ASSM_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)

# assm_tunnel.rc 가 assm_tunnel.manifest(requireAdministrator)를 exe 에 포함한다.
add_executable(assm-tunnel ${ASSM_SOURCES} assm_tunnel.rc)
set_source_files_properties(assm_tunnel.rc PROPERTIES OBJECT_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/assm_tunnel.manifest)

target_include_directories(assm-tunnel PRIVATE src)
target_compile_definitions(assm-tunnel PRIVATE _WIN32_WINNT=0x0601)
target_link_libraries(assm-tunnel PRIVATE
  winhttp ws2_32 iphlpapi wintrust crypt32 advapi32 shell32)

if(MSVC)
  target_compile_options(assm-tunnel PRIVATE /W4 /utf-8)
  target_compile_definitions(assm-tunnel PRIVATE _CRT_SECURE_NO_WARNINGS)
  set_property(TARGET assm-tunnel PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
  target_link_options(assm-tunnel PRIVATE /MANIFEST:NO)   # 우리 매니페스트와 중복 방지
else()
  target_compile_options(assm-tunnel PRIVATE -Wall -Wextra)
  target_link_options(assm-tunnel PRIVATE -static $<$<CONFIG:Release,MinSizeRel>:-s>)
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "빌드 종류" FORCE)
endif()

install(TARGETS assm-tunnel RUNTIME DESTINATION bin)
