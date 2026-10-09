/* platform.h - 대상 OS 판별 (모든 소스가 이 매크로로 Windows 전용 / Linux 전용 코드를 구분한다)
 *
 *   ASSM_OS_WINDOWS  1: Windows (MSVC, MinGW)          0: 그 밖
 *   ASSM_OS_LINUX    1: Linux (glibc, musl 등)          0: 그 밖
 *
 * src/win 폴더의 .c 는 파일 전체가 #if ASSM_OS_WINDOWS, src/posix 폴더의 .c 는 #if ASSM_OS_LINUX 로 감싸져 있어
 * 빌드 시스템은 모든 소스를 넘기기만 하면 되고, 어느 코드가 들어갈지는 이 헤더가 정한다.
 * 컴파일러가 정의하는 _WIN32 / __linux__ 는 이 파일에서만 직접 확인한다.
 */
#ifndef ASSM_PLATFORM_H
#define ASSM_PLATFORM_H

#if defined(_WIN32)
#  define ASSM_OS_WINDOWS 1
#  define ASSM_OS_LINUX   0
#  define ASSM_OS_NAME    "Windows"
#elif defined(__linux__)
#  define ASSM_OS_WINDOWS 0
#  define ASSM_OS_LINUX   1
#  define ASSM_OS_NAME    "Linux"
#else
#  error "지원하지 않는 OS 입니다 (Windows 또는 Linux 만 지원)."
#endif

#endif
