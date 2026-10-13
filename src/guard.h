/* guard.h - 주소 검증 게이트웨이 (anti-spoofing gateway)
 * 설계: docs/CODE-DESIGN.md, docs/SECURITY-DESIGN.md
 * 공유 IP + 포트 멀티플렉싱(멀티테넌트)이 기본. BYO = 라우트 1개.
 */
#ifndef ASSM_GUARD_H
#define ASSM_GUARD_H
#include "common.h"

#define GW_MAX_ROUTES   MAX_PORTS
#define GW_MAX_SESS     4096        /* 세션 테이블 용량(고정 상한: 플러드 폭주 방지) */
#define GW_MAX_RL       1024        /* /24 레이트리밋 테이블 용량 */

/* 멀티테넌트 라우트: 공개 포트범위 → 테넌트 백엔드(터널 IP) */
typedef struct {
    unsigned short pub_lo, pub_hi;     /* 배정된 공개 포트 범위(단일 포트면 lo==hi) */
    int            proto;              /* IPPROTO_UDP / IPPROTO_TCP */
    char           backend_ip[48];     /* 테넌트 WireGuard 터널 IP */
    unsigned short backend_port;       /* 0 = 공개 포트 그대로 전달 */
    unsigned long long cap_bytes;      /* egress 상한(0 = 무제한) */
    unsigned       tenant_id;
    char           game_sel[16];       /* per-game 모듈 선택: generic|source */
    /* 계량(테넌트별 누적) */
    unsigned long long in_bytes, out_bytes, in_pkts, out_pkts;
} gw_route;

typedef struct {
    gw_route routes[GW_MAX_ROUTES];
    int      n_routes;
    int      newsrc_per_sec;           /* /24 당 신규 소스 허용/초 */
    int      sess_timeout_ms;          /* 공격적 타임아웃 */
    double   src_pps;                  /* VERIFIED 소스당 pps 상한 */
    char     meter_dir[MAX_PATH];      /* 계량 로그 적재 위치 */
} gw_cfg;

/* ---- 세션 ---- */
typedef enum { ST_UNVERIFIED = 0, ST_VERIFIED } sess_state;

typedef struct {                       /* 소스별 토큰버킷 */
    double tokens, rate, burst;
    ULONGLONG last_ms;
} bucket;

typedef struct session_s {
    int           used;                /* 슬롯 사용 여부 */
    unsigned      ip;                  /* src IPv4 (network order) */
    unsigned short port;               /* src port (network order) */
    unsigned short pub_port;           /* 들어온 공개 포트(host order) → 테넌트 식별 */
    int           proto;
    sess_state    state;
    int           saw_backend_reply;   /* 양방향 관찰: 백엔드 응답을 봤나 */
    ULONGLONG     last_seen_ms;
    bucket        tb;
    gw_route     *rt;                  /* 소속 라우트(테넌트) */
    SOCKET        psock;               /* 패킷이 들어온 공개 소켓(응답 반송용) */
    SOCKET        bsock;               /* 백엔드 전용 소켓(connect됨) */
    struct sockaddr_in cli;            /* 클라이언트 주소 */
    unsigned long long in_bytes, out_bytes, in_pkts, out_pkts;
} session;

typedef struct { session slots[GW_MAX_SESS]; size_t used; } sess_table;

/* ---- guard_session.c ---- */
void     st_init(sess_table *t);
session *st_find(sess_table *t, unsigned ip, unsigned short port, unsigned short pub, int proto);
session *st_insert(sess_table *t, unsigned ip, unsigned short port, unsigned short pub, int proto, gw_route *rt, ULONGLONG now);
void     st_sweep(sess_table *t, ULONGLONG now, int timeout_ms);
int      st_evict_unverified(sess_table *t, ULONGLONG now);  /* 포화 시 오래된 미검증 축출(1=성공) */
void     bucket_init(bucket *b, double rate, double burst);
int      bucket_take(bucket *b, double n, ULONGLONG now);   /* 1=허용, 0=제한 */

/* ---- guard_rl.c : 신규 소스 레이트리밋(/24) ---- */
typedef struct { int used; unsigned net24; bucket tb; } rl_entry;
typedef struct { rl_entry e[GW_MAX_RL]; } rl_table;
void rl_init(rl_table *r);
int  rl_allow_new_source(rl_table *r, unsigned ip, int per_sec, ULONGLONG now);  /* 1=허용 */

/* ---- guard_meter.c ---- */
void meter_in(session *s, gw_route *rt, size_t len);
void meter_out(session *s, gw_route *rt, size_t len);
int  meter_over_cap(const gw_route *rt);                     /* 1=상한 초과 */
void meter_flush(const gw_cfg *cfg, ULONGLONG now);          /* 주기 집계 기록 + 롤링 */

/* ---- guard.c ---- */
int  guard_run(gw_cfg *cfg);                                 /* 메인 루프(Ctrl-C까지) */
unsigned short rt_match(gw_cfg *cfg, unsigned short pub_port, int proto, gw_route **out);

#endif
