/* cmd_gateway.c - 명령: gateway (주소 검증 게이트웨이 실행)
 * MVP 는 BYO-VPS 경로(단일 테넌트: 모든 공개 포트 → 자기 게임 PC 터널 IP)를 구성한다.
 * 관리형 멀티테넌트(라우트 N개)는 설정 파일 로딩으로 확장 예정(CODE-DESIGN §3).
 */
#include "assm.h"

static void add_route(gw_cfg *c, unsigned short port, int proto, const char *bip, unsigned long long cap, const char *game)
{
    if (c->n_routes >= GW_MAX_ROUTES) { warn("라우트 상한(%d) 초과 — 포트 %u 무시", GW_MAX_ROUTES, (unsigned)port); return; }
    gw_route *r = &c->routes[c->n_routes++];
    memset(r, 0, sizeof *r);
    r->pub_lo = r->pub_hi = port;
    r->proto = proto;
    snprintf(r->backend_ip, sizeof r->backend_ip, "%s", bip);
    r->backend_port = 0;                 /* 공개 포트 그대로 */
    r->cap_bytes = cap;
    r->tenant_id = 1;                    /* BYO = 단일 테넌트 */
    snprintf(r->game_sel, sizeof r->game_sel, "%s", (game && *game) ? game : "generic");
}

int cmd_gateway(void)
{
    gw_cfg cfg;
    const char *bip = *O.backendip ? O.backendip : "10.8.0.2";
    unsigned long long cap = (unsigned long long)(O.gw_cap_mb > 0 ? O.gw_cap_mb : 0) * 1024ull * 1024ull;

    if (!valid_ip(bip)) { say(C_RED, "-backend-ip 형식이 올바르지 않습니다: %s\n", bip); return 1; }

    memset(&cfg, 0, sizeof cfg);
    for (int i = 0; i < O.nudp; i++) add_route(&cfg, (unsigned short)O.udp[i], IPPROTO_UDP, bip, cap, O.game);
    for (int i = 0; i < O.ntcp; i++) add_route(&cfg, (unsigned short)O.tcp[i], IPPROTO_TCP, bip, cap, O.game);
    if (cfg.n_routes == 0) { say(C_RED, "리슨할 포트가 없습니다. -udp/-tcp 로 지정하세요.\n"); return 1; }

    cfg.newsrc_per_sec  = 20;            /* /24 당 신규 소스/초 */
    cfg.sess_timeout_ms = 30000;         /* 공격적 타임아웃 */
    cfg.src_pps         = 200.0;         /* VERIFIED 소스당 pps */
    snprintf(cfg.meter_dir, sizeof cfg.meter_dir, "%s", g_workdir);

    step("게이트웨이 구성: 백엔드 %s, 라우트 %d개 (UDP %d/TCP %d), cap %dMB, game=%s",
         bip, cfg.n_routes, O.nudp, O.ntcp, O.gw_cap_mb, *O.game ? O.game : "generic");
    pf("  · 플레이어 → 게이트웨이(공개 포트) → 검증 → 백엔드. 위조 소스는 드롭됩니다.\n");

    return guard_run(&cfg);
}
