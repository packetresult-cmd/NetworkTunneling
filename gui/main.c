/* main.c
 * ASSM Tunnel Manager GUI (SDL3 + SDL3_ttf).
 *
 * GUI 는 화면만 담당하고, 실제 작업은 같은 폴더의 assm-tunnel CLI 를 실행해서 한다.
 * (CLI 에서 검증된 동작을 그대로 쓰고, 출력은 아래 "실행 기록" 에 실시간으로 보여준다)
 *   Windows: GUI 가 관리자 권한(매니페스트)으로 실행되고, CLI 는 그 권한을 물려받는다.
 *   Linux  : root 가 아니면 동작마다 pkexec 로 관리자 인증을 받는다.
 */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3_ttf/SDL_ttf.h>
#include "../src/platform.h"
#if ASSM_OS_LINUX
#include <unistd.h>
#endif
#include "fonts.h"
#include "ports.h"
#include "runner.h"
#include "ui.h"

#define APP_TITLE     "ASSM Tunnel Manager"
#define LOG_MAX_LINES 3000

typedef struct { char *text; Col color; int rows; int rows_w; } LogLine;

typedef struct {
    UI      ui;
    Runner  run;
    int     tab;                      /* 0 VPS, 1 게임 PC, 2 검증 */

    /* 열 포트 */
    bool    p7777, p7778, p27015, p27020;
    char    extra_udp[1024], extra_tcp[1024];
    bool    have_saved;
    char    saved_role[16], saved_udp[2048], saved_tcp[2048];

    /* VPS */
    char    public_ip[64], wg_port[8];
    bool    purge, disable_routing;
    /* 게임 PC */
    char    conf_path[1024];
    bool    keep_config;
    /* 검증 */
    char    target[128], qport[8], steam_key[128];

    /* 실행 기록 */
    LogLine *lines;
    int      nlines;
    char     partial[8192];
    float    scroll;                  /* 위에서부터 픽셀 */
    bool     follow;
    char     status[256];
    Col      status_col;

    /* 환경 */
    char    cli[1024];
    bool    cli_ok, elevated, use_pkexec;
    char    settings_file[1024];

    /* 파일 선택 대화상자 결과 (다른 스레드에서 올 수 있다) */
    SDL_Mutex *dlg_lock;
    char    dlg_path[1024];
    bool    dlg_ready;
} App;

/* ------------------------------------------------------------------ 실행 기록 */
static Col line_color(const char *s)
{
    if (!SDL_strncmp(s, "==> ", 4)) return COL_ACCENT;
    if (!SDL_strncmp(s, "$ ", 2)) return COL_DIM;
    if (SDL_strstr(s, "경고") == s) return COL_YELLOW;
    if (SDL_strstr(s, "실패") || SDL_strstr(s, "[실행 실패]") || SDL_strstr(s, "오류") == s ||
        SDL_strstr(s, "잘못된") == s || SDL_strstr(s, "알 수 없는") == s) return COL_RED;
    if (SDL_strstr(s, "완료") == s || SDL_strstr(s, "성공") == s || SDL_strstr(s, "점검 통과") == s || SDL_strstr(s, "OK:")) return COL_GREEN;
    return COL_TEXT;
}

/* 일부 한글 글꼴(나눔 등)에 없는 글자를 바꿔서 넣는다 */
static void fix_glyphs(char *s)
{
    char *p;
    while ((p = SDL_strstr(s, "\xE2\x86\x92")) != NULL) {   /* → */
        p[0] = '-'; p[1] = '>';
        SDL_memmove(p + 2, p + 3, SDL_strlen(p + 3) + 1);
    }
}

static void log_line(App *a, const char *s, Col c)
{
    if (a->nlines >= LOG_MAX_LINES) {
        SDL_free(a->lines[0].text);
        SDL_memmove(a->lines, a->lines + 1, sizeof(LogLine) * (size_t)(a->nlines - 1));
        a->nlines--;
    } else {
        LogLine *n = (LogLine *)SDL_realloc(a->lines, sizeof(LogLine) * (size_t)(a->nlines + 1));
        if (!n) return;
        a->lines = n;
    }
    a->lines[a->nlines].text = SDL_strdup(s);
    if (a->lines[a->nlines].text) fix_glyphs(a->lines[a->nlines].text);
    a->lines[a->nlines].color = c;
    a->lines[a->nlines].rows = 1;
    a->lines[a->nlines].rows_w = -1;
    a->nlines++;
}

/* 스트림 출력: 줄 단위로 나눠 넣고, 끝나지 않은 줄은 partial 에 남긴다 */
static void log_stream(App *a, const char *data, bool flush)
{
    for (const char *p = data; p && *p; p++) {
        size_t n = SDL_strlen(a->partial);
        if (*p == '\r') continue;
        if (*p == '\n') { log_line(a, a->partial, line_color(a->partial)); a->partial[0] = 0; continue; }
        if (n + 1 < sizeof a->partial) { a->partial[n] = *p; a->partial[n + 1] = 0; }
    }
    if (flush && a->partial[0]) { log_line(a, a->partial, line_color(a->partial)); a->partial[0] = 0; }
    a->follow = true;
}

static void log_clear(App *a)
{
    for (int i = 0; i < a->nlines; i++) SDL_free(a->lines[i].text);
    SDL_free(a->lines);
    a->lines = NULL;
    a->nlines = 0;
    a->scroll = 0;
}

static void log_copy(App *a)
{
    size_t total = 1;
    char *all;
    for (int i = 0; i < a->nlines; i++) total += SDL_strlen(a->lines[i].text) + 2;
    all = (char *)SDL_malloc(total);
    if (!all) return;
    all[0] = 0;
    for (int i = 0; i < a->nlines; i++) { SDL_strlcat(all, a->lines[i].text, total); SDL_strlcat(all, "\n", total); }
    SDL_SetClipboardText(all);
    SDL_free(all);
}

