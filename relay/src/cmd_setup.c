/* cmd_setup.c — relay setup: 중계 VPS를 처음부터 구성(멱등).
 * WireGuard 키/인터페이스, nft DNAT/SNAT, IP 포워딩, systemd 등록까지. */
#include "relay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int need_root(void) {
    if (!is_root() && !G.dry_run) { log_err("root 권한이 필요합니다 (sudo)."); return -1; }
    return 0;
}

int cmd_setup(int argc, char **argv) {
    if (need_root() != 0) return EX_FAIL;

    config_t c;
    config_load(&c);  /* 있으면 기존 값 유지, 없으면 기본값 */

    /* 옵션 반영(주면 덮어씀) — 기존 assm-tunnel 과 이름 일치 */
    const char *pub   = arg_str(argc, argv, "public-ip", NULL);
    const char *wan   = arg_str(argc, argv, "wan", NULL);
    const char *udp   = arg_str(argc, argv, "udp", NULL);
    const char *tcp   = arg_str(argc, argv, "tcp", NULL);
    const char *sub   = arg_str(argc, argv, "subnet", NULL);
    const char *sip   = arg_str(argc, argv, "server-ip", NULL);
    const char *dns   = arg_str(argc, argv, "dns", NULL);
    int wgport        = arg_int(argc, argv, "wg-port", c.wg_port);
    int mtu           = arg_int(argc, argv, "mtu", c.mtu);
    bool regen        = arg_flag(argc, argv, "regenerate");

    if (pub) snprintf(c.public_ip, sizeof c.public_ip, "%s", pub);
    if (wan) snprintf(c.wan_iface, sizeof c.wan_iface, "%s", wan);
    if (sub) snprintf(c.subnet, sizeof c.subnet, "%s", sub);
    if (sip) snprintf(c.server_ip, sizeof c.server_ip, "%s", sip);
    if (dns) snprintf(c.dns, sizeof c.dns, "%s", dns);
    c.wg_port = wgport; c.mtu = mtu;
    if (udp) c.ports.n_udp = split_ports(udp, c.ports.udp, MAX_PORTS);
    if (tcp) c.ports.n_tcp = split_ports(tcp, c.ports.tcp, MAX_PORTS);

    /* 자동 탐지 */
    if (!c.wan_iface[0]) detect_wan_iface(c.wan_iface, sizeof c.wan_iface);
    if (!c.public_ip[0]) detect_public_ip(c.public_ip, sizeof c.public_ip);

    /* 의존 명령 확인 */
    if (!G.dry_run) {
        if (!have_cmd("wg"))  { log_err("wireguard-tools(wg) 가 필요합니다. install.sh 가 설치합니다."); return EX_FAIL; }
        if (!have_cmd("nft")) { log_err("nftables(nft) 가 필요합니다. install.sh 가 설치합니다."); return EX_FAIL; }
    }

    if (wg_ensure_keys(&c, regen) != 0) return EX_FAIL;
    if (relay_apply(&c) != 0) return EX_FAIL;
    if (config_save(&c) != 0) return EX_FAIL;
    service_install();

    char *srvpub = wg_server_pubkey();
    if (G.json) {
        jout *j = jout_begin();
        jout_kv_bool(j, "ok", true);
        jout_kv_str(j, "action", "setup");
        jout_kv_str(j, "public_ip", c.public_ip);
        jout_kv_str(j, "wan_iface", c.wan_iface);
        jout_kv_int(j, "wg_port", c.wg_port);
        jout_kv_str(j, "server_ip", c.server_ip);
        jout_kv_str(j, "server_pubkey", srvpub ? srvpub : "");
        char *u = ports_join(c.ports.udp, c.ports.n_udp);
        char *t = ports_join(c.ports.tcp, c.ports.n_tcp);
        jout_kv_str(j, "udp_ports", u ? u : "");
        jout_kv_str(j, "tcp_ports", t ? t : "");
        jout_kv_int(j, "peers", c.n_peers);
        free(u); free(t);
        char *s = jout_finish(j); printf("%s\n", s); free(s);
    } else {
        log_info("중계 VPS 구성 완료.");
        printf("  공인 IP      : %s\n", c.public_ip[0] ? c.public_ip : "(미설정 — -public-ip 로 지정)");
        printf("  WAN 인터페이스: %s\n", c.wan_iface);
        printf("  WireGuard 포트: %d/udp (방화벽/보안그룹에서 열어야 함)\n", c.wg_port);
        char *u = ports_join(c.ports.udp, c.ports.n_udp);
        char *t = ports_join(c.ports.tcp, c.ports.n_tcp);
        printf("  게임 포트     : udp %s%s%s\n", u ? u : "", (t&&*t)?" / tcp ":"", (t&&*t)?t:"");
        printf("  서버 공개키   : %s\n", srvpub ? srvpub : "(없음)");
        free(u); free(t);
        if (c.n_peers == 0)
            printf("\n다음 단계: 게임 PC 공개키로 `relay add-peer --name gamepc --pubkey <KEY>` 를 실행하세요.\n");
    }
    free(srvpub);
    return EX_OK;
}
