/* main.c — relay CLI 진입점/디스패치.
 * 사용법: relay <명령> [옵션]   (--json, --dry-run, -y/--force, -v 전역 옵션) */
#include "relay.h"
#include <stdio.h>
#include <string.h>

static void usage(void) {
    printf(
"relay %s — ARK 중계 VPS 도구 (WireGuard + nftables 부분 터널)\n"
"\n"
"사용법: relay <명령> [옵션]\n"
"\n"
"명령:\n"
"  setup        중계 VPS 구성(키·인터페이스·DNAT/SNAT·포워딩·서비스). 멱등.\n"
"  add-peer     게임 PC 등록 + 게임 PC용 WireGuard 설정 출력.\n"
"  status       핸드셰이크·포트별 패킷 수·서비스·라이선스 상태.\n"
"  check        게임 서버 A2S 응답을 VPS 쪽에서 점검(피어 + 공인 IP).\n"
"  activate <키> 라이선스 키 등록(ARK-XXXX-XXXX-XXXX).\n"
"  update       최신 버전 확인.\n"
"  uninstall    규칙·서비스·인터페이스 제거(--purge 로 키·설정까지).\n"
"\n"
"전역 옵션:\n"
"  --json       기계가 읽는 JSON 출력\n"
"  --dry-run    특권 명령을 실행하지 않고 보여만 줌\n"
"  -y, --force  확인 질문 생략\n"
"  -v           자세한 출력\n"
"  -h, --help   이 도움말\n"
"\n"
"setup 옵션: -public-ip -wan -wg-port -udp 7777,7778,27015 -tcp -subnet -server-ip -dns -mtu -regenerate\n"
"add-peer 옵션: --name --pubkey --ports --tcp --client-priv --genkey\n"
"check 옵션: --query-port --timeout\n"
"\n"
"종료 코드: 0 성공, 1 실패, 2 인자 오류.\n", RELAY_VERSION);
}

int main(int argc, char **argv) {
    if (argc < 2) { usage(); return EX_ARGS; }

    const char *cmd = argv[1];
    /* 명령 뒤 인자만 파서에 넘긴다 */
    int sub_argc = argc - 2;
    char **sub_argv = argv + 2;

    parse_global_opts(sub_argc, sub_argv);

    if (!strcmp(cmd, "-h") || !strcmp(cmd, "--help") || !strcmp(cmd, "help")) { usage(); return EX_OK; }
    if (!strcmp(cmd, "-V") || !strcmp(cmd, "--version") || !strcmp(cmd, "version")) { printf("relay %s\n", RELAY_VERSION); return EX_OK; }
    if (arg_flag(sub_argc, sub_argv, "help") || arg_flag(sub_argc, sub_argv, "h")) { usage(); return EX_OK; }

    if (!strcmp(cmd, "setup"))     return cmd_setup(sub_argc, sub_argv);
    if (!strcmp(cmd, "add-peer"))  return cmd_add_peer(sub_argc, sub_argv);
    if (!strcmp(cmd, "status"))    return cmd_status(sub_argc, sub_argv);
    if (!strcmp(cmd, "check"))     return cmd_check(sub_argc, sub_argv);
    if (!strcmp(cmd, "activate"))  return cmd_license(sub_argc, sub_argv, "activate");
    if (!strcmp(cmd, "update"))    return cmd_license(sub_argc, sub_argv, "update");
    if (!strcmp(cmd, "uninstall")) return cmd_uninstall(sub_argc, sub_argv);
    if (!strcmp(cmd, "_up"))       return cmd_internal_up(sub_argc, sub_argv);
    if (!strcmp(cmd, "_down"))     return cmd_internal_down(sub_argc, sub_argv);

    fprintf(stderr, "알 수 없는 명령: %s\n\n", cmd);
    usage();
    return EX_ARGS;
}