/* ------------------------------------------------------------------ 저장된 설정 (settings.conf) */
static bool conf_value(const char *t, const char *key, char *out, size_t sz)
{
    size_t kl = SDL_strlen(key);
    for (const char *p = t; p && *p;) {
        if (!SDL_strncmp(p, key, kl) && p[kl] == '=') {
            size_t n = 0;
            while (p[kl + 1 + n] && p[kl + 1 + n] != '\r' && p[kl + 1 + n] != '\n') n++;
            if (n >= sz) n = sz - 1;
            SDL_memcpy(out, p + kl + 1, n);
            out[n] = 0;
            return true;
        }
        p = SDL_strchr(p, '\n');
        if (p) p++;
    }
    return false;
}

/* 저장된 포트를 체크박스 + 추가 칸으로 나눠 채운다 */
static void apply_saved_ports(App *a, const char *udp, const char *tcp)
{
    PortSet u = { 0 }, t = { 0 }, rest = { 0 };
    char why[128];
    if (!ports_add_list(&u, udp, why, sizeof why) || !ports_add_list(&t, tcp, why, sizeof why)) return;
    a->p7777 = ports_has(&u, 7777);
    a->p7778 = ports_has(&u, 7778);
    a->p27015 = ports_has(&u, 27015);
    for (int i = 0; i < u.n; i++) if (u.v[i] != 7777 && u.v[i] != 7778 && u.v[i] != 27015) ports_add(&rest, u.v[i]);
    ports_format(&rest, a->extra_udp, sizeof a->extra_udp);
    rest.n = 0;
    a->p27020 = ports_has(&t, 27020);
    for (int i = 0; i < t.n; i++) if (t.v[i] != 27020) ports_add(&rest, t.v[i]);
    ports_format(&rest, a->extra_tcp, sizeof a->extra_tcp);
}

static void load_settings(App *a, bool fill_fields)
{
    size_t len = 0;
    char *t = (char *)SDL_LoadFile(a->settings_file, &len);
    char v[32];
    a->have_saved = false;
    if (!t) return;
    a->have_saved = conf_value(t, "role", a->saved_role, sizeof a->saved_role);
    if (!conf_value(t, "udp", a->saved_udp, sizeof a->saved_udp)) a->saved_udp[0] = 0;
    if (!conf_value(t, "tcp", a->saved_tcp, sizeof a->saved_tcp)) a->saved_tcp[0] = 0;
    if (fill_fields) {
        apply_saved_ports(a, a->saved_udp, a->saved_tcp);
        if (conf_value(t, "wg_port", v, sizeof v) && *v) SDL_strlcpy(a->wg_port, v, sizeof a->wg_port);
    }
    SDL_free(t);
}

/* 체크박스 + 추가 칸 → 최종 포트 목록. 오류가 있으면 false */
static bool build_ports(App *a, char *udp, size_t usz, char *tcp, size_t tsz, int *nu, int *nt, char *why, size_t wsz)
{
    PortSet u = { 0 }, t = { 0 };
    char w2[128];
    why[0] = 0;
    if (a->p7777) ports_add(&u, 7777);
    if (a->p7778) ports_add(&u, 7778);
    if (a->p27015) ports_add(&u, 27015);
    if (a->p27020) ports_add(&t, 27020);
    if (!ports_add_list(&u, a->extra_udp, w2, sizeof w2)) { SDL_snprintf(why, wsz, "추가 UDP: %s", w2); return false; }
    if (!ports_add_list(&t, a->extra_tcp, w2, sizeof w2)) { SDL_snprintf(why, wsz, "추가 TCP: %s", w2); return false; }
    ports_format(&u, udp, usz);
    ports_format(&t, tcp, tsz);
    *nu = u.n;
    *nt = t.n;
    return true;
}

/* ------------------------------------------------------------------ CLI 실행 */
static void run_cli(App *a, const char *title, const char *const *args)
{
    const char *argv[RUNNER_MAX_ARGS + 1];
    char shown[1024] = "$ assm-tunnel";
    int k = 0;

    if (runner_busy(&a->run)) return;
    if (!a->cli_ok) {
        log_line(a, "오류: assm-tunnel 실행 파일을 찾지 못했습니다. GUI 와 같은 폴더에 두세요.", COL_RED);
        return;
    }
#if ASSM_OS_LINUX
    if (!a->elevated) {
        if (!a->use_pkexec) {
            log_line(a, "오류: root 권한이 필요합니다. 'sudo assm-tunnel-gui' 로 실행하거나 polkit(pkexec)을 설치하세요.", COL_RED);
            return;
        }
        argv[k++] = "pkexec";
    }
#endif
    argv[k++] = a->cli;
    for (int i = 0; args[i] && k < RUNNER_MAX_ARGS; i++) {
        argv[k++] = args[i];
        SDL_strlcat(shown, " ", sizeof shown);
        /* 화면에는 API 키를 가린다 */
        SDL_strlcat(shown, (i > 0 && !SDL_strcmp(args[i - 1], "-steam-key")) ? "****" : args[i], sizeof shown);
    }
    argv[k] = NULL;
    log_line(a, "", COL_TEXT);
    log_line(a, shown, COL_DIM);
    a->follow = true;
    if (!runner_start(&a->run, argv, title)) {
        log_line(a, "오류: 실행 스레드를 만들지 못했습니다.", COL_RED);
        return;
    }
    SDL_snprintf(a->status, sizeof a->status, "실행 중: %s ...", title);
    a->status_col = COL_YELLOW;
}

