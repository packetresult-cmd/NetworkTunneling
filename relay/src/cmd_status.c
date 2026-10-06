/* cmd_status.c — relay status: 핸드셰이크, 포트별 패킷 수, 서비스/라이선스 상태. */
#include "relay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int cmd_status(int argc, char **argv) {
    (void)argc; (void)argv;
    config_t c;
    if (config_load(&c) != 0) { log_err("설정이 없습니다. 먼저 `relay setup`."); return EX_FAIL; }

    char *wgjson   = wg_dump_json(&c);
    char *counters = nft_counters_json(&c);
    char *svc      = service_status_json();
    char *token    = read_file(TOKEN_PATH);

    if (G.json) {
        jout *j = jout_begin();
        jout_kv_bool(j, "ok", true);
        jout_kv_str(j, "action", "status");
        jout_kv_str(j, "public_ip", c.public_ip);
        jout_kv_int(j, "wg_port", c.wg_port);
        jout_kv_raw(j, "service", svc);
        jout_kv_int(j, "peers", c.n_peers);
        jout_kv_raw(j, "wireguard", wgjson);
        jout_kv_raw(j, "ports", counters);
        jout_kv_bool(j, "license_token_present", token != NULL);
        char *s = jout_finish(j); printf("%s\n", s); free(s);
    } else {
        printf("중계 VPS 상태\n");
        printf("  공인 IP   : %s\n", c.public_ip[0] ? c.public_ip : "(미설정)");
        printf("  서비스    : %s\n", svc);
        printf("  피어 수   : %d\n", c.n_peers);
        printf("  라이선스  : %s\n", token ? "토큰 있음" : "없음(검증 전/후순위)");
        /* 핸드셰이크 요약 */
        printf("  WireGuard : %s\n", (strcmp(wgjson,"[]")==0) ? "핸드셰이크 피어 없음" : "활성");
        printf("  포트 카운터: %s\n", counters);
    }
    free(wgjson); free(counters); free(svc); free(token);
    return EX_OK;
}
