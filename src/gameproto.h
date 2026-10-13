/* gameproto.h - per-game 검증 플러그인 인터페이스
 * generic(게임 무관) 토대 위에 인기 게임용 강화 검증을 선택적으로 얹는다.
 * 모듈이 없으면(NULL) guard.c 의 generic 양방향 관찰로 폴백한다.
 * 설계: docs/CODE-DESIGN.md §5
 */
#ifndef ASSM_GAMEPROTO_H
#define ASSM_GAMEPROTO_H
#include "common.h"

typedef enum { GV_DROP = 0, GV_OBSERVE, GV_VERIFY } gverdict;

struct session_s;  /* guard.h 의 session (전방 선언) */

typedef struct GameProto {
    const char *name;                                   /* "source" 등 */
    /* 새 소스 첫 패킷: 챌린지 트리거 등. 0=계속, <0=드롭 */
    int (*on_new_source)(struct session_s *s);
    /* 매 패킷 판정 */
    gverdict (*on_packet)(struct session_s *s, const unsigned char *buf, int len);
} GameProto;

/* 이름으로 모듈 조회. 없거나 "generic" 이면 NULL → generic 폴백. */
const GameProto *proto_for(const char *name);

#endif
