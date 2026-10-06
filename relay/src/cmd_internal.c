/* cmd_internal.c — systemd 전용 _up/_down. 저장된 config 로 전체 재적용/해제.
 * 재부팅 후 ark-relay.service 가 _up 을 호출해 자동 복구한다(X-02). */
#include "relay.h"
#include <stdio.h>

int cmd_internal_up(int argc, char **argv) {
    (void)argc; (void)argv;
    config_t c;
    if (config_load(&c) != 0) { log_err("_up: 설정이 없습니다."); return EX_FAIL; }
    if (!c.has_server_keys) { log_err("_up: 서버 키가 없습니다. `relay setup` 필요."); return EX_FAIL; }
    if (relay_apply(&c) != 0) return EX_FAIL;
    log_info("ark-relay 적용됨 (피어 %d).", c.n_peers);
    return EX_OK;
}

int cmd_internal_down(int argc, char **argv) {
    (void)argc; (void)argv;
    config_t c;
    config_load(&c);
    relay_teardown(&c);
    log_info("ark-relay 내림.");
    return EX_OK;
}
