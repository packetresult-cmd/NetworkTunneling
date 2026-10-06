/* nft.c — nftables 규칙을 config 로부터 "통째로" 렌더링/적용한다.
 *
 * 부분 터널 중계의 핵심:
 *   - prerouting(DNAT): WAN 으로 들어온 게임 포트를 피어(게임 PC) 터널 주소로 전달.
 *   - postrouting(SNAT/masq): 터널로 나가는 패킷을 서버 터널 주소로 바꿔, 게임 PC의
 *     응답이 자연히 터널을 통해 VPS 로 돌아오게 한다(게임 PC는 기본 경로를
 *     바꾸지 않으므로 웹 등은 집 회선으로 나간다 → T-01/T-02).
 *   - 우리 전용 테이블 `ip ark_relay` 하나만 쓴다. 적용은 "빈 테이블 추가 → 삭제 →
 *     재생성"이라 항상 멱등하고(S-04), 제거도 이 테이블만 지운다(X-03).
 *   - 포트별 named counter 로 status 에서 패킷 수를 읽는다.
 */
#include "relay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 포트 p 를 담당할 피어를 고른다.
 *  1) 명시 포트를 가진 피어가 그 포트를 소유.
 *  2) 남은 기본 포트는 "명시 포트가 없는 첫 피어"(주 게임 PC)가 소유. */
static const peer_t *owner_of_port(const config_t *c, int port, bool tcp) {
    for (int i = 0; i < c->n_peers; i++) {
        const peer_t *p = &c->peers[i];
        if (!p->pubkey[0]) continue;
        const int *arr = tcp ? p->ports.tcp : p->ports.udp;
        int n = tcp ? p->ports.n_tcp : p->ports.n_udp;
        for (int k = 0; k < n; k++) if (arr[k] == port) return p;
    }
    /* 명시 포트 없는 첫 피어 */
    for (int i = 0; i < c->n_peers; i++) {
        const peer_t *p = &c->peers[i];
        if (!p->pubkey[0]) continue;
        if (p->ports.n_udp == 0 && p->ports.n_tcp == 0) return p;
    }
    return NULL;
}

char *nft_render(const config_t *c) {
    char wan[32];
    snprintf(wan, sizeof wan, "%s", c->wan_iface[0] ? c->wan_iface : "");
    if (!wan[0]) detect_wan_iface(wan, sizeof wan);
    if (!wan[0]) snprintf(wan, sizeof wan, "eth0");

    size_t cap = 8192, len = 0; char *b = malloc(cap); b[0] = '\0';
    #define P(...) do{ \
        int need = snprintf(NULL,0,__VA_ARGS__); \
        if(len+(size_t)need+1>cap){ while(len+(size_t)need+1>cap) cap*=2; b=realloc(b,cap);} \
        len += (size_t)snprintf(b+len, cap-len, __VA_ARGS__); }while(0)

    P("#!/usr/sbin/nft -f\n");
    P("# ark-relay 자동 생성 — 손으로 고치지 마세요. `relay setup` 이 다시 씁니다.\n");
    P("table ip %s {}\n", NFT_TABLE);          /* 멱등 재적용 트릭 */
    P("delete table ip %s\n", NFT_TABLE);
    P("table ip %s {\n", NFT_TABLE);

    /* named counters */
    for (int i = 0; i < c->ports.n_udp; i++) P("  counter c_udp_%d {}\n", c->ports.udp[i]);
    for (int i = 0; i < c->ports.n_tcp; i++) P("  counter c_tcp_%d {}\n", c->ports.tcp[i]);

    /* prerouting: DNAT */
    P("  chain prerouting {\n");
    P("    type nat hook prerouting priority dstnat; policy accept;\n");
    for (int i = 0; i < c->ports.n_udp; i++) {
        int p = c->ports.udp[i];
        const peer_t *ow = owner_of_port(c, p, false);
        if (!ow) continue;
        P("    iifname \"%s\" udp dport %d counter name c_udp_%d dnat to %s:%d comment \"udp-%d-%s\"\n",
          wan, p, p, ow->wg_ip, p, p, ow->name);
    }
    for (int i = 0; i < c->ports.n_tcp; i++) {
        int p = c->ports.tcp[i];
        const peer_t *ow = owner_of_port(c, p, true);
        if (!ow) continue;
        P("    iifname \"%s\" tcp dport %d counter name c_tcp_%d dnat to %s:%d comment \"tcp-%d-%s\"\n",
          wan, p, p, ow->wg_ip, p, p, ow->name);
    }
    P("  }\n");

    /* postrouting: 터널로 나가는 전달 트래픽을 masquerade */
    P("  chain postrouting {\n");
    P("    type nat hook postrouting priority srcnat; policy accept;\n");
    P("    oifname \"%s\" masquerade\n", c->wg_iface);
    P("  }\n");

    /* forward: 전달 허용(drop 정책을 쓰지 않아 다른 트래픽에 영향 없음) */
    P("  chain forward {\n");
    P("    type filter hook forward priority filter; policy accept;\n");
    P("    ct state established,related accept\n");
    P("    iifname \"%s\" accept\n", c->wg_iface);
    P("    oifname \"%s\" accept\n", c->wg_iface);
    P("  }\n");

    P("}\n");
    #undef P
    return b;
}