static bool confirm(App *a, const char *title, const char *msg)
{
    const SDL_MessageBoxButtonData buttons[] = {
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "취소" },
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "계속" },
    };
    SDL_MessageBoxData d = { SDL_MESSAGEBOX_WARNING, a->ui.win, title, msg, 2, buttons, NULL };
    int id = 0;
    return SDL_ShowMessageBox(&d, &id) && id == 1;
}

static void SDLCALL on_file_chosen(void *ud, const char *const *files, int filter)
{
    App *a = (App *)ud;
    (void)filter;
    if (!files || !files[0]) return;
    SDL_LockMutex(a->dlg_lock);
    SDL_strlcpy(a->dlg_path, files[0], sizeof a->dlg_path);
    a->dlg_ready = true;
    SDL_UnlockMutex(a->dlg_lock);
}

/* 사용자 입력이 인자로 들어가기 전에 확인 (셸을 거치지 않지만 CLI 쪽 검증과 같은 범위로 미리 막는다) */
static bool safe_field(const char *s, const char *extra_ok)
{
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || SDL_strchr(extra_ok, c)) continue;
        return false;
    }
    return true;
}

/* ------------------------------------------------------------------ 화면 */
static float label(App *a, float x, float y, const char *s)
{
    ui_text(&a->ui, x, y, s, COL_DIM);
    return y + (float)a->ui.line_h + S(&a->ui, 4);
}

static float wrap_text(App *a, float x, float y, float w, const char *s, Col c)
{
    UI *ui = &a->ui;
    size_t len = SDL_strlen(s), pos = 0;
    char line[512];
    while (pos < len) {
        size_t n = ui_fit(ui, s + pos, len - pos, (int)w);
        if (n == 0) n = 1;
        if (n >= sizeof line) n = sizeof line - 1;
        SDL_memcpy(line, s + pos, n);
        line[n] = 0;
        ui_text(ui, x, y, line, c);
        y += (float)ui->line_h + S(ui, 2);
        pos += n;
    }
    return y;
}

static float draw_ports_panel(App *a, SDL_FRect r, bool busy)
{
    UI *ui = &a->ui;
    float x = r.x + S(ui, 14), y = r.y + S(ui, 12), w = r.w - S(ui, 28), fh = S(ui, 34);
    char udp[2048], tcp[2048], why[160], line[2600];
    int nu = 0, nt = 0;
    bool ok;

    ui_fill(ui, r, COL_PANEL);
    ui_text_bold(ui, x, y, "열 포트 (VPS 공인 IP -> 게임 PC 로 전달)", COL_TEXT);
    y += (float)ui->line_h + S(ui, 12);
    ui_checkbox(ui, &a->p7777, x, y, "7777  게임 (UDP)", &a->p7777, !busy);
    ui_checkbox(ui, &a->p7778, x + w / 2, y, "7778  Raw UDP (UDP)", &a->p7778, !busy);
    y += (float)ui->line_h + S(ui, 8);
    ui_checkbox(ui, &a->p27015, x, y, "27015  서버 목록 쿼리 (UDP)", &a->p27015, !busy);
    ui_checkbox(ui, &a->p27020, x + w / 2, y, "27020  RCON (TCP, 선택)", &a->p27020, !busy);
    y += (float)ui->line_h + S(ui, 14);

    y = label(a, x, y, "추가 UDP 포트 (여러 개·범위 가능, 최대 256개)");
    ui_textfield(ui, a->extra_udp, (SDL_FRect){ x, y, w, fh }, a->extra_udp, sizeof a->extra_udp, "예: 7779-7782,27016-27017  (서버 여러 대)", !busy);
    y += fh + S(ui, 10);
    y = label(a, x, y, "추가 TCP 포트");
    ui_textfield(ui, a->extra_tcp, (SDL_FRect){ x, y, w, fh }, a->extra_tcp, sizeof a->extra_tcp, "예: 27021", !busy);
    y += fh + S(ui, 12);

    ok = build_ports(a, udp, sizeof udp, tcp, sizeof tcp, &nu, &nt, why, sizeof why);
    if (ok) {
        SDL_snprintf(line, sizeof line, "열 UDP %d개: %s", nu, nu ? udp : "(없음)");
        y = wrap_text(a, x, y, w, line, nu ? COL_TEXT : COL_YELLOW);
        SDL_snprintf(line, sizeof line, "열 TCP %d개: %s", nt, nt ? tcp : "(없음)");
        y = wrap_text(a, x, y, w, line, COL_TEXT);
    } else {
        y = wrap_text(a, x, y, w, why, COL_RED);
    }
    y += S(ui, 4);
    if (a->have_saved) SDL_snprintf(line, sizeof line, "현재 적용됨(%s): UDP %s / TCP %s", a->saved_role,
                                    *a->saved_udp ? a->saved_udp : "없음", *a->saved_tcp ? a->saved_tcp : "없음");
    else SDL_snprintf(line, sizeof line, "아직 적용된 설정이 없습니다 (설치하면 저장됩니다)");
    y = wrap_text(a, x, y, w, line, COL_DIM);
    y += S(ui, 8);

    if (ui_button(ui, "apply_ports", (SDL_FRect){ x, y, w, fh }, "포트 변경만 바로 적용", ok && !busy && a->have_saved, BTN_NORMAL)) {
        const char *args[] = { "ports", "-udp", *udp ? udp : "-", "-tcp", *tcp ? tcp : "-", NULL };
        run_cli(a, "포트 변경", args);
    }
    y += fh + S(ui, 8);
    wrap_text(a, x, y, w, "포트를 바꾸면 VPS·게임 PC 양쪽과 클라우드 방화벽(Azure NSG 등)에도 같은 포트를 열어야 합니다.", COL_DIM);
    return ok;
}

