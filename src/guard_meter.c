/* guard_meter.c - 트래픽 계량 (SECURITY §6)
 * 패킷당 로그 금지 — 카운터만 증가, 주기적으로 집계 1줄 기록 + 롤링.
 * (전송→확인→삭제 오프로드는 컨트롤 플레인 생긴 뒤의 훅. 현재는 로컬 롤링만.)
 */
#include "assm.h"

void meter_in(session *s, gw_route *rt, size_t len)
{
    s->in_bytes += len; s->in_pkts++;
    if (rt) { rt->in_bytes += len; rt->in_pkts++; }
}

void meter_out(session *s, gw_route *rt, size_t len)
{
    s->out_bytes += len; s->out_pkts++;
    if (rt) { rt->out_bytes += len; rt->out_pkts++; }
}

int meter_over_cap(const gw_route *rt)
{
    return rt->cap_bytes && rt->out_bytes >= rt->cap_bytes;   /* egress 기준 */
}

void meter_flush(const gw_cfg *cfg, ULONGLONG now)
{
    static ULONGLONG last_flush = 0, last_roll = 0;
    char path[MAX_PATH], rolled[MAX_PATH];
    FILE *f;

    if (!*cfg->meter_dir) return;
    if (last_flush && (now - last_flush) < 10000) return;   /* 10초마다 집계 */
    last_flush = now;
    if (!last_roll) last_roll = now;

    snprintf(path, sizeof path, "%s\\meter.log", cfg->meter_dir);

    /* 롤링: 1시간마다 현재 파일을 분리(.<ts>) → 전송/삭제는 상위 훅 */
    if ((now - last_roll) >= 3600000ULL) {
        snprintf(rolled, sizeof rolled, "%s\\meter-%llu.log", cfg->meter_dir, (unsigned long long)time(NULL));
        rename(path, rolled);   /* 실패(없음)는 무시 */
        last_roll = now;
    }

    f = fopen(path, "a");
    if (!f) return;
    for (int i = 0; i < cfg->n_routes; i++) {
        const gw_route *rt = &cfg->routes[i];
        fprintf(f, "%llu tenant=%u proto=%d ports=%u-%u in_b=%llu out_b=%llu in_p=%llu out_p=%llu\n",
                (unsigned long long)time(NULL), rt->tenant_id, rt->proto, rt->pub_lo, rt->pub_hi,
                (unsigned long long)rt->in_bytes, (unsigned long long)rt->out_bytes,
                (unsigned long long)rt->in_pkts, (unsigned long long)rt->out_pkts);
    }
    fclose(f);
}
