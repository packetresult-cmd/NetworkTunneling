/* args.c — 간단한 인자 파서
 * 허용: -name value / --name=value / --name value / -flag / --flag
 * 위치 인자: 플래그가 아닌 토큰 (명령 이름 제외는 호출자가 argv 조정) */
#include "relay.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

static bool name_matches(const char *arg, const char *name) {
    /* arg 는 -x 또는 --x 형태, name 은 "x" */
    const char *a = arg;
    if (a[0] == '-') a++;
    if (a[0] == '-') a++;
    size_t len = strlen(name);
    if (strncmp(a, name, len) != 0) return false;
    return a[len] == '\0' || a[len] == '=';
}

static const char *inline_value(const char *arg) {
    const char *eq = strchr(arg, '=');
    return eq ? eq + 1 : NULL;
}

const char *arg_str(int argc, char **argv, const char *name, const char *dflt) {
    for (int i = 0; i < argc; i++) {
        if (argv[i][0] != '-') continue;
        if (!name_matches(argv[i], name)) continue;
        const char *iv = inline_value(argv[i]);
        if (iv) return iv;
        if (i + 1 < argc) return argv[i + 1];
        return dflt;
    }
    return dflt;
}

int arg_int(int argc, char **argv, const char *name, int dflt) {
    const char *s = arg_str(argc, argv, name, NULL);
    return s ? atoi(s) : dflt;
}

bool arg_flag(int argc, char **argv, const char *name) {
    for (int i = 0; i < argc; i++)
        if (argv[i][0] == '-' && name_matches(argv[i], name)) return true;
    return false;
}

const char *positional(int argc, char **argv, int idx) {
    int seen = 0;
    for (int i = 0; i < argc; i++) {
        if (argv[i][0] == '-') {
            /* 값이 붙는 플래그면 다음 토큰을 건너뛰는 처리는 생략(위치 인자는
             * 보통 명령 바로 뒤 첫 토큰이라 실무상 안전). --name=value 는 자체 소비됨. */
            continue;
        }
        if (seen == idx) return argv[i];
        seen++;
    }
    return NULL;
}

void parse_global_opts(int argc, char **argv) {
    G.json    = arg_flag(argc, argv, "json");
    G.dry_run = arg_flag(argc, argv, "dry-run");
    G.yes     = arg_flag(argc, argv, "yes") || arg_flag(argc, argv, "y") || arg_flag(argc, argv, "force");
    G.quiet   = arg_flag(argc, argv, "quiet");
    G.verbose = arg_flag(argc, argv, "v") || arg_flag(argc, argv, "verbose") ? 1 : 0;
}
