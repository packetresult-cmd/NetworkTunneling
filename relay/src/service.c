/* service.c — systemd 유닛 설치/제거. 재부팅 후 자동 복구(X-02). */
#include "relay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UNIT_PATH "/etc/systemd/system/" SERVICE_NAME ".service"

static const char *UNIT_TMPL =
    "[Unit]\n"
    "Description=ARK Relay (WireGuard + nftables 게임 포트 중계)\n"
    "After=network-online.target nss-lookup.target\n"
    "Wants=network-online.target\n"
    "\n"
    "[Service]\n"
    "Type=oneshot\n"
    "RemainAfterExit=yes\n"
    "ExecStart=/usr/local/bin/relay _up\n"
    "ExecStop=/usr/local/bin/relay _down\n"
    "# 설정이 바뀌면 relay 가 직접 재적용하지만, 수동 reload 도 지원\n"
    "ExecReload=/usr/local/bin/relay _up\n"
    "\n"
    "[Install]\n"
    "WantedBy=multi-user.target\n";

int service_install(void) {
    if (!have_cmd("systemctl")) {
        log_warn("systemctl 이 없습니다. 재부팅 자동 복구는 건너뜁니다.");
        return 0;
    }
    if (G.dry_run) {
        printf("+ write %s\n%s", UNIT_PATH, UNIT_TMPL);
        printf("+ systemctl daemon-reload\n+ systemctl enable --now %s\n", SERVICE_NAME);
        return 0;
    }
    if (write_file(UNIT_PATH, UNIT_TMPL, 0644) != 0) { log_err("유닛 파일 쓰기 실패"); return -1; }
    const char *rl[] = { "systemctl", "daemon-reload", NULL };
    run(rl, NULL);
    const char *en[] = { "systemctl", "enable", SERVICE_NAME, NULL };  /* --now 없이: 지금 상태는 이미 apply 됨 */
    run(en, NULL);
    return 0;
}

int service_remove(void) {
    if (!have_cmd("systemctl")) return 0;
    if (G.dry_run) {
        printf("+ systemctl disable --now %s\n+ rm -f %s\n+ systemctl daemon-reload\n", SERVICE_NAME, UNIT_PATH);
        return 0;
    }
    const char *dis[] = { "systemctl", "disable", "--now", SERVICE_NAME, NULL };
    run(dis, NULL);
    const char *rm[] = { "rm", "-f", UNIT_PATH, NULL };
    run(rm, NULL);
    const char *rl[] = { "systemctl", "daemon-reload", NULL };
    run(rl, NULL);
    return 0;
}

char *service_status_json(void) {
    char *out = NULL;
    const char *argv[] = { "systemctl", "is-active", SERVICE_NAME, NULL };
    bool save = G.dry_run; G.dry_run = false;
    run(argv, &out); G.dry_run = save;
    char st[32] = "unknown";
    if (out) { trim(out); snprintf(st, sizeof st, "%s", out); free(out); }
    char *buf = malloc(64);
    snprintf(buf, 64, "\"%s\"", st);
    return buf;
}
