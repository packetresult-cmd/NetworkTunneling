/* cmd_check.c — relay check: VPS 쪽에서 게임 서버가 실제로 응답하는지 점검.
 *   - 각 피어의 터널 주소 쿼리 포트로 A2S_INFO 를 보내 응답 확인(U/X 자가진단의 근거).
 *   - 공인 IP 로도 A2S 를 보내 DNAT 경로가 살아 있는지 확인(T-04). */
#include "relay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int cmd_check(int argc, char **argv) {
    config_t c;
    if (config_load(&c) != 0) { log_err("설정이 없습니다. 먼저 `relay setup`."); return EX_FAIL; }

    int qport      = arg_int(argc, argv, "query-port", DEF_QUERY_PORT);
    int timeout_ms = arg_int(argc, argv, "timeout", 3000);

    jout *j = G.json ? jout_begin() : NULL;
    if (j) { jout_kv_str(j, "action", "check"); jout_arr_begin(j, "results"); }

    int fails = 0;

    /* 1) 각 피어 터널 주소로 직접 쿼리 */
    for (int i = 0; i < c.n_peers; i++) {
        peer_t *p = &c.peers[i];
        if (!p->pubkey[0]) continue;
        char name[256];
        int rc = G.dry_run ? 0 : a2s_info(p->wg_ip, qport, timeout_ms, name, sizeof name);
        if (rc != 0) fails++;
        if (j) {
            jout_arr_obj_begin(j);
            jout_kv_str(j, "target", "peer");
            jout_kv_str(j, "name", p->name);
            jout_kv_str(j, "host", p->wg_ip);
            jout_kv_int(j, "query_port", qport);
            jout_kv_bool(j, "responded", rc == 0);
            if (rc == 0) jout_kv_str(j, "server_name", name);
            jout_arr_obj_end(j);
        } else {
            printf("  피어 %-12s %s:%d  %s%s%s\n", p->name, p->wg_ip, qport,
                   rc==0 ? "응답 OK" : "무응답",
                   rc==0 ? " — " : "", rc==0 ? name : "");
        }
    }

    /* 2) 공인 IP 경로(DNAT) 점검 — T-04 */
    if (c.public_ip[0]) {
        char name[256];
        int rc = G.dry_run ? 0 : a2s_info(c.public_ip, qport, timeout_ms, name, sizeof name);
        if (rc != 0) fails++;
        if (j) {
            jout_arr_obj_begin(j);
            jout_kv_str(j, "target", "public");
            jout_kv_str(j, "host", c.public_ip);
            jout_kv_int(j, "query_port", qport);
            jout_kv_bool(j, "responded", rc == 0);
            if (rc == 0) jout_kv_str(j, "server_name", name);
            jout_arr_obj_end(j);
        } else {
            printf("  공인 IP %-9s %s:%d  %s\n", "", c.public_ip, qport, rc==0 ? "응답 OK (DNAT 정상)" : "무응답");
        }
    }

    if (j) {
        jout_arr_end(j);
        jout_kv_bool(j, "ok", fails == 0);
        jout_kv_int(j, "failures", fails);
        char *s = jout_finish(j); printf("%s\n", s); free(s);
    } else if (!G.dry_run) {
        printf("\n%s (실패 %d건)\n", fails==0 ? "모든 점검 통과" : "일부 점검 실패", fails);
    }
    return fails == 0 ? EX_OK : EX_FAIL;
}