int nft_apply(const config_t *c) {
    if (!have_cmd("nft")) { log_err("nft 명령이 없습니다. nftables 를 설치하세요."); return -1; }
    char *doc = nft_render(c);
    if (G.dry_run) { printf("%s", doc); free(doc); return 0; }
    const char *argv[] = { "nft", "-f", "-", NULL };
    char *err = NULL;
    int rc = run_in(argv, doc, &err);
    free(doc); free(err);
    if (rc != 0) { log_err("nft 적용 실패 (코드 %d)", rc); return -1; }
    return 0;
}

int nft_clear(void) {
    if (!have_cmd("nft")) return 0;
    /* 테이블이 없을 수도 있으니 존재 확인 후 삭제 */
    char *list = NULL;
    const char *chk[] = { "nft", "list", "table", "ip", NFT_TABLE, NULL };
    bool save = G.dry_run; G.dry_run = false;
    int exists = run(chk, &list); G.dry_run = save;
    free(list);
    if (exists != 0) return 0;  /* 없음 */
    const char *argv[] = { "nft", "delete", "table", "ip", NFT_TABLE, NULL };
    return run(argv, NULL) == 0 ? 0 : -1;
}

/* `nft -j list table` 출력에서 named counter 들을 꺼내 포트별 패킷/바이트 JSON 생성.
 * counter 객체는 평평하게 {"counter":{"name":"c_udp_7777","packets":N,"bytes":M}} 로 나온다. */
char *nft_counters_json(const config_t *c) {
    (void)c;
    char *out = NULL;
    const char *argv[] = { "nft", "-j", "list", "table", "ip", NFT_TABLE, NULL };
    bool save = G.dry_run; G.dry_run = false;
    int rc = run(argv, &out); G.dry_run = save;
    if (rc != 0 || !out) { free(out); return strdup("[]"); }

    size_t cap = 1024, len = 0; char *j = malloc(cap); j[0] = '\0';
    #define J(...) do{ int need=snprintf(NULL,0,__VA_ARGS__); if(len+(size_t)need+1>cap){while(len+(size_t)need+1>cap)cap*=2;j=realloc(j,cap);} len+=(size_t)snprintf(j+len,cap-len,__VA_ARGS__);}while(0)
    J("[");
    bool first = true;
    /* 아주 단순한 스캔: "name":"c_..." 뒤의 packets/bytes 를 찾는다. */
    char *p = out;
    while ((p = strstr(p, "\"name\":\"c_")) != NULL) {
        char name[64] = {0};
        sscanf(p, "\"name\":\"%63[^\"]", name);
        char *pk = strstr(p, "\"packets\":");
        char *by = strstr(p, "\"bytes\":");
        long packets = pk ? atol(pk + 10) : 0;
        long bytes   = by ? atol(by + 8)  : 0;
        /* name = c_udp_7777 → proto/port 분해 */
        char proto[8] = {0}; int port = 0;
        sscanf(name, "c_%7[^_]_%d", proto, &port);
        if (!first) J(",");
        first = false;
        J("{\"port\":%d,\"proto\":\"%s\",\"packets\":%ld,\"bytes\":%ld}", port, proto, packets, bytes);
        p += 8;
    }
    J("]");
    #undef J
    free(out);
    return j;
}
