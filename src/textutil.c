/* textutil.c
 * 입력 검증, 포트 목록, JSON/conf 값 읽기.
 */
#include "assm.h"

void trim(char *s)
{
    size_t n = strlen(s), a = 0;
    while (n && (s[n - 1] == '\r' || s[n - 1] == '\n' || s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
    while (s[a] == ' ' || s[a] == '\t') a++;
    if (a) memmove(s, s + a, strlen(s + a) + 1);
}

BOOL valid_ip(const char *s)
{
    struct in_addr a;
    return inet_pton(AF_INET, s, &a) == 1;
}

BOOL valid_subnet(const char *s)
{
    char ip[32], *sl;
    int n;
    snprintf(ip, sizeof ip, "%s", s);
    sl = strchr(ip, '/');
    if (!sl) return FALSE;
    *sl = 0;
    n = atoi(sl + 1);
    return valid_ip(ip) && n >= 8 && n <= 30;
}

BOOL parse_ports(const char *s, int *arr, int *n)
{
    char b[256], *tok;
    int c = 0;
    snprintf(b, sizeof b, "%s", s);
    for (tok = strtok(b, ", "); tok; tok = strtok(NULL, ", ")) {
        char *end;
        long v = strtol(tok, &end, 10);
        if (*end || v < 1 || v > 65535 || c >= MAX_PORTS) return FALSE;
        arr[c++] = (int)v;
    }
    *n = c;
    return TRUE;
}

void ports_str(const int *a, int n, char *out, size_t sz)
{
    out[0] = 0;
    for (int i = 0; i < n; i++) {
        char t[16];
        snprintf(t, sizeof t, "%s%d", i ? "," : "", a[i]);
        strncat(out, t, sz - strlen(out) - 1);
    }
}

BOOL valid_dns(const char *s)
{
    if (!*s) return FALSE;
    for (; *s; s++)
        if (!((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'f') || *s == '.' || *s == ':' || *s == ',' || *s == ' ')) return FALSE;
    return TRUE;
}
BOOL json_val(const char *t, const char *section, const char *key, char *out, size_t sz)
{
    char pat[64];
    const char *p, *q;
    size_t n;
    snprintf(pat, sizeof pat, "\"%s\"", section);
    if (!(p = strstr(t, pat))) return FALSE;
    snprintf(pat, sizeof pat, "\"%s\"", key);
    if (!(p = strstr(p, pat))) return FALSE;
    if (!(p = strchr(p + strlen(pat), ':'))) return FALSE;
    if (!(p = strchr(p, '"'))) return FALSE;
    p++;
    if (!(q = strchr(p, '"'))) return FALSE;
    n = (size_t)(q - p);
    if (n == 0 || n >= sz) return FALSE;
    memcpy(out, p, n);
    out[n] = 0;
    return TRUE;
}

BOOL conf_get(const char *text, const char *key, char *out, size_t sz)
{
    const char *p = text;
    size_t kl = strlen(key);
    while (p && *p) {
        const char *line = p;
        while (*line == ' ' || *line == '\t') line++;
        if (!_strnicmp(line, key, kl)) {
            const char *q = line + kl;
            while (*q == ' ' || *q == '\t') q++;
            if (*q == '=') {
                const char *e;
                q++;
                while (*q == ' ' || *q == '\t') q++;
                e = q;
                while (*e && *e != '\r' && *e != '\n') e++;
                if ((size_t)(e - q) >= sz) return FALSE;
                memcpy(out, q, (size_t)(e - q));
                out[e - q] = 0;
                trim(out);
                return TRUE;
            }
        }
        p = strchr(p, '\n');
        if (p) p++;
    }
    return FALSE;
}
