/* cmd_peer.c — relay add-peer: 게임 PC 등록 + 게임 PC용 WireGuard 설정 출력.
 *   relay add-peer --name gamepc --pubkey <KEY> [--ports 7777,27015] [--client-priv <KEY>]
 * --client-priv 를 주면 그 개인키로 완성된 .conf 를 출력한다(앱이 생성한 키 전달용).
 * 안 주면 여기서 새 키쌍을 만들어 개인키를 출력한다(단발 사용 후 저장 금지 권고). */
#include "relay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int cmd_add_peer(int argc, char **argv) {
    if (!is_root() && !G.dry_run) { log_err("root 권한이 필요합니다 (sudo)."); return EX_FAIL; }

    const char *name   = arg_str(argc, argv, "name", "gamepc");
    const char *pubkey = arg_str(argc, argv, "pubkey", NULL);
    const char *ports  = arg_str(argc, argv, "ports", NULL);
    const char *tports = arg_str(argc, argv, "tcp", NULL);
    const char *cpriv  = arg_str(argc, argv, "client-priv", NULL);
    bool gen           = arg_flag(argc, argv, "genkey") || (!pubkey && !cpriv);

    config_t c;
    if (config_load(&c) != 0) { log_err("먼저 `relay setup` 을 실행하세요."); return EX_FAIL; }

    char *genpriv = NULL, *genpub = NULL;
    if (gen) {
        genpriv = wg_genkey(&genpub);
        if (!genpriv || !genpub) { log_err("키 생성 실패"); return EX_FAIL; }
        pubkey = genpub;
        if (!cpriv) cpriv = genpriv;
    }
    if (!pubkey) { log_err("--pubkey 또는 --genkey 가 필요합니다."); return EX_ARGS; }

    peer_t *p = config_add_peer(&c, name);
    if (!p) { log_err("피어를 추가할 수 없습니다(최대 %d).", MAX_PEERS); return EX_FAIL; }
    snprintf(p->pubkey, sizeof p->pubkey, "%s", pubkey);
    if (ports)  p->ports.n_udp = split_ports(ports, p->ports.udp, MAX_PORTS);
    if (tports) p->ports.n_tcp = split_ports(tports, p->ports.tcp, MAX_PORTS);

    if (relay_apply(&c) != 0) return EX_FAIL;
    if (config_save(&c) != 0) return EX_FAIL;

    char *conf = wg_client_config(&c, p, cpriv);

    if (G.json) {
        jout *j = jout_begin();
        jout_kv_bool(j, "ok", true);
        jout_kv_str(j, "action", "add-peer");
        jout_kv_str(j, "name", p->name);
        jout_kv_str(j, "wg_ip", p->wg_ip);
        jout_kv_str(j, "pubkey", p->pubkey);
        jout_kv_str(j, "client_config", conf ? conf : "");
        if (gen && genpriv) jout_kv_str(j, "client_private_key", genpriv);
        char *s = jout_finish(j); printf("%s\n", s); free(s);
    } else {
        log_info("피어 '%s' 등록됨 (터널 주소 %s).", p->name, p->wg_ip);
        printf("\n----- 게임 PC 설정 (client-%s.conf) -----\n%s", p->name, conf ? conf : "");
        printf("-----------------------------------------\n");
        if (gen) printf("\n※ 위 설정의 PrivateKey 는 비밀입니다. 게임 PC로 안전하게 옮기고 임시 복사본은 지우세요.\n");
        printf("※ ARK 실행 인자에 MultiHome=%s 를 넣으면 목록에 VPS IP 로 뜹니다.\n", p->wg_ip);
    }
    free(conf); free(genpriv); free(genpub);
    return EX_OK;
}
