/* cmd_license.c — relay activate <키> / relay update
 *
 * 중요(L-01): 라이선스는 "우리 앱의 기능·업데이트"를 통제할 뿐, 터널 자체는
 * 라이선스에 의존하지 않는다. 그래서 라이선스 서버가 죽어도 relay 터널은
 * 계속 동작한다. 아래는 CLI 쪽 배선이며, 실제 서버 검증(POST /v1/activate 등
 * Ed25519 서명 토큰)은 기획 3단계에서 붙인다. 지금은 키 형식 검증 + 기기 지문
 * 기록 + 토큰 로컬 저장까지 한다. 서버 URL 이 설정되면 이 자리에서 호출한다.
 */
#include "relay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ARK-XXXX-XXXX-XXXX 형식 검증 */
static bool valid_key(const char *k) {
    if (!k) return false;
    if (strncmp(k, "ARK-", 4) != 0) return false;
    int groups = 0, inlen = 0;
    for (const char *p = k + 4; ; p++) {
        if (*p == '-' || *p == '\0') {
            if (inlen != 4) return false;
            groups++; inlen = 0;
            if (*p == '\0') break;
        } else if (isalnum((unsigned char)*p)) {
            inlen++;
            if (inlen > 4) return false;
        } else return false;
    }
    return groups == 3;
}

/* 비암호학적 기기 지문(placeholder). 실제 지문·서명은 3단계 라이선스 서버에서.
 * VPS 비밀번호·키·IP 는 포함하지 않는다(L-02). */
static unsigned long fingerprint(void) {
    char *mid = read_file("/etc/machine-id");
    if (!mid) mid = read_file("/var/lib/dbus/machine-id");
    unsigned long h = 1469598103934665603UL; /* FNV-1a */
    const char *s = mid ? mid : "unknown";
    for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211UL; }
    free(mid);
    return h;
}

int cmd_license(int argc, char **argv, const char *which) {
    if (!strcmp(which, "activate")) {
        const char *key = positional(argc, argv, 0);
        if (!key) key = arg_str(argc, argv, "key", NULL);
        if (!valid_key(key)) {
            log_err("라이선스 키 형식이 올바르지 않습니다 (예: ARK-XXXX-XXXX-XXXX).");
            return EX_ARGS;
        }
        unsigned long fp = fingerprint();
        mkdir_p(ETC_DIR, 0700);
        /* 로컬 토큰(자리표시자). 서버 검증 붙기 전까지 서명 없음. */
        char tok[512];
        snprintf(tok, sizeof tok,
            "{\"key\":\"%s\",\"device_fp\":\"%016lx\",\"type\":\"vps\","
            "\"server_verified\":false,\"note\":\"phase3 서버 검증 대기\"}\n", key, fp);
        if (!G.dry_run) write_file(TOKEN_PATH, tok, 0600);

        if (G.json) {
            jout *j = jout_begin();
            jout_kv_bool(j, "ok", true);
            jout_kv_str(j, "action", "activate");
            jout_kv_str(j, "key", key);
            char fpbuf[32]; snprintf(fpbuf, sizeof fpbuf, "%016lx", fp);
            jout_kv_str(j, "device_fp", fpbuf);
            jout_kv_bool(j, "server_verified", false);
            jout_kv_str(j, "note", "라이선스 서버 검증은 3단계에서 연결됩니다. 터널은 라이선스와 무관하게 동작합니다.");
            char *s = jout_finish(j); printf("%s\n", s); free(s);
        } else {
            log_info("라이선스 키 로컬 저장됨 (기기 지문 %016lx).", fp);
            printf("  ※ 서버 검증은 라이선스 서버(3단계) 연결 후 활성화됩니다.\n");
            printf("  ※ 터널은 라이선스 상태와 무관하게 계속 동작합니다(L-01).\n");
        }
        return EX_OK;
    }

    if (!strcmp(which, "update")) {
        /* GET /v1/update 로 최신 버전/다운로드 주소를 받는 자리. 서버 없으면 현재 버전 보고. */
        if (G.json) {
            jout *j = jout_begin();
            jout_kv_bool(j, "ok", true);
            jout_kv_str(j, "action", "update");
            jout_kv_str(j, "current_version", RELAY_VERSION);
            jout_kv_bool(j, "update_available", false);
            jout_kv_str(j, "note", "업데이트 서버는 3단계에서 연결됩니다.");
            char *s = jout_finish(j); printf("%s\n", s); free(s);
        } else {
            printf("현재 버전 %s — 업데이트 서버는 3단계에서 연결됩니다.\n", RELAY_VERSION);
        }
        return EX_OK;
    }

    log_err("알 수 없는 라이선스 명령: %s", which);
    return EX_ARGS;
}