static void two_buttons(App *a, float x, float y, float w, float h, const char *l1, const char *l2, bool en, ButtonStyle s1, ButtonStyle s2, bool *c1, bool *c2)
{
    float gap = S(&a->ui, 10), bw = (w - gap) / 2;
    *c1 = ui_button(&a->ui, l1, (SDL_FRect){ x, y, bw, h }, l1, en, s1);
    *c2 = l2 ? ui_button(&a->ui, l2, (SDL_FRect){ x + bw + gap, y, bw, h }, l2, en, s2) : false;
}

static void draw_vps(App *a, SDL_FRect r, bool busy, bool ports_ok)
{
    UI *ui = &a->ui;
    float x = r.x + S(ui, 14), y = r.y + S(ui, 12), w = r.w - S(ui, 28), fh = S(ui, 34), bh = S(ui, 38);
    char udp[2048], tcp[2048], why[160];
    int nu, nt;
    bool c1, c2;

    ui_fill(ui, r, COL_PANEL);
    ui_text_bold(ui, x, y, "VPS (게이트웨이)", COL_TEXT);
    y += (float)ui->line_h + S(ui, 12);
    y = label(a, x, y, "VPS 공인 IP");
    ui_textfield(ui, a->public_ip, (SDL_FRect){ x, y, w * 0.62f, fh }, a->public_ip, sizeof a->public_ip, "비우면 자동 감지", !busy);
    ui_text(ui, x + w * 0.62f + S(ui, 12), y - (float)ui->line_h - S(ui, 4), "WireGuard 포트", COL_DIM);
    ui_textfield(ui, a->wg_port, (SDL_FRect){ x + w * 0.62f + S(ui, 12), y, w * 0.38f - S(ui, 12), fh }, a->wg_port, sizeof a->wg_port, "51820", !busy);
    y += fh + S(ui, 16);

    build_ports(a, udp, sizeof udp, tcp, sizeof tcp, &nu, &nt, why, sizeof why);
    two_buttons(a, x, y, w, bh, "1. 사전 점검", "2. 설치 / 다시 적용", !busy, BTN_NORMAL, BTN_PRIMARY, &c1, &c2);
    if (c1) { const char *args[] = { "vps-check", NULL }; run_cli(a, "사전 점검", args); }
    if (c2) {
        if (!ports_ok) log_line(a, "포트 입력을 먼저 고치세요.", COL_RED);
        else if ((*a->public_ip && !safe_field(a->public_ip, ".")) || (*a->wg_port && !safe_field(a->wg_port, "")))
            log_line(a, "VPS 공인 IP / WireGuard 포트 형식이 올바르지 않습니다.", COL_RED);
        else {
            const char *args[12];
            int k = 0;
            args[k++] = "vps-setup";
            args[k++] = "-udp"; args[k++] = *udp ? udp : "-";
            args[k++] = "-tcp"; args[k++] = *tcp ? tcp : "-";
            if (*a->wg_port) { args[k++] = "-wg-port"; args[k++] = a->wg_port; }
            if (*a->public_ip) { args[k++] = "-public-ip"; args[k++] = a->public_ip; }
            args[k] = NULL;
            run_cli(a, "VPS 설치", args);
        }
    }
    y += bh + S(ui, 10);
    two_buttons(a, x, y, w, bh, "상태 보기", "포트 보기", !busy, BTN_NORMAL, BTN_NORMAL, &c1, &c2);
    if (c1) { const char *args[] = { "vps-status", NULL }; run_cli(a, "VPS 상태", args); }
    if (c2) { const char *args[] = { "ports", NULL }; run_cli(a, "포트 보기", args); }
    y += bh + S(ui, 22);

    ui_fill(ui, (SDL_FRect){ x, y - S(ui, 10), w, S(ui, 1) }, COL_BORDER);
    ui_checkbox(ui, &a->purge, x, y, "키·설정 파일까지 삭제", &a->purge, !busy);
    ui_checkbox(ui, &a->disable_routing, x + w / 2, y, "IP 포워딩 끄기", &a->disable_routing, !busy);
    y += (float)ui->line_h + S(ui, 10);
    if (ui_button(ui, "vps_uninstall", (SDL_FRect){ x, y, w, bh }, "VPS 구성 제거", !busy, BTN_DANGER)) {
        if (confirm(a, "VPS 구성 제거", "게임 PC 에서 먼저 터널을 끄거나 제거하셨나요?\nVPS 를 먼저 지우면 게임 PC 의 인터넷이 끊깁니다.")) {
            const char *args[6];
            int k = 0;
            args[k++] = "vps-uninstall"; args[k++] = "-force";
            if (a->purge) args[k++] = "-purge";
            if (a->disable_routing) args[k++] = "-disable-routing";
            args[k] = NULL;
            run_cli(a, "VPS 제거", args);
        }
    }
    y += bh + S(ui, 12);
    wrap_text(a, x, y, w, "VPS 는 Linux 를 권장합니다 (Windows 는 WinNAT 이 필요). 클라우드 방화벽에서 WireGuard 포트와 오른쪽 '열 포트' 를 허용하세요.", COL_DIM);
}

