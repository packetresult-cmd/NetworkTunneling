/* wg.c — WireGuard 키/인터페이스/피어/핸드셰이크. wireguard-tools(wg)와 iproute2(ip) 호출. */
#include "relay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 새 키쌍 생성: priv(malloc) 반환, pub_out 에 공개키(malloc) */
char *wg_genkey(char **pub_out) {
    char *priv = NULL;
    const char *gk[] = { "wg", "genkey", NULL };
    bool save = G.dry_run; G.dry_run = false;              /* 키 생성은 항상 실제로 */
    if (run(gk, &priv) != 0 || !priv) { G.dry_run = save; return NULL; }
    trim(priv);
    if (pub_out) {
        const char *pk[] = { "wg", "pubkey", NULL };
        run_in(pk, priv, pub_out);
        if (*pub_out) trim(*pub_out);
    }
    G.dry_run = save;
    return priv;
}

int wg_ensure_keys(config_t *c, bool regenerate) {
    if (!regenerate && file_exists(KEY_PRIV) && file_exists(KEY_PUB)) {
        c->has_server_keys = true;
        return 0;
    }
    if (G.dry_run) {   /* 미리보기: 실제 키 생성 없이 진행 */
        printf("+ wg genkey > %s ; wg pubkey > %s\n", KEY_PRIV, KEY_PUB);
        c->has_server_keys = true;
        return 0;
    }
    if (!have_cmd("wg")) { log_err("wg 명령이 없습니다. wireguard-tools 를 설치하세요."); return -1; }
    char *pub = NULL;
    char *priv = wg_genkey(&pub);
    if (!priv || !pub) { free(priv); free(pub); log_err("WireGuard 키 생성 실패"); return -1; }
    mkdir_p(ETC_DIR, 0700);
    char withnl[256];
    snprintf(withnl, sizeof withnl, "%s\n", priv);
    if (write_file(KEY_PRIV, withnl, 0600) != 0) { free(priv); free(pub); return -1; }
    snprintf(withnl, sizeof withnl, "%s\n", pub);
    if (write_file(KEY_PUB, withnl, 0644) != 0) { free(priv); free(pub); return -1; }
    free(priv); free(pub);
    c->has_server_keys = true;
    log_info("서버 WireGuard 키 생성됨 (%s)", KEY_PRIV);
    return 0;
}

char *wg_server_pubkey(void) {
    char *p = read_file(KEY_PUB);
    if (p) trim(p);
    return p;
}

/* 인터페이스를 config 대로 올린다. 이미 있으면 설정만 맞춘다(멱등). */
int wg_iface_up(const config_t *c) {
    char addr[64]; snprintf(addr, sizeof addr, "%s/%s", c->server_ip,
                            strchr(c->subnet, '/') ? strchr(c->subnet, '/') + 1 : "24");
    char mtu[16]; snprintf(mtu, sizeof mtu, "%d", c->mtu);
    char port[16]; snprintf(port, sizeof port, "%d", c->wg_port);

    /* 인터페이스가 없으면 생성 (있으면 에러 무시) */
    const char *add[] = { "ip", "link", "add", c->wg_iface, "type", "wireguard", NULL };
    run(add, NULL);
    const char *mtuc[] = { "ip", "link", "set", "mtu", mtu, "dev", c->wg_iface, NULL };
    run(mtuc, NULL);

    /* 개인키 + 리슨 포트 */
    const char *setk[] = { "wg", "set", c->wg_iface, "listen-port", port, "private-key", KEY_PRIV, NULL };
    if (run(setk, NULL) != 0 && !G.dry_run) { log_err("wg set 실패"); return -1; }

    /* 주소: 중복이면 무시되도록 먼저 비우지 않고 add (이미 있으면 에러 무시) */
    const char *addrc[] = { "ip", "addr", "add", addr, "dev", c->wg_iface, NULL };
    run(addrc, NULL);

    const char *upc[] = { "ip", "link", "set", "up", "dev", c->wg_iface, NULL };
    if (run(upc, NULL) != 0 && !G.dry_run) { log_err("인터페이스 up 실패"); return -1; }

    return wg_sync_peers(c);
}

