/* core.c — config 로부터 전체 상태를 재적용/해제. 모든 변경 명령이 거쳐 간다.
 * 멱등성(S-04): 몇 번을 실행하든 결과가 같다. */
#include "relay.h"
#include <string.h>

int relay_apply(const config_t *c) {
    if (sysctl_enable_forwarding() != 0) return -1;
    if (wg_iface_up(c) != 0) return -1;
    if (nft_apply(c) != 0) return -1;
    return 0;
}

int relay_teardown(const config_t *c) {
    nft_clear();
    wg_iface_down(c);
    /* 포워딩 런타임 값은 건드리지 않는다(다른 서비스 보호). 영구 파일만 uninstall 에서 제거. */
    return 0;
}
