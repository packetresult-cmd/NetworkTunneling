/* guard.c - 주소 검증 게이트웨이 메인 루프 (WSAPoll 다중화)
 * UDP: 세션별 백엔드 소켓으로 왕복 중계 + generic 양방향 관찰 + 레이트리밋 + 계량.
 * TCP: 리슨→accept→연결별 스레드 relay(핸드셰이크 완료분만 통과 = generic 강함).
 * 설계: docs/CODE-DESIGN.md §3·§4, docs/SECURITY-DESIGN.md §3.
 */
#include "assm.h"

#define GW_MAX_LISTEN 256

static volatile LONG g_stop = 0;
static BOOL WINAPI on_ctrl(DWORD t) { (void)t; InterlockedExchange(&g_stop, 1); return TRUE; }

unsigned short rt_match(gw_cfg *cfg, unsigned short pub_port, int proto, gw_route **out)
{
    for (int i = 0; i < cfg->n_routes; i++) {
        gw_route *r = &cfg->routes[i];
        if (r->proto == proto && pub_port >= r->pub_lo && pub_port <= r->pub_hi) { *out = r; return 1; }
    }
    *out = NULL;
    return 0;
}

static SOCKET udp_listener(unsigned short port)
{
    struct sockaddr_in a;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return INVALID_SOCKET;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_addr.s_addr = INADDR_ANY; a.sin_port = htons(port);
    if (bind(s, (struct sockaddr *)&a, sizeof a) != 0) { closesocket(s); return INVALID_SOCKET; }
    { u_long nb = 1; ioctlsocket(s, FIONBIO, &nb); }   /* 넌블록: 드레인 루프가 빈 큐에서 멈추지 않도록 */
    return s;
}

static SOCKET tcp_listener(unsigned short port)
{
    struct sockaddr_in a;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return INVALID_SOCKET;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_addr.s_addr = INADDR_ANY; a.sin_port = htons(port);
    if (bind(s, (struct sockaddr *)&a, sizeof a) != 0 || listen(s, 64) != 0) { closesocket(s); return INVALID_SOCKET; }
    return s;
}

static SOCKET backend_socket(const char *ip, unsigned short port)
{
    struct sockaddr_in b;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return INVALID_SOCKET;
    memset(&b, 0, sizeof b);
    b.sin_family = AF_INET; b.sin_port = htons(port);
    b.sin_addr.s_addr = inet_addr(ip);
    if (connect(s, (struct sockaddr *)&b, sizeof b) != 0) { closesocket(s); return INVALID_SOCKET; }
    return s;
}

/* ---- TCP relay (연결별 스레드): 핸드셰이크 완료분만 받으므로 위조 차단은 OS가 담당 ---- */
typedef struct { SOCKET c; char ip[48]; unsigned short port; } tcp_arg;

static DWORD WINAPI tcp_relay(LPVOID p)
{
    tcp_arg *a = (tcp_arg *)p;
    struct sockaddr_in b;
    SOCKET up = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    char buf[8192];
    if (up != INVALID_SOCKET) {
        memset(&b, 0, sizeof b);
        b.sin_family = AF_INET; b.sin_port = htons(a->port); b.sin_addr.s_addr = inet_addr(a->ip);
        if (connect(up, (struct sockaddr *)&b, sizeof b) == 0) {
            for (;;) {
                fd_set r; struct timeval tv; int n;
                FD_ZERO(&r); FD_SET(a->c, &r); FD_SET(up, &r);
                tv.tv_sec = 1; tv.tv_usec = 0;
                n = select(0, &r, NULL, NULL, &tv);
                if (n <= 0) { if (InterlockedCompareExchange(&g_stop, 0, 0)) break; else continue; }
                if (FD_ISSET(a->c, &r)) {
                    int k = recv(a->c, buf, sizeof buf, 0);
                    if (k <= 0) break;
                    if (send(up, buf, k, 0) <= 0) break;
                }
                if (FD_ISSET(up, &r)) {
                    int k = recv(up, buf, sizeof buf, 0);
                    if (k <= 0) break;
                    if (send(a->c, buf, k, 0) <= 0) break;
                }
            }
        }
        closesocket(up);
    }
    closesocket(a->c);
    free(a);
    return 0;
}