static void draw_gamepc(App *a, SDL_FRect r, bool busy, bool ports_ok)
{
    UI *ui = &a->ui;
    float x = r.x + S(ui, 14), y = r.y + S(ui, 12), w = r.w - S(ui, 28), fh = S(ui, 34), bh = S(ui, 38), bw = S(ui, 96);
    char udp[2048], tcp[2048], why[160];
    int nu, nt;
    bool c1, c2;

    ui_fill(ui, r, COL_PANEL);
    ui_text_bold(ui, x, y, "게임 PC (ARK 서버)", COL_TEXT);
    y += (float)ui->line_h + S(ui, 12);
    y = label(a, x, y, "client-gamepc.conf (VPS 설치 후 만들어진 파일)");
    ui_textfield(ui, a->conf_path, (SDL_FRect){ x, y, w - bw - S(ui, 8), fh }, a->conf_path, sizeof a->conf_path, "파일 경로", !busy);
    if (ui_button(ui, "browse", (SDL_FRect){ x + w - bw, y, bw, fh }, "찾아보기", !busy, BTN_NORMAL)) {
        static const SDL_DialogFileFilter filters[] = { { "WireGuard 설정 (*.conf)", "conf" }, { "모든 파일", "*" } };
        SDL_ShowOpenFileDialog(on_file_chosen, a, ui->win, filters, 2, NULL, false);
    }
    y += fh + S(ui, 16);

    build_ports(a, udp, sizeof udp, tcp, sizeof tcp, &nu, &nt, why, sizeof why);
    two_buttons(a, x, y, w, bh, "1. 설정 설치", "2. 터널 켜기", !busy, BTN_PRIMARY, BTN_PRIMARY, &c1, &c2);
    if (c1) {
        if (!*a->conf_path) log_line(a, "client-gamepc.conf 경로를 지정하세요.", COL_RED);
        else if (SDL_strchr(a->conf_path, '"')) log_line(a, "경로에 \" 문자는 쓸 수 없습니다.", COL_RED);
        else if (!ports_ok) log_line(a, "포트 입력을 먼저 고치세요.", COL_RED);
        else {
            const char *args[] = { "gamepc-install", "-config", a->conf_path, "-udp", *udp ? udp : "-", "-tcp", *tcp ? tcp : "-", NULL };
            run_cli(a, "게임 PC 설정 설치", args);
        }
    }
    if (c2) { const char *args[] = { "gamepc-up", NULL }; run_cli(a, "터널 켜기", args); }
    y += bh + S(ui, 10);
    two_buttons(a, x, y, w, bh, "터널 끄기", "상태 보기", !busy, BTN_NORMAL, BTN_NORMAL, &c1, &c2);
    if (c1) { const char *args[] = { "gamepc-down", NULL }; run_cli(a, "터널 끄기", args); }
    if (c2) { const char *args[] = { "gamepc-status", NULL }; run_cli(a, "게임 PC 상태", args); }
    y += bh + S(ui, 22);

    ui_fill(ui, (SDL_FRect){ x, y - S(ui, 10), w, S(ui, 1) }, COL_BORDER);
    ui_checkbox(ui, &a->keep_config, x, y, "설정 폴더(개인키) 남기기", &a->keep_config, !busy);
    y += (float)ui->line_h + S(ui, 10);
    if (ui_button(ui, "gamepc_uninstall", (SDL_FRect){ x, y, w, bh }, "게임 PC 설정 제거", !busy, BTN_DANGER)) {
        if (confirm(a, "게임 PC 설정 제거", "ARK 서버를 먼저 종료하셨나요?\n제거하면 서버가 Steam 목록에서 빠집니다.")) {
            const char *args[] = { "gamepc-uninstall", "-force", a->keep_config ? "-keep-config" : NULL, NULL };
            run_cli(a, "게임 PC 제거", args);
        }
    }
    y += bh + S(ui, 12);
    wrap_text(a, x, y, w, "ARK 실행 인자에 MultiHome=10.8.0.2 를 넣어야 합니다. 서버를 안 돌릴 때는 '터널 끄기' 로 집 회선으로 돌아갑니다.", COL_DIM);
}

static void draw_verify(App *a, SDL_FRect r, bool busy)
{
    UI *ui = &a->ui;
    float x = r.x + S(ui, 14), y = r.y + S(ui, 12), w = SDL_min(r.w - S(ui, 28), S(ui, 640)), fh = S(ui, 34), bh = S(ui, 38);

    ui_fill(ui, r, COL_PANEL);
    ui_text_bold(ui, x, y, "검증 (서버 쿼리 / Steam 목록)", COL_TEXT);
    y += (float)ui->line_h + S(ui, 12);
    y = label(a, x, y, "확인할 주소");
    ui_textfield(ui, a->target, (SDL_FRect){ x, y, w, fh }, a->target, sizeof a->target, "VPS 에서는 10.8.0.2, 외부에서는 VPS 공인 IP", !busy);
    y += fh + S(ui, 10);
    y = label(a, x, y, "쿼리 포트");
    ui_textfield(ui, a->qport, (SDL_FRect){ x, y, S(ui, 160), fh }, a->qport, sizeof a->qport, "27015", !busy);
    y += fh + S(ui, 10);
    y = label(a, x, y, "Steam Web API 키 (선택, Steam 목록 등록 확인용)");
    ui_textfield(ui, a->steam_key, (SDL_FRect){ x, y, w, fh }, a->steam_key, sizeof a->steam_key, "https://steamcommunity.com/dev/apikey", !busy);
    y += fh + S(ui, 16);
    if (ui_button(ui, "verify", (SDL_FRect){ x, y, S(ui, 200), bh }, "검증 실행", !busy, BTN_PRIMARY)) {
        if (!*a->target || !safe_field(a->target, ".-") || (*a->qport && !safe_field(a->qport, "")) || (*a->steam_key && !safe_field(a->steam_key, "")))
            log_line(a, "주소 / 포트 / API 키 형식을 확인하세요.", COL_RED);
        else {
            const char *args[10];
            int k = 0;
            args[k++] = "verify"; args[k++] = "-target"; args[k++] = a->target;
            if (*a->qport) { args[k++] = "-query-port"; args[k++] = a->qport; }
            if (*a->steam_key) { args[k++] = "-steam-key"; args[k++] = a->steam_key; }
            args[k] = NULL;
            run_cli(a, "검증", args);
        }
    }
    if (ui_button(ui, "wg_install", (SDL_FRect){ x + S(ui, 210), y, S(ui, 220), bh }, "WireGuard 설치/확인", !busy, BTN_NORMAL)) {
        const char *args[] = { "install-wireguard", NULL };
        run_cli(a, "WireGuard 설치", args);
    }
#if ASSM_OS_WINDOWS
    y += bh + S(ui, 22);
    ui_text_bold(ui, x, y, "Windows VPS 도구", COL_TEXT);
    y += (float)ui->line_h + S(ui, 8);
    wrap_text(a, x, y, w, "VPS 설치 중 'New-NetNat ... 잘못된 클래스입니다' 가 나오면, 이 Windows 에 WinNAT 관리 기능이 꺼져 있는 것입니다. "
                          "아래 버튼으로 Hyper-V(Home 은 HypervisorPlatform)를 켜고 재부팅하세요.", COL_DIM);
    y += 3 * ((float)ui->line_h + S(ui, 2)) + S(ui, 6);
    if (ui_button(ui, "winnat_enable", (SDL_FRect){ x, y, S(ui, 320), bh }, "WinNAT 기능 켜기 (재부팅 필요)", !busy, BTN_NORMAL)) {
        if (confirm(a, "WinNAT 기능 켜기", "Hyper-V(Home 은 HypervisorPlatform)를 켭니다. 재부팅이 필요하고,\n"
                                           "VirtualBox/VMware 같은 다른 가상화 프로그램의 동작 방식이 바뀔 수 있습니다.")) {
            const char *args[] = { "winnat-enable", "-force", NULL };
            run_cli(a, "WinNAT 기능 켜기", args);
        }
    }
#endif
}

