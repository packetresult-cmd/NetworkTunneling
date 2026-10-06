/* config.c — /etc/ark-relay/relay.conf 읽기/쓰기 (key=value), 피어 관리.
 * nftables 규칙은 이 config 의 순수 함수이므로 config 가 유일한 진실의 원천이다. */
#include "relay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void config_defaults(config_t *c) {
    memset(c, 0, sizeof *c);
    c->wg_port = DEF_WG_PORT;
    snprintf(c->wg_iface, sizeof c->wg_iface, "%s", DEF_WG_IFACE);
    snprintf(c->subnet, sizeof c->subnet, "%s", DEF_SUBNET);
    snprintf(c->server_ip, sizeof c->server_ip, "%s", DEF_SERVER_IP);
    c->mtu = DEF_MTU;
    snprintf(c->dns, sizeof c->dns, "%s", DEF_DNS);
    c->ports.n_udp = split_ports(DEF_UDP_PORTS, c->ports.udp, MAX_PORTS);
    c->ports.n_tcp = split_ports(DEF_TCP_PORTS, c->ports.tcp, MAX_PORTS);
    c->next_host = DEF_FIRST_PEER;
}

/* 아주 단순한 line 기반 파서. peer 는 peer.<idx>.<field> 로 저장한다. */
int config_load(config_t *c) {
    config_defaults(c);
    char *data = read_file(CONF_PATH);
    if (!data) return -1;
    char *save = NULL;
    for (char *line = strtok_r(data, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char *l = trim(line);
        if (!*l || *l == '#') continue;
        char *eq = strchr(l, '=');
        if (!eq) continue;
        *eq = '\0';
        char *k = trim(l), *v = trim(eq + 1);
        if      (!strcmp(k, "wan_iface"))  snprintf(c->wan_iface, sizeof c->wan_iface, "%s", v);
        else if (!strcmp(k, "public_ip"))  snprintf(c->public_ip, sizeof c->public_ip, "%s", v);
        else if (!strcmp(k, "wg_port"))    c->wg_port = atoi(v);
        else if (!strcmp(k, "wg_iface"))   snprintf(c->wg_iface, sizeof c->wg_iface, "%s", v);
        else if (!strcmp(k, "subnet"))     snprintf(c->subnet, sizeof c->subnet, "%s", v);
        else if (!strcmp(k, "server_ip"))  snprintf(c->server_ip, sizeof c->server_ip, "%s", v);
        else if (!strcmp(k, "mtu"))        c->mtu = atoi(v);
        else if (!strcmp(k, "dns"))        snprintf(c->dns, sizeof c->dns, "%s", v);
        else if (!strcmp(k, "udp_ports"))  c->ports.n_udp = split_ports(v, c->ports.udp, MAX_PORTS);
        else if (!strcmp(k, "tcp_ports"))  c->ports.n_tcp = split_ports(v, c->ports.tcp, MAX_PORTS);
        else if (!strcmp(k, "next_host"))  c->next_host = atoi(v);
        else if (!strcmp(k, "has_server_keys")) c->has_server_keys = atoi(v) != 0;
        else if (!strncmp(k, "peer.", 5)) {
            int idx = atoi(k + 5);
            if (idx < 0 || idx >= MAX_PEERS) continue;
            if (idx + 1 > c->n_peers) c->n_peers = idx + 1;
            char *field = strchr(k + 5, '.');
            if (!field) continue;
            field++;
            peer_t *p = &c->peers[idx];
            if      (!strcmp(field, "name"))   snprintf(p->name, sizeof p->name, "%s", v);
            else if (!strcmp(field, "pubkey")) snprintf(p->pubkey, sizeof p->pubkey, "%s", v);
            else if (!strcmp(field, "wg_ip"))  snprintf(p->wg_ip, sizeof p->wg_ip, "%s", v);
            else if (!strcmp(field, "udp"))    p->ports.n_udp = split_ports(v, p->ports.udp, MAX_PORTS);
            else if (!strcmp(field, "tcp"))    p->ports.n_tcp = split_ports(v, p->ports.tcp, MAX_PORTS);
        }
    }
    free(data);
    return 0;
}

int config_save(const config_t *c) {
    if (G.dry_run) { printf("+ write %s (config)\n", CONF_PATH); return 0; }
    if (mkdir_p(ETC_DIR, 0700) != 0) { log_err("상태 디렉터리 생성 실패: %s", ETC_DIR); return -1; }
    char *buf = malloc(8192); if (!buf) return -1;
    int o = 0;
    o += sprintf(buf + o, "# ark-relay config — 자동 생성, 손으로 고쳐도 되지만 relay 명령을 권장\n");
    o += sprintf(buf + o, "wan_iface=%s\n", c->wan_iface);
    o += sprintf(buf + o, "public_ip=%s\n", c->public_ip);
    o += sprintf(buf + o, "wg_port=%d\n", c->wg_port);
    o += sprintf(buf + o, "wg_iface=%s\n", c->wg_iface);
    o += sprintf(buf + o, "subnet=%s\n", c->subnet);
    o += sprintf(buf + o, "server_ip=%s\n", c->server_ip);
    o += sprintf(buf + o, "mtu=%d\n", c->mtu);
    o += sprintf(buf + o, "dns=%s\n", c->dns);
    char *u = ports_join(c->ports.udp, c->ports.n_udp);
    char *t = ports_join(c->ports.tcp, c->ports.n_tcp);
    o += sprintf(buf + o, "udp_ports=%s\n", u ? u : "");
    o += sprintf(buf + o, "tcp_ports=%s\n", t ? t : "");
    free(u); free(t);
    o += sprintf(buf + o, "next_host=%d\n", c->next_host);
    o += sprintf(buf + o, "has_server_keys=%d\n", c->has_server_keys ? 1 : 0);
    for (int i = 0; i < c->n_peers; i++) {
        const peer_t *p = &c->peers[i];
        if (!p->pubkey[0]) continue;
        o += sprintf(buf + o, "peer.%d.name=%s\n", i, p->name);
        o += sprintf(buf + o, "peer.%d.pubkey=%s\n", i, p->pubkey);
        o += sprintf(buf + o, "peer.%d.wg_ip=%s\n", i, p->wg_ip);
        char *pu = ports_join(p->ports.udp, p->ports.n_udp);
        char *pt = ports_join(p->ports.tcp, p->ports.n_tcp);
        o += sprintf(buf + o, "peer.%d.udp=%s\n", i, pu ? pu : "");
        o += sprintf(buf + o, "peer.%d.tcp=%s\n", i, pt ? pt : "");
        free(pu); free(pt);
    }
    int rc = write_file(CONF_PATH, buf, 0600);
    free(buf);
    if (rc != 0) log_err("config 저장 실패: %s", CONF_PATH);
    return rc;
}

peer_t *config_find_peer(config_t *c, const char *name) {
    for (int i = 0; i < c->n_peers; i++)
        if (c->peers[i].pubkey[0] && !strcmp(c->peers[i].name, name)) return &c->peers[i];
    return NULL;
}

/* subnet 의 prefix(10.8.0)를 뽑아 10.8.0.<host> 를 만든다 */
static void wg_host_ip(const config_t *c, int host, char *out, size_t n) {
    char base[48]; snprintf(base, sizeof base, "%s", c->server_ip);
    char *dot = strrchr(base, '.');
    if (dot) { *dot = '\0'; snprintf(out, n, "%.40s.%d", base, host); }
    else snprintf(out, n, "10.8.0.%d", host);
}

peer_t *config_add_peer(config_t *c, const char *name) {
    peer_t *p = config_find_peer(c, name);
    if (p) return p;                 /* 멱등: 같은 이름이면 기존 것 */
    if (c->n_peers >= MAX_PEERS) return NULL;
    p = &c->peers[c->n_peers++];
    memset(p, 0, sizeof *p);
    snprintf(p->name, sizeof p->name, "%s", name);
    wg_host_ip(c, c->next_host++, p->wg_ip, sizeof p->wg_ip);
    return p;
}
