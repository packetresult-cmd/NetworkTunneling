/* game_source.c - (옵션) Source 엔진(A2S) per-game 강화 — 인터페이스 자리
 * 설계: cmd_verify.c 의 A2S 챌린지(resp[4]==0x41 → 챌린지 숫자 echo)를 게이트웨이
 * 측 검증으로 재구성한다. 현재는 인터페이스만 연결하고 generic 양방향 관찰로 위임한다.
 * (A2S airtight 강화는 로드맵 C-5 / G-5. 지금 OBSERVE 반환 = generic 과 동일 동작.)
 */
#include "assm.h"

static int src_on_new(session *s)
{
    (void)s;
    return 0;   /* 계속 — 강화 챌린지는 추후 */
}

static gverdict src_on_packet(session *s, const unsigned char *buf, int len)
{
    (void)s; (void)buf; (void)len;
    /* TODO(C-5): A2S 챌린지 왕복을 강제해 GV_VERIFY 반환.
     * 현재는 generic 양방향 관찰에 위임(OBSERVE). */
    return GV_OBSERVE;
}

static const GameProto SOURCE = { "source", src_on_new, src_on_packet };

const GameProto *proto_for(const char *name)
{
    if (name && !_stricmp(name, "source")) return &SOURCE;
    return NULL;   /* generic 폴백 */
}