static void draw_log(App *a, SDL_FRect r)
{
    UI *ui = &a->ui;
    float x = r.x + S(ui, 12), hy = r.y + S(ui, 10), bw = S(ui, 76), bh = S(ui, 28);
    SDL_FRect body;
    float lh = (float)ui->line_h + S(ui, 2), total = 0, y;
    int tw = (int)(r.w - S(ui, 36));

    ui_fill(ui, r, COL_PANEL);
    ui_text_bold(ui, x, hy, "실행 기록", COL_TEXT);
    if (a->status[0]) ui_text(ui, x + S(ui, 110), hy + S(ui, 2), a->status, a->status_col);
    if (ui_button(ui, "log_clear", (SDL_FRect){ r.x + r.w - bw - S(ui, 12), hy - S(ui, 2), bw, bh }, "지우기", true, BTN_NORMAL)) log_clear(a);
    if (ui_button(ui, "log_copy", (SDL_FRect){ r.x + r.w - 2 * bw - S(ui, 20), hy - S(ui, 2), bw, bh }, "복사", a->nlines > 0, BTN_NORMAL)) log_copy(a);

    body = (SDL_FRect){ r.x + S(ui, 8), r.y + S(ui, 44), r.w - S(ui, 16), r.h - S(ui, 52) };
    ui_fill(ui, body, COL_INPUT);

    /* 줄바꿈된 줄 수 계산 (너비가 바뀐 줄만) */
    for (int i = 0; i < a->nlines; i++) {
        LogLine *L = &a->lines[i];
        if (L->rows_w != tw) {
            size_t len = SDL_strlen(L->text), pos = 0;
            int rows = 0;
            while (pos < len) { size_t n = ui_fit(ui, L->text + pos, len - pos, tw); if (!n) n = 1; pos += n; rows++; }
            L->rows = rows ? rows : 1;
            L->rows_w = tw;
        }
        total += (float)L->rows * lh;
    }
    {
        float maxs = SDL_max(0.0f, total - (body.h - S(ui, 12)));
        if (ui_hit(ui, body) && ui->wheel != 0) { a->scroll -= ui->wheel * lh * 3; a->follow = false; }
        if (a->follow) a->scroll = maxs;
        if (a->scroll < 0) a->scroll = 0;
        if (a->scroll >= maxs) { a->scroll = maxs; a->follow = true; }
    }

    SDL_SetRenderClipRect(ui->ren, &(SDL_Rect){ (int)body.x, (int)body.y, (int)body.w, (int)body.h });
    y = body.y + S(ui, 6) - a->scroll;
    if (a->nlines == 0) ui_text(ui, body.x + S(ui, 10), body.y + S(ui, 8), "버튼을 누르면 실행 결과가 여기에 표시됩니다.", COL_DIM);
    for (int i = 0; i < a->nlines; i++) {
        LogLine *L = &a->lines[i];
        float h = (float)L->rows * lh;
        if (y + h >= body.y && y <= body.y + body.h) {
            size_t len = SDL_strlen(L->text), pos = 0;
            float yy = y;
            char seg[1024];
            while (pos < len) {
                size_t n = ui_fit(ui, L->text + pos, len - pos, tw);
                if (!n) n = 1;
                if (n >= sizeof seg) n = sizeof seg - 1;
                SDL_memcpy(seg, L->text + pos, n);
                seg[n] = 0;
                ui_text(ui, body.x + S(ui, 10), yy, seg, L->color);
                yy += lh;
                pos += n;
            }
        }
        y += h;
    }
    SDL_SetRenderClipRect(ui->ren, NULL);
}

