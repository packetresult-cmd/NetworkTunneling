/* log.c — journald 친화 로깅.
 * systemd 아래에서는 stderr 가 자동으로 journald 로 간다. sd-daemon 프리픽스로
 * 우선순위를 표시한다(<3>=err, <4>=warning, <6>=info, <7>=debug). */
#include "relay.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <unistd.h>
#include <ctype.h>

static bool under_systemd(void) {
    /* JOURNAL_STREAM 이 있으면 systemd 가 stderr 를 journald 로 연결한 것 */
    return getenv("JOURNAL_STREAM") != NULL || getenv("INVOCATION_ID") != NULL;
}

static void emit(const char *pfx, const char *color, const char *fmt, va_list ap) {
    if (under_systemd()) fputs(pfx, stderr);
    else if (color && isatty(fileno(stderr))) fputs(color, stderr);
    vfprintf(stderr, fmt, ap);
    if (!under_systemd() && color && isatty(fileno(stderr))) fputs("\033[0m", stderr);
    fputc('\n', stderr);
}

void log_err (const char *fmt, ...) { va_list a; va_start(a,fmt); emit("<3>", "\033[31m", fmt, a); va_end(a); }
void log_warn(const char *fmt, ...) { va_list a; va_start(a,fmt); emit("<4>", "\033[33m", fmt, a); va_end(a); }
void log_info(const char *fmt, ...) { if (G.quiet) return; va_list a; va_start(a,fmt); emit("<6>", NULL, fmt, a); va_end(a); }
void log_dbg (const char *fmt, ...) { if (G.verbose<1) return; va_list a; va_start(a,fmt); emit("<7>", "\033[90m", fmt, a); va_end(a); }
