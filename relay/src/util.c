/* util.c — 프로세스 실행(쉘 미사용), 파일/문자열 유틸 */
#include "relay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <ctype.h>

g_opts_t G;

static void print_argv(const char *const argv[]) {
    fprintf(stderr, "+ ");
    for (int i = 0; argv[i]; i++) fprintf(stderr, "%s%s", i ? " " : "", argv[i]);
    fprintf(stderr, "\n");
}

int run_in(const char *const argv[], const char *stdin_data, char **out) {
    if (out) *out = NULL;
    if (G.dry_run) { print_argv(argv); if (out) *out = strdup(""); return 0; }
    if (G.verbose > 0) print_argv(argv);

    int inpipe[2] = {-1, -1}, outpipe[2] = {-1, -1};
    if (stdin_data && pipe(inpipe) != 0) return -1;
    if (out && pipe(outpipe) != 0) { if (stdin_data){close(inpipe[0]);close(inpipe[1]);} return -1; }

    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        if (stdin_data) { dup2(inpipe[0], 0); close(inpipe[0]); close(inpipe[1]); }
        if (out)        { dup2(outpipe[1], 1); close(outpipe[0]); close(outpipe[1]); }
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
    if (stdin_data) {
        close(inpipe[0]);
        size_t len = strlen(stdin_data), off = 0;
        while (off < len) {
            ssize_t w = write(inpipe[1], stdin_data + off, len - off);
            if (w <= 0) break;
            off += (size_t)w;
        }
        close(inpipe[1]);
    }
    if (out) {
        close(outpipe[1]);
        size_t cap = 4096, n = 0;
        char *buf = malloc(cap);
        if (buf) {
            ssize_t r;
            while ((r = read(outpipe[0], buf + n, cap - n - 1)) > 0) {
                n += (size_t)r;
                if (n + 1 >= cap) { cap *= 2; char *nb = realloc(buf, cap); if (!nb) break; buf = nb; }
            }
            buf[n] = '\0';
            *out = buf;
        }
        close(outpipe[0]);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

int run(const char *const argv[], char **out) { return run_in(argv, NULL, out); }

bool have_cmd(const char *name) {
    char buf[256];
    snprintf(buf, sizeof buf, "command -v %s >/dev/null 2>&1", name);
    const char *argv[] = { "sh", "-c", buf, NULL };
    /* dry-run 중에도 실제로 확인해야 하므로 fork 직접 */
    pid_t pid = fork();
    if (pid == 0) { int fd = open("/dev/null", O_WRONLY); if (fd>=0){dup2(fd,1);dup2(fd,2);} execvp(argv[0], (char *const *)argv); _exit(127); }
    int st = 0; waitpid(pid, &st, 0);
    return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

bool is_root(void) { return geteuid() == 0; }

bool file_exists(const char *path) { struct stat s; return stat(path, &s) == 0; }

int write_file(const char *path, const char *data, int mode) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0) return -1;
    size_t len = strlen(data), off = 0;
    while (off < len) { ssize_t w = write(fd, data + off, len - off); if (w <= 0) { close(fd); return -1; } off += (size_t)w; }
    if (fchmod(fd, mode) != 0) { /* best effort */ }
    close(fd);
    return 0;
}

char *read_file(const char *path) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    size_t cap = 4096, n = 0;
    char *buf = malloc(cap);
    if (!buf) { close(fd); return NULL; }
    ssize_t r;
    while ((r = read(fd, buf + n, cap - n - 1)) > 0) {
        n += (size_t)r;
        if (n + 1 >= cap) { cap *= 2; char *nb = realloc(buf, cap); if (!nb) { free(buf); close(fd); return NULL; } buf = nb; }
    }
    buf[n] = '\0';
    close(fd);
    return buf;
}

int mkdir_p(const char *path, int mode) {
    char tmp[512]; snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') { *p = '\0'; if (mkdir(tmp, mode) != 0 && errno != EEXIST) return -1; *p = '/'; }
    }
    if (mkdir(tmp, mode) != 0 && errno != EEXIST) return -1;
    return 0;
}

char *trim(char *s) {
    if (!s) return s;
    while (*s && isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = '\0';
    return s;
}

int split_ports(const char *csv, int *out, int max) {
    int n = 0;
    if (!csv || !*csv) return 0;
    char *copy = strdup(csv), *save = NULL;
    for (char *t = strtok_r(copy, ", ", &save); t && n < max; t = strtok_r(NULL, ", ", &save)) {
        int p = atoi(t);
        if (p > 0 && p < 65536) out[n++] = p;
    }
    free(copy);
    return n;
}

char *ports_join(const int *arr, int n) {
    char *buf = malloc(n * 7 + 1); if (!buf) return NULL;
    buf[0] = '\0'; int off = 0;
    for (int i = 0; i < n; i++) off += sprintf(buf + off, "%s%d", i ? "," : "", arr[i]);
    return buf;
}

bool detect_wan_iface(char *buf, size_t n) {
    char *out = NULL;
    const char *argv[] = { "ip", "-o", "route", "get", "1.1.1.1", NULL };
    /* dry-run 이어도 탐지는 실제로 */
    bool save = G.dry_run; G.dry_run = false;
    int rc = run(argv, &out); G.dry_run = save;
    if (rc != 0 || !out) { free(out); return false; }
    /* ... dev <iface> ... */
    char *dev = strstr(out, " dev ");
    bool ok = false;
    if (dev) { dev += 5; char *end = strpbrk(dev, " \t\n"); if (end) *end = '\0'; snprintf(buf, n, "%s", dev); ok = buf[0] != '\0'; }
    free(out);
    return ok;
}

bool detect_public_ip(char *buf, size_t n) {
    /* 1) 기본 라우트 소스 주소 */
    char *out = NULL;
    const char *argv[] = { "ip", "-o", "route", "get", "1.1.1.1", NULL };
    bool save = G.dry_run; G.dry_run = false;
    int rc = run(argv, &out); G.dry_run = save;
    if (rc == 0 && out) {
        char *src = strstr(out, " src ");
        if (src) { src += 5; char *end = strpbrk(src, " \t\n"); if (end) *end = '\0'; snprintf(buf, n, "%s", src); free(out); return buf[0] != '\0'; }
    }
    free(out);
    return false;
}

bool confirm(const char *question) {
    if (G.yes) return true;
    fprintf(stderr, "%s [y/N] ", question);
    fflush(stderr);
    int c = getchar();
    return c == 'y' || c == 'Y';
}