static void draw(App *a)
{
    UI *ui = &a->ui;
    int W, H;
    bool busy = runner_busy(&a->run), ports_ok;
    float tabs_y, top, split, m = S(ui, 14);
    static const char *const tabs[] = { "VPS (게이트웨이)", "게임 PC", "검증" };
    char note[256];

    SDL_GetCurrentRenderOutputSize(ui->ren, &W, &H);
    SDL_SetRenderDrawColor(ui->ren, COL_BG.r, COL_BG.g, COL_BG.b, 255);
    SDL_RenderClear(ui->ren);

    /* 머리글 */
    ui_text_bold(ui, m, S(ui, 14), APP_TITLE, COL_TEXT);
#if ASSM_OS_WINDOWS
    SDL_snprintf(note, sizeof note, "Windows · 관리자 권한");
#else
    SDL_snprintf(note, sizeof note, "Linux · %s", a->elevated ? "root 권한" : (a->use_pkexec ? "동작마다 pkexec 인증" : "root 권한 없음"));
#endif
    {
        int w, h;
        ui_text_size(ui, note, &w, &h);
        ui_text(ui, (float)W - m - (float)w, S(ui, 16), note, COL_DIM);
        if (!a->cli_ok) {
            const char *warn = "assm-tunnel 실행 파일을 찾지 못했습니다";
            ui_text_size(ui, warn, &w, &h);
            ui_text(ui, (float)W - m - (float)w, S(ui, 16) + (float)h, warn, COL_RED);
        }
    }

    /* 탭 */
    tabs_y = S(ui, 54);
    for (int i = 0; i < 3; i++)
        if (ui_tab(ui, tabs[i], (SDL_FRect){ m + (float)i * S(ui, 168), tabs_y, S(ui, 164), S(ui, 38) }, tabs[i], a->tab == i)) a->tab = i;
    top = tabs_y + S(ui, 38);
    split = SDL_max(top + S(ui, 470), (float)H * 0.64f);
    if (split > (float)H - S(ui, 150)) split = (float)H - S(ui, 150);

    if (a->tab == 2) {
        draw_verify(a, (SDL_FRect){ m, top, (float)W - 2 * m, split - top }, busy);
    } else {
        float lw = SDL_min(S(ui, 520), ((float)W - 3 * m) * 0.5f);
        char u[2048], t[2048], why[160];
        int nu, nt;
        ports_ok = build_ports(a, u, sizeof u, t, sizeof t, &nu, &nt, why, sizeof why);
        if (a->tab == 0) draw_vps(a, (SDL_FRect){ m, top, (float)W - 3 * m - lw, split - top }, busy, ports_ok);
        else draw_gamepc(a, (SDL_FRect){ m, top, (float)W - 3 * m - lw, split - top }, busy, ports_ok);
        draw_ports_panel(a, (SDL_FRect){ (float)W - m - lw, top, lw, split - top }, busy);
    }
    draw_log(a, (SDL_FRect){ m, split + S(ui, 10), (float)W - 2 * m, (float)H - split - S(ui, 10) - m });
}

/* ------------------------------------------------------------------ 시작 */
static void find_cli(App *a)
{
    const char *base = SDL_GetBasePath();
#if ASSM_OS_WINDOWS
    const char *name = "assm-tunnel.exe";
#else
    const char *name = "assm-tunnel";
    static const char *const sys[] = { "/usr/local/bin/assm-tunnel", "/usr/bin/assm-tunnel" };
#endif
    SDL_PathInfo info;
    SDL_snprintf(a->cli, sizeof a->cli, "%s%s", base ? base : "", name);
    a->cli_ok = SDL_GetPathInfo(a->cli, &info) && info.type == SDL_PATHTYPE_FILE;
#if ASSM_OS_LINUX
    for (size_t i = 0; !a->cli_ok && i < SDL_arraysize(sys); i++) {
        SDL_strlcpy(a->cli, sys[i], sizeof a->cli);
        a->cli_ok = SDL_GetPathInfo(a->cli, &info) && info.type == SDL_PATHTYPE_FILE;
    }
#endif
}

static void init_env(App *a)
{
    SDL_PathInfo info;
#if ASSM_OS_WINDOWS
    const char *pd = SDL_getenv("ProgramData");
    SDL_snprintf(a->settings_file, sizeof a->settings_file, "%s\\ASSM-Tunnel\\settings.conf", pd ? pd : "C:\\ProgramData");
    a->elevated = true;   /* 매니페스트(requireAdministrator)로 실행된다 */
#else
    SDL_strlcpy(a->settings_file, "/etc/assm-tunnel/settings.conf", sizeof a->settings_file);
    a->elevated = geteuid() == 0;
    a->use_pkexec = (SDL_GetPathInfo("/usr/bin/pkexec", &info) && info.type == SDL_PATHTYPE_FILE) ||
                    (SDL_GetPathInfo("/bin/pkexec", &info) && info.type == SDL_PATHTYPE_FILE);
#endif
    (void)info;
    find_cli(a);
}

static void demo_content(App *a)
{
    SDL_strlcpy(a->extra_udp, "7779-7782,27016-27017", sizeof a->extra_udp);
    SDL_strlcpy(a->public_ip, "20.1.2.3", sizeof a->public_ip);
    SDL_strlcpy(a->conf_path, "C:\\Users\\홍길동\\Downloads\\client-gamepc.conf", sizeof a->conf_path);
    a->have_saved = true;
    SDL_strlcpy(a->saved_role, "vps", sizeof a->saved_role);
    SDL_strlcpy(a->saved_udp, "7777,7778,27015", sizeof a->saved_udp);
    log_stream(a, "$ assm-tunnel vps-setup -udp 7777-7782,27015-27017 -tcp - -public-ip 20.1.2.3\n"
                  "==> 사전 확인\n  PowerShell 환경: PS 5.1 / 64bit-process=True\n==> 키 준비\n  기존 키 재사용\n"
                  "==> WireGuard 서버 터널 설치\n  인터페이스 assm-gw 활성\n==> WinNAT 구성\n  UDP 7777-7782,27015-27017 -> 10.8.0.2 (같은 포트)\n"
                  "경고: 클라우드 방화벽에서 같은 포트를 열어야 합니다.\n완료.\n", true);
    SDL_strlcpy(a->status, "완료 (종료 코드 0)", sizeof a->status);
    a->status_col = COL_GREEN;
}

