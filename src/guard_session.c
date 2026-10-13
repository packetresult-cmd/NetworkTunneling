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

/* 슬롯 제거(+백엔드 소켓 닫기) 후, 뒤따르는 클러스터를 재삽입해 탐색 체인 보존.
 * 소켓을 반드시 닫아 핸들 누수를 막는다. */
static void remove_and_heal(sess_table *t, size_t i)
{
    if (!t->slots[i].used) return;
    if (t->slots[i].bsock) closesocket(t->slots[i].bsock);   /* 누수 방지 */
    t->slots[i].used = 0; t->used--;
    size_t j = (i + 1) % GW_MAX_SESS;
    while (t->slots[j].used) {
        session tmp = t->slots[j];
        t->slots[j].used = 0; t->used--;
        session *ns = st_insert(t, tmp.ip, tmp.port, tmp.pub_port, tmp.proto, tmp.rt, tmp.last_seen_ms);
        if (ns) *ns = tmp;   /* 소켓·주소 포함 전 필드 보존(이들은 닫지 않음) */
        j = (j + 1) % GW_MAX_SESS;
    }
}

void st_sweep(sess_table *t, ULONGLONG now, int timeout_ms)
{
    for (size_t i = 0; i < GW_MAX_SESS; i++)
        if (t->slots[i].used && (now - t->slots[i].last_seen_ms) > (ULONGLONG)timeout_ms)
            remove_and_heal(t, i);
}

/* 테이블 포화 시 가장 오래된 UNVERIFIED 세션을 축출해 자리 확보(VERIFIED=검증된
 * 플레이어는 보호). 위조 플러드가 테이블을 채워 정상 신규 접속을 막는 것을 방지.
 * 반환 1=축출함, 0=미검증 세션 없음(전부 VERIFIED → 정상 포화). */
int st_evict_unverified(sess_table *t, ULONGLONG now)
{
    size_t best = 0; ULONGLONG oldest = 0; int found = 0;
    (void)now;
    for (size_t i = 0; i < GW_MAX_SESS; i++) {
        session *s = &t->slots[i];
        if (s->used && s->state == ST_UNVERIFIED && (!found || s->last_seen_ms < oldest)) {
            oldest = s->last_seen_ms; best = i; found = 1;
        }
    }
    if (!found) return 0;
    remove_and_heal(t, best);
    return 1;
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
