/* guard_rl.c - 신규 소스 레이트리밋 (/24 단위)
 * generic UDP 의 "첫 1~2패킷 누수"를 서브넷당 레이트로 묶는 핵심(SECURITY §3.2).
 */
#include "assm.h"

void rl_init(rl_table *r)
{
    memset(r, 0, sizeof *r);
}

int rl_allow_new_source(rl_table *r, unsigned ip, int per_sec, ULONGLONG now)
{
    unsigned net24 = ip & htonl(0xFFFFFF00u);
    size_t i = ((size_t)net24 * 2654435761u) % GW_MAX_RL;
    for (size_t n = 0; n < GW_MAX_RL; n++) {
        rl_entry *e = &r->e[i];
        if (e->used && e->net24 == net24)
            return bucket_take(&e->tb, 1.0, now);
        if (!e->used) {
            e->used = 1; e->net24 = net24;
            bucket_init(&e->tb, (double)per_sec, (double)(per_sec > 0 ? per_sec : 1));
            return bucket_take(&e->tb, 1.0, now);
        }
        i = (i + 1) % GW_MAX_RL;
    }
    return 0;   /* 테이블 포화 → 보수적으로 거부 */
}