int main(int argc, char **argv)
{
    App *a;
    char font[1024];
    const char *shot = NULL, *exec_args = NULL;
    bool demo = false, quit = false, exec_done = false;
    int frames = 0;

    for (int i = 1; i < argc; i++) {
        if (!SDL_strcmp(argv[i], "--screenshot") && i + 1 < argc) shot = argv[++i];
        else if (!SDL_strcmp(argv[i], "--demo")) demo = true;
        else if (!SDL_strcmp(argv[i], "--exec") && i + 1 < argc) exec_args = argv[++i];   /* 테스트용: 시작하자마자 CLI 실행 */
    }

    SDL_SetAppMetadata(APP_TITLE, "1.2.0", "com.assm.tunnel");
    if (!SDL_Init(SDL_INIT_VIDEO)) { SDL_Log("SDL_Init: %s", SDL_GetError()); return 1; }
    if (!TTF_Init()) { SDL_Log("TTF_Init: %s", SDL_GetError()); return 1; }

    a = (App *)SDL_calloc(1, sizeof *a);
    if (!a) return 1;
    a->dlg_lock = SDL_CreateMutex();
    runner_init(&a->run);
    SDL_strlcpy(a->wg_port, "51820", sizeof a->wg_port);
    SDL_strlcpy(a->qport, "27015", sizeof a->qport);
    a->p7777 = a->p7778 = a->p27015 = true;
    a->follow = true;
    init_env(a);
    load_settings(a, true);
    for (int i = 1; i < argc; i++) if (!SDL_strcmp(argv[i], "--tab") && i + 1 < argc) a->tab = SDL_atoi(argv[++i]) % 3;
    if (demo) demo_content(a);

    {
        SDL_Window *win = NULL;
        SDL_Renderer *ren = NULL;
        if (!SDL_CreateWindowAndRenderer(APP_TITLE, 1100, 820, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY, &win, &ren)) {
            SDL_Log("window: %s", SDL_GetError());
            return 1;
        }
        SDL_SetWindowMinimumSize(win, 900, 680);
        SDL_SetRenderVSync(ren, 1);
        if (!find_korean_font(font, sizeof font)) {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, APP_TITLE,
                "한글 글꼴을 찾지 못했습니다.\nLinux: fonts-noto-cjk 또는 fonts-nanum 패키지를 설치하거나 ASSM_GUI_FONT 환경 변수로 글꼴 파일을 지정하세요.", win);
            return 1;
        }
        if (!ui_init(&a->ui, win, ren, font)) { SDL_Log("font: %s", SDL_GetError()); return 1; }
    }
    if (!a->cli_ok) log_line(a, "assm-tunnel 실행 파일을 찾지 못했습니다. GUI 와 같은 폴더에 두세요.", COL_RED);
    if (exec_args) {
        static char buf[1024];
        const char *args[24];
        char *save = NULL;
        int k = 0;
        SDL_strlcpy(buf, exec_args, sizeof buf);
        for (char *t = SDL_strtok_r(buf, " ", &save); t && k < 23; t = SDL_strtok_r(NULL, " ", &save)) args[k++] = t;
        args[k] = NULL;
        run_cli(a, "테스트 실행", args);
    }

    while (!quit) {
        SDL_Event e;
        bool busy = runner_busy(&a->run);
        ui_begin(&a->ui);
        if (SDL_WaitEventTimeout(&e, busy ? 30 : 250)) {
            do {
                if (e.type == SDL_EVENT_QUIT) {
                    if (runner_busy(&a->run))
                        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, APP_TITLE, "실행 중인 작업이 끝나면 닫힙니다. (중간에 끊으면 설정이 반쯤 남습니다)", a->ui.win);
                    quit = true;
                }
                ui_event(&a->ui, &e);
            } while (SDL_PollEvent(&e));
        }

        /* 실행 결과 받기 */
        {
            bool done = false;
            int code = 0;
            char *out = runner_take(&a->run, &done, &code);
            if (out) { log_stream(a, out, false); SDL_free(out); }
            if (done) {
                exec_done = true;
                log_stream(a, "", true);
                if (code == 0) { SDL_snprintf(a->status, sizeof a->status, "%s: 완료", a->run.title); a->status_col = COL_GREEN; }
                else { SDL_snprintf(a->status, sizeof a->status, "%s: 실패 (종료 코드 %d) - 위 기록을 확인하세요", a->run.title, code); a->status_col = COL_RED; }
                load_settings(a, false);   /* 적용된 포트 표시 갱신 */
            }
        }
        /* 파일 선택 결과 */
        SDL_LockMutex(a->dlg_lock);
        if (a->dlg_ready) { SDL_strlcpy(a->conf_path, a->dlg_path, sizeof a->conf_path); a->dlg_ready = false; }
        SDL_UnlockMutex(a->dlg_lock);

        draw(a);
        ui_end(&a->ui);

        if (shot && (!exec_args || exec_done) && ++frames >= 3) {
            SDL_Surface *s = SDL_RenderReadPixels(a->ui.ren, NULL);
            if (!s || !SDL_SavePNG(s, shot)) SDL_Log("screenshot: %s", SDL_GetError());
            SDL_DestroySurface(s);
            quit = true;
        }
        SDL_RenderPresent(a->ui.ren);
    }

    runner_quit(&a->run);
    log_clear(a);
    ui_quit(&a->ui);
    SDL_DestroyRenderer(a->ui.ren);
    SDL_DestroyWindow(a->ui.win);
    SDL_DestroyMutex(a->dlg_lock);
    SDL_free(a);
    TTF_Quit();
    SDL_Quit();
    return 0;
}
