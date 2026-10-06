/* jout.c — 의존성 없는 아주 작은 JSON 출력기. 평평한 객체 + 객체 배열만 지원. */
#include "relay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct jout {
    char  *buf;
    size_t len, cap;
    bool   need_comma;  /* 현재 컨테이너에서 다음 요소 앞에 콤마가 필요한가 */
};

static void ap(jout *j, const char *s) {
    size_t n = strlen(s);
    if (j->len + n + 1 > j->cap) {
        while (j->len + n + 1 > j->cap) j->cap = j->cap ? j->cap * 2 : 256;
        j->buf = realloc(j->buf, j->cap);
    }
    memcpy(j->buf + j->len, s, n);
    j->len += n;
    j->buf[j->len] = '\0';
}

static void ap_esc(jout *j, const char *s) {
    ap(j, "\"");
    char tmp[8];
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        switch (*p) {
            case '"':  ap(j, "\\\""); break;
            case '\\': ap(j, "\\\\"); break;
            case '\n': ap(j, "\\n");  break;
            case '\r': ap(j, "\\r");  break;
            case '\t': ap(j, "\\t");  break;
            default:
                if (*p < 0x20) { snprintf(tmp, sizeof tmp, "\\u%04x", *p); ap(j, tmp); }
                else { tmp[0] = (char)*p; tmp[1] = '\0'; ap(j, tmp); }
        }
    }
    ap(j, "\"");
}

static void pre_key(jout *j) { if (j->need_comma) ap(j, ","); j->need_comma = true; }

jout *jout_begin(void) {
    jout *j = calloc(1, sizeof *j);
    ap(j, "{");
    j->need_comma = false;
    return j;
}

void jout_kv_str(jout *j, const char *k, const char *v) {
    pre_key(j); ap_esc(j, k); ap(j, ":"); ap_esc(j, v ? v : "");
}
void jout_kv_int(jout *j, const char *k, long v) {
    char b[32]; snprintf(b, sizeof b, "%ld", v);
    pre_key(j); ap_esc(j, k); ap(j, ":"); ap(j, b);
}
void jout_kv_bool(jout *j, const char *k, bool v) {
    pre_key(j); ap_esc(j, k); ap(j, ":"); ap(j, v ? "true" : "false");
}
void jout_kv_raw(jout *j, const char *k, const char *raw_json) {
    pre_key(j); ap_esc(j, k); ap(j, ":"); ap(j, (raw_json && *raw_json) ? raw_json : "null");
}
void jout_arr_begin(jout *j, const char *k) {
    pre_key(j); ap_esc(j, k); ap(j, ":["); j->need_comma = false;
}
void jout_arr_obj_begin(jout *j) { if (j->need_comma) ap(j, ","); ap(j, "{"); j->need_comma = false; }
void jout_arr_obj_end(jout *j)   { ap(j, "}"); j->need_comma = true; }
void jout_arr_end(jout *j)       { ap(j, "]"); j->need_comma = true; }

char *jout_finish(jout *j) {
    ap(j, "}");
    char *out = j->buf;
    free(j);
    return out;
}
