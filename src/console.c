/* console.c
 * UTF-8 콘솔 입출력(색상, 질문/확인, 종료 시 일시정지).
 */
#include "assm.h"

static HANDLE g_out, g_in;
static BOOL g_con, g_con_in;

void console_init(void)
{
    DWORD mode;
    SetConsoleOutputCP(CP_UTF8);
    g_out = GetStdHandle(STD_OUTPUT_HANDLE);
    g_in = GetStdHandle(STD_INPUT_HANDLE);
    g_con = GetConsoleMode(g_out, &mode);
    g_con_in = GetConsoleMode(g_in, &mode);
}

void put(const char *s)
{
    DWORD n;
    if (g_con) {
        wchar_t w[8192];
        int l = MultiByteToWideChar(CP_UTF8, 0, s, -1, w, 8192);
        if (l > 1) WriteConsoleW(g_out, w, (DWORD)(l - 1), &n, NULL);
    } else {
        WriteFile(g_out, s, (DWORD)strlen(s), &n, NULL);
    }
}

void say(int color, const char *fmt, ...)
{
    char b[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (g_con) SetConsoleTextAttribute(g_out, (WORD)color);
    put(b);
    if (g_con) SetConsoleTextAttribute(g_out, C_DEF);
}

#define pf(...)    say(C_DEF, __VA_ARGS__)
#define step(...)  do { say(C_CYAN, "==> " __VA_ARGS__); pf("\n"); } while (0)

void warn(const char *fmt, ...)
{
    char b[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    say(C_YELLOW, "경고: %s\n", b);
}

void trim(char *s)
{
    size_t n = strlen(s), a = 0;
    while (n && (s[n - 1] == '\r' || s[n - 1] == '\n' || s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
    while (s[a] == ' ' || s[a] == '\t') a++;
    if (a) memmove(s, s + a, strlen(s + a) + 1);
}

void ask(const char *prompt, const char *def, char *out, size_t sz)
{
    char line[512] = "";
    if (def && *def) say(C_DEF, "%s [%s]: ", prompt, def); else say(C_DEF, "%s: ", prompt);
    if (g_con_in) {
        wchar_t w[512];
        DWORD n = 0;
        if (ReadConsoleW(g_in, w, 511, &n, NULL) && n) {
            w[n] = 0;
            WideCharToMultiByte(CP_UTF8, 0, w, -1, line, sizeof line, NULL, NULL);
        }
    } else if (!fgets(line, sizeof line, stdin)) {
        line[0] = 0;
    }
    trim(line);
    snprintf(out, sz, "%s", (*line || !def) ? line : def);
}

BOOL confirm(const char *prompt)
{
    char a[16];
    ask(prompt, NULL, a, sizeof a);
    return a[0] == 'y' || a[0] == 'Y';
}
void pause_if_own_console(void)
{
    DWORD pids[2];
    if (g_con && GetConsoleProcessList(pids, 2) <= 1) {
        pf("\n계속하려면 Enter 키를 누르세요...");
        char tmp[8];
        ask("", NULL, tmp, sizeof tmp);
    }
}
