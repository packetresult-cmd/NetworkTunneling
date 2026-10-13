/* guard_session.c - 세션 테이블(오픈 어드레싱) + 토큰버킷 */
#include "assm.h"

static size_t sess_hash(unsigned ip, unsigned short port, unsigned short pub, int proto)
{
    unsigned h = ip * 2654435761u;
    h ^= (unsigned)port * 40503u;
    h ^= (unsigned)pub * 2246822519u;
    h ^= (unsigned)proto * 668265263u;
    return (size_t)h % GW_MAX_SESS;
}

void st_init(sess_table *t)
{
    memset(t, 0, sizeof *t);
}

session *st_find(sess_table *t, unsigned ip, unsigned short port, unsigned short pub, int proto)
{
    size_t i = sess_hash(ip, port, pub, proto);
    for (size_t n = 0; n < GW_MAX_SESS; n++) {
        session *s = &t->slots[i];
        if (!s->used) return NULL;
        if (s->ip == ip && s->port == port && s->pub_port == pub && s->proto == proto) return s;
        i = (i + 1) % GW_MAX_SESS;
    }
    return NULL;
}

session *st_insert(sess_table *t, unsigned ip, unsigned short port, unsigned short pub, int proto, gw_route *rt, ULONGLONG now)
{
    if (t->used >= GW_MAX_SESS) return NULL;       /* 상한: 플러드 폭주 방지 */
    size_t i = sess_hash(ip, port, pub, proto);
    for (size_t n = 0; n < GW_MAX_SESS; n++) {
        session *s = &t->slots[i];
        if (!s->used) {
            memset(s, 0, sizeof *s);
            s->used = 1; s->ip = ip; s->port = port; s->pub_port = pub; s->proto = proto;
            s->state = ST_UNVERIFIED; s->last_seen_ms = now; s->rt = rt;
            t->used++;
            return s;
        }
        i = (i + 1) % GW_MAX_SESS;
    }
    return NULL;
}

/* 오픈 어드레싱 삭제: 타임아웃 축출 후 뒤따르는 클러스터를 재삽입해 탐색 보존 */
void st_sweep(sess_table *t, ULONGLONG now, int timeout_ms)
{
    for (size_t i = 0; i < GW_MAX_SESS; i++) {
        session *s = &t->slots[i];
        if (s->used && (now - s->last_seen_ms) > (ULONGLONG)timeout_ms) {
            s->used = 0;
            t->used--;
            /* 다음 클러스터 재배치 */
            size_t j = (i + 1) % GW_MAX_SESS;
            while (t->slots[j].used) {
                session tmp = t->slots[j];
                t->slots[j].used = 0; t->used--;
                session *ns = st_insert(t, tmp.ip, tmp.port, tmp.pub_port, tmp.proto, tmp.rt, tmp.last_seen_ms);
                if (ns) { ns->state = tmp.state; ns->saw_backend_reply = tmp.saw_backend_reply; ns->tb = tmp.tb;
                          ns->in_bytes = tmp.in_bytes; ns->out_bytes = tmp.out_bytes;
                          ns->in_pkts = tmp.in_pkts; ns->out_pkts = tmp.out_pkts; }
                j = (j + 1) % GW_MAX_SESS;
            }
        }
    }
}

/* ---- 토큰버킷 ---- */
void bucket_init(bucket *b, double rate, double burst)
{
    b->rate = rate; b->burst = burst; b->tokens = burst; b->last_ms = GetTickCount64();
}

int bucket_take(bucket *b, double n, ULONGLONG now)
{
    double dt = (double)(now - b->last_ms) / 1000.0;
    b->last_ms = now;
    b->tokens += dt * b->rate;
    if (b->tokens > b->burst) b->tokens = b->burst;
    if (b->tokens >= n) { b->tokens -= n; return 1; }
    return 0;
}