int wg_iface_down(const config_t *c) {
    const char *del[] = { "ip", "link", "del", c->wg_iface, NULL };
    run(del, NULL);   /* 없으면 에러 무시 */
    return 0;
}

/* config 의 피어들을 wg 에 반영. AllowedIPs 는 각 피어의 터널 /32 만 → 부분 터널. */
int wg_sync_peers(const config_t *c) {
    for (int i = 0; i < c->n_peers; i++) {
        const peer_t *p = &c->peers[i];
        if (!p->pubkey[0]) continue;
        char allowed[64]; snprintf(allowed, sizeof allowed, "%s/32", p->wg_ip);
        const char *setp[] = { "wg", "set", c->wg_iface, "peer", p->pubkey,
                         "allowed-ips", allowed, NULL };
        if (run(setp, NULL) != 0 && !G.dry_run)
            log_warn("피어 %s 설정 실패", p->name);
    }
    return 0;
}

/* wg show <iface> dump → JSON 배열. 1열=인터페이스, 이후=피어.
 * 피어 열: pubkey, psk, endpoint, allowed-ips, latest-handshake, rx, tx, keepalive */
char *wg_dump_json(const config_t *c) {
    char *out = NULL;
    const char *argv[] = { "wg", "show", c->wg_iface, "dump", NULL };
    bool save = G.dry_run; G.dry_run = false;
    int rc = run(argv, &out); G.dry_run = save;
    if (rc != 0 || !out) { free(out); return strdup("[]"); }

    /* 간단히 수작업으로 JSON 배열 구성 */
    size_t cap = 1024, len = 0; char *j = malloc(cap); j[0] = '\0';
    #define J(s) do{ size_t n=strlen(s); if(len+n+1>cap){cap=(len+n+1)*2;j=realloc(j,cap);} memcpy(j+len,s,n); len+=n; j[len]='\0'; }while(0)
    J("[");
    char *save2 = NULL; int lineno = 0; bool first = true;
    for (char *line = strtok_r(out, "\n", &save2); line; line = strtok_r(NULL, "\n", &save2), lineno++) {
        if (lineno == 0) continue; /* 인터페이스 행 건너뜀 */
        char *f[8] = {0}; int nf = 0; char *s3 = NULL;
        for (char *tk = strtok_r(line, "\t", &s3); tk && nf < 8; tk = strtok_r(NULL, "\t", &s3)) f[nf++] = tk;
        if (nf < 7) continue;
        if (!first) J(",");
        first = false;
        char buf[512];
        snprintf(buf, sizeof buf,
            "{\"pubkey\":\"%s\",\"endpoint\":\"%s\",\"allowed_ips\":\"%s\",\"latest_handshake\":%s,\"rx_bytes\":%s,\"tx_bytes\":%s}",
            f[0], strcmp(f[2],"(none)")?f[2]:"", f[3], f[4], f[5], f[6]);
        J(buf);
    }
    J("]");
    #undef J
    free(out);
    return j;
}

/* 게임 PC용 클라이언트 설정(.conf) 생성. 부분 터널: AllowedIPs = 서버 터널 /32 뿐. */
char *wg_client_config(const config_t *c, const peer_t *p, const char *client_priv) {
    char *srvpub = wg_server_pubkey();
    char *buf = malloc(2048); if (!buf) { free(srvpub); return NULL; }
    snprintf(buf, 2048,
        "[Interface]\n"
        "# 게임 PC. 이 개인키는 비밀입니다.\n"
        "PrivateKey = %s\n"
        "Address = %s/32\n"
        "MTU = %d\n"
        "\n"
        "[Peer]\n"
        "# 중계 VPS\n"
        "PublicKey = %s\n"
        "Endpoint = %s:%d\n"
        "# 부분 터널: 서버 터널 주소만 라우팅 → 웹 등 나머지는 집 회선으로 (T-01)\n"
        "AllowedIPs = %s/32\n"
        "PersistentKeepalive = 25\n",
        client_priv ? client_priv : "<게임 PC 개인키>",
        p->wg_ip, c->mtu,
        srvpub ? srvpub : "<서버 공개키>",
        c->public_ip[0] ? c->public_ip : "<VPS 공인 IP>", c->wg_port,
        c->server_ip);
    free(srvpub);
    return buf;
}
