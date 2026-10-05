/* console.h - UTF-8 콘솔 출력/입력 */
#ifndef ASSM_CONSOLE_H
#define ASSM_CONSOLE_H
#include "common.h"

enum { C_DEF = 7, C_CYAN = 11, C_GREEN = 10, C_YELLOW = 14, C_RED = 12 };

void console_init(void);
void put(const char *s);
void say(int color, const char *fmt, ...);
void warn(const char *fmt, ...);
void trim(char *s);
void ask(const char *prompt, const char *def, char *out, size_t sz);
BOOL confirm(const char *prompt);
void pause_if_own_console(void);

#define pf(...)    say(C_DEF, __VA_ARGS__)
#define step(...)  do { say(C_CYAN, "==> " __VA_ARGS__); pf("\n"); } while (0)

#endif