int guard_run(gw_cfg *cfg)
{
    WSADATA wd;
    SOCKET  lu[GW_MAX_LISTEN], lt[GW_MAX_LISTEN];
    gw_route *lu_rt[GW_MAX_LISTEN], *lt_rt[GW_MAX_LISTEN];
    unsigned short lu_port[GW_MAX_LISTEN], lt_port[GW_MAX_LISTEN];
    int nlu = 0, nlt = 0;
    sess_table *T;
    rl_table   *RL;
    WSAPOLLFD  *pf;
    int rc = 0;

    if (WSAStartup(MAKEWORD(2, 2), &wd)) { say(C_RED, "Winsock 초기화 실패\n"); return 1; }
    InterlockedExchange(&g_stop, 0);   /* 재실행 대비(이전 Ctrl+C 상태 리셋) */
    SetConsoleCtrlHandler(on_ctrl, TRUE);

    T  = (sess_table *)malloc(sizeof *T);
    RL = (rl_table *)malloc(sizeof *RL);
    pf = (WSAPOLLFD *)malloc(sizeof(WSAPOLLFD) * (GW_MAX_LISTEN * 2 + GW_MAX_SESS));
    if (!T || !RL || !pf) { say(C_RED, "메모리 부족\n"); rc = 1; goto done; }
    st_init(T); rl_init(RL);

    /* 리스너 생성: 각 라우트의 포트 범위를 펼쳐 바인딩 */
    for (int i = 0; i < cfg->n_routes; i++) {
        gw_route *r = &cfg->routes[i];
        for (unsigned p = r->pub_lo; p <= r->pub_hi; p++) {
            if (r->proto == IPPROTO_UDP && nlu < GW_MAX_LISTEN) {
                SOCKET s = udp_listener((unsigned short)p);
                if (s == INVALID_SOCKET) { warn("UDP %u 바인드 실패", p); continue; }
                lu[nlu] = s; lu_port[nlu] = (unsigned short)p; lu_rt[nlu] = r; nlu++;
            } else if (r->proto == IPPROTO_TCP && nlt < GW_MAX_LISTEN) {
                SOCKET s = tcp_listener((unsigned short)p);
                if (s == INVALID_SOCKET) { warn("TCP %u 바인드 실패", p); continue; }
                lt[nlt] = s; lt_port[nlt] = (unsigned short)p; lt_rt[nlt] = r; nlt++;
            }
        }
    }
    if (!nlu && !nlt) { say(C_RED, "리슨할 포트가 없습니다.\n"); rc = 1; goto done; }
    say(C_GREEN, "게이트웨이 시작: UDP %d포트, TCP %d포트. (Ctrl+C 로 중지)\n", nlu, nlt);

    while (!InterlockedCompareExchange(&g_stop, 0, 0)) {
        ULONG nfd = 0;
        ULONGLONG now;
        int pr;
        /* 1) 공개 리스너 + 2) 세션 백엔드 소켓 폴 배열 구성 */
        for (int i = 0; i < nlu; i++) { pf[nfd].fd = lu[i]; pf[nfd].events = POLLRDNORM; pf[nfd].revents = 0; nfd++; }
        for (int i = 0; i < nlt; i++) { pf[nfd].fd = lt[i]; pf[nfd].events = POLLRDNORM; pf[nfd].revents = 0; nfd++; }
        for (size_t i = 0; i < GW_MAX_SESS; i++)
            if (T->slots[i].used && T->slots[i].proto == IPPROTO_UDP) {
                pf[nfd].fd = T->slots[i].bsock; pf[nfd].events = POLLRDNORM; pf[nfd].revents = 0; nfd++;
            }

        pr = WSAPoll(pf, nfd, 500);
        now = GetTickCount64();
        if (pr > 0) {
            /* 공개 UDP 리스너: 플레이어 → 게이트웨이 */
            for (int i = 0; i < nlu; i++) {
                if (!(pf[i].revents & (POLLRDNORM | POLLERR | POLLHUP))) continue;
                for (;;) {
                    char buf[2048];
                    struct sockaddr_in from; int fl = sizeof from;
                    int n = recvfrom(lu[i], buf, sizeof buf, 0, (struct sockaddr *)&from, &fl);
                    if (n <= 0) break;
                    gw_route *rt = lu_rt[i];
                    unsigned ip = from.sin_addr.s_addr; unsigned short pt = from.sin_port;
                    session *s = st_find(T, ip, pt, lu_port[i], IPPROTO_UDP);
                    if (!s) {
                        if (!rl_allow_new_source(RL, ip, cfg->newsrc_per_sec, now)) break;  /* 신규소스 RL */
                        /* 백엔드 소켓을 세션 삽입 전에 확보 → 실패해도 테이블(오픈 어드레싱) 훼손 없음 */
                        SOCKET b = backend_socket(rt->backend_ip, rt->backend_port ? rt->backend_port : lu_port[i]);
                        if (b == INVALID_SOCKET) break;
                        s = st_insert(T, ip, pt, lu_port[i], IPPROTO_UDP, rt, now);
                        if (!s) {                                        /* 테이블 포화 */
                            if (st_evict_unverified(T, now))             /* 오래된 미검증 축출(VERIFIED 보호) */
                                s = st_insert(T, ip, pt, lu_port[i], IPPROTO_UDP, rt, now);
                            if (!s) { closesocket(b); break; }           /* 전부 VERIFIED → 정상 포화, 드롭 */
                        }
                        s->psock = lu[i]; s->cli = from; s->bsock = b;
                        bucket_init(&s->tb, cfg->src_pps, cfg->src_pps * 2);
                        const GameProto *g = proto_for(rt->game_sel);
                        if (g && g->on_new_source && g->on_new_source(s) < 0) continue;  /* 패킷만 드롭, 세션은 타임아웃 축출 */
                    }
                    s->last_seen_ms = now;
                    meter_in(s, rt, (size_t)n);

                    /* per-game 판정(없으면 generic) */
                    const GameProto *g = proto_for(rt->game_sel);
                    gverdict v = g ? g->on_packet(s, (const unsigned char *)buf, n) : GV_OBSERVE;
                    if (v == GV_DROP) continue;
                    if (v == GV_VERIFY) s->state = ST_VERIFIED;

                    /* generic 양방향 관찰: 백엔드 응답을 본 뒤 후속 패킷 → 승격 */
                    if (s->state == ST_UNVERIFIED && s->saw_backend_reply) s->state = ST_VERIFIED;

                    if (meter_over_cap(rt)) continue;                    /* 테넌트 egress cap */
                    /* 소스별 pps 제한은 UNVERIFIED 에도 적용(설계의 forward_min):
                     * 위조 소스가 세션 하나로 무제한 플러드하는 것을 막는다. */
                    if (!bucket_take(&s->tb, 1.0, now)) continue;
                    send(s->bsock, buf, n, 0);                           /* 백엔드로(connect됨) */
                }
            }
            /* 세션 백엔드 소켓: 백엔드 → 플레이어 */
            for (ULONG k = (ULONG)(nlu + nlt); k < nfd; k++) {
                if (!(pf[k].revents & (POLLRDNORM | POLLERR | POLLHUP))) continue;
                /* 이 bsock 을 가진 세션 찾기 */
                for (size_t i = 0; i < GW_MAX_SESS; i++) {
                    session *s = &T->slots[i];
                    if (!s->used || s->bsock != pf[k].fd) continue;
                    char buf[2048];
                    int n = recv(s->bsock, buf, sizeof buf, 0);
                    if (n <= 0) break;
                    s->saw_backend_reply = 1;
                    s->last_seen_ms = now;
                    meter_out(s, s->rt, (size_t)n);
                    sendto(s->psock, buf, n, 0, (struct sockaddr *)&s->cli, sizeof s->cli);
                    break;
                }
            }
            /* TCP 리스너: accept → relay 스레드 */
            for (int i = 0; i < nlt; i++) {
                if (!(pf[nlu + i].revents & (POLLRDNORM | POLLERR | POLLHUP))) continue;
                struct sockaddr_in from; int fl = sizeof from;
                SOCKET c = accept(lt[i], (struct sockaddr *)&from, &fl);
                if (c == INVALID_SOCKET) continue;
                tcp_arg *a = (tcp_arg *)malloc(sizeof *a);
                if (!a) { closesocket(c); continue; }
                a->c = c; a->port = lt_rt[i]->backend_port ? lt_rt[i]->backend_port : lt_port[i];
                snprintf(a->ip, sizeof a->ip, "%s", lt_rt[i]->backend_ip);
                HANDLE th = CreateThread(NULL, 0, tcp_relay, a, 0, NULL);
                if (th) CloseHandle(th); else { closesocket(c); free(a); }
            }
        }
        st_sweep(T, now, cfg->sess_timeout_ms);
        meter_flush(cfg, now);
    }

    say(C_YELLOW, "게이트웨이 중지.\n");
    for (int i = 0; i < nlu; i++) closesocket(lu[i]);
    for (int i = 0; i < nlt; i++) closesocket(lt[i]);
    for (size_t i = 0; i < GW_MAX_SESS; i++) if (T->slots[i].used && T->slots[i].bsock) closesocket(T->slots[i].bsock);
done:
    free(T); free(RL); free(pf);
    WSACleanup();
    return rc;
}
