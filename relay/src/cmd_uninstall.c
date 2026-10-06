/* cmd_uninstall.c — relay uninstall: 규칙·서비스·인터페이스 전부 제거(X-03).
 *   기본   : nft 테이블, wg 인터페이스, systemd 유닛, 영구 sysctl 제거.
 *   --purge: 키/설정/피어(/etc/ark-relay)까지 삭제.
 * 원상복구가 목표이므로 우리가 만든 것만 지운다. */
#include "relay.h"
#include <stdio.h>
#include <stdlib.h>

int cmd_uninstall(int argc, char **argv) {
    if (!is_root() && !G.dry_run) { log_err("root 권한이 필요합니다 (sudo)."); return EX_FAIL; }
    bool purge = arg_flag(argc, argv, "purge");

    if (!G.yes && !G.dry_run) {
        if (!confirm("중계 규칙과 서비스를 제거합니다. 계속할까요?")) {
            log_info("취소했습니다.");
            return EX_OK;
        }
    }

    config_t c;
    config_load(&c);

    service_remove();
    relay_teardown(&c);
    sysctl_disable_forwarding();

    if (purge && !G.dry_run) {
        const char *rm[] = { "rm", "-rf", ETC_DIR, NULL };
        run(rm, NULL);
    } else if (purge && G.dry_run) {
        printf("+ rm -rf %s\n", ETC_DIR);
    }

    if (G.json) {
        jout *j = jout_begin();
        jout_kv_bool(j, "ok", true);
        jout_kv_str(j, "action", "uninstall");
        jout_kv_bool(j, "purged", purge);
        char *s = jout_finish(j); printf("%s\n", s); free(s);
    } else {
        log_info("제거 완료.%s", purge ? " (키·설정 포함)" : " (키·설정은 보존, 완전 삭제는 --purge)");
        printf("※ 클라우드 보안그룹/방화벽의 포트 규칙은 콘솔에서 직접 지우세요.\n");
    }
    return EX_OK;
}
