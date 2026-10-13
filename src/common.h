/* common.h - 공용 상수, 옵션 구조체, 전역 경로 */
#ifndef ASSM_COMMON_H
#define ASSM_COMMON_H

#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define APP_VERSION      "1.0.0"
#define DEFAULT_WG_VER   "0.5.3"
#define WG_BASE_URL      "https://download.wireguard.com/windows-client/"
#define TUN_GAMEPC       "assm"          /* 게임 PC 쪽 터널 이름 */
#define TUN_VPS          "assm-gw"       /* VPS 쪽 터널 이름 */
#define NAT_NAME         "ASSM-Tunnel"   /* WinNAT 이름 */
#define FW_GROUP         "ASSM Tunnel"   /* 방화벽 규칙 그룹 */
#define MAX_PORTS        32

/* 명령행/메뉴에서 받은 모든 옵션 */
typedef struct {
    int  wgport;
    char subnet[32], serverip[32], clientip[32], dns[64], publicip[64];
    int  mtu;
    int  udp[MAX_PORTS], nudp, tcp[MAX_PORTS], ntcp;
    int  regenerate, purge, disable_routing, force, keep_config, no_auto_install;
    char config[MAX_PATH], target[128], steamkey[128], wgver[32];
    int  qport, timeout_ms;
    /* gateway (주소 검증 게이트웨이) */
    char backendip[48];   /* 백엔드(게임 PC 터널 IP). 비면 10.8.0.2 */
    int  gw_cap_mb;       /* 테넌트 egress 상한(MB, 0=무제한) */
    char game[16];        /* per-game 모듈: generic|source */
    int  gw_mode;         /* vps-setup: 커널 DNAT 생략(게이트웨이가 경로) + 스플릿 터널 conf */
} Opts;

extern Opts O;
extern char g_workdir[MAX_PATH];   /* C:\ProgramData\ASSM-Tunnel */
extern char g_wgdir[MAX_PATH];     /* C:\Program Files\WireGuard */
extern char g_wg[MAX_PATH];        /* ...\wg.exe */
extern char g_wgexe[MAX_PATH];     /* ...\wireguard.exe */

void opts_default(void);
void init_paths(void);

#endif
