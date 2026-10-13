/* guard_rl.c - 신규 소스 레이트리밋 (/24 단위)
 * generic UDP 의 "첫 1~2패킷 누수"를 서브넷당 레이트로 묶는 핵심(SECURITY §3.2).
 */
#include "assm.h"

void rl_init(rl_table *r)
{
    memset(r, 0, sizeof *r);
}

/* 바운드 프로브(16) + 유휴 슬롯 재활용 + 초기 슬롯 evict.
 * 테이블이 꽉 차도 신규 /24 를 영구 거부하지 않는다(에이징). */
int rl_allow_new_source(rl_table *r, unsigned ip, int per_sec, ULONGLONG now)
{
    unsigned net24 = ip & htonl(0xFFFFFF00u);
    size_t h = ((size_t)net24 * 2654435761u) % GW_MAX_RL;
    size_t i = h, pick = h;
    int picked = 0, rate = (per_sec > 0 ? per_sec : 1);
    rl_entry *e;
    for (int n = 0; n < 16; n++) {
        e = &r->e[i];
        if (e->used && e->net24 == net24) return bucket_take(&e->tb, 1.0, now);  /* 기존 /24 */
        if (!picked && !e->used) { pick = i; picked = 1; }                       /* 빈 슬롯 우선 */
        else if (!picked && (now - e->tb.last_ms) > 60000ULL && e->tb.tokens >= e->tb.burst) {
            pick = i; picked = 1;                                                /* 유휴·회복된 슬롯 재활용 */
        }
        i = (i + 1) % GW_MAX_RL;
    }
    /* 매치 없음 → pick 슬롯 사용(없으면 초기 슬롯 evict: 영구 거부 방지) */
    e = &r->e[pick];
    e->used = 1; e->net24 = net24;
    bucket_init(&e->tb, (double)rate, (double)rate);
    return bucket_take(&e->tb, 1.0, now);
}
