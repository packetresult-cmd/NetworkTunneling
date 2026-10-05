/* config.c
 * 프로그램 옵션 기본값과 경로 초기화.
 */
#include "assm.h"

Opts O;
char g_workdir[MAX_PATH], g_wgdir[MAX_PATH], g_wg[MAX_PATH], g_wgexe[MAX_PATH];

void opts_default(void)
{
    memset(&O, 0, sizeof O);
    O.wgport = 51820;
    strcpy(O.subnet, "10.8.0.0/24");
    strcpy(O.serverip, "10.8.0.1");
    strcpy(O.clientip, "10.8.0.2");
    strcpy(O.dns, "1.1.1.1");
    O.mtu = 1420;
    O.udp[0] = 7777; O.udp[1] = 7778; O.udp[2] = 27015; O.nudp = 3;
    O.qport = 27015;
    O.timeout_ms = 3000;
}
void init_paths(void)
{
    char pd[MAX_PATH] = "C:\\ProgramData", pf64[MAX_PATH] = "";
    GetEnvironmentVariableA("ProgramData", pd, sizeof pd);
    if (!GetEnvironmentVariableA("ProgramW6432", pf64, sizeof pf64))
        if (!GetEnvironmentVariableA("ProgramFiles", pf64, sizeof pf64)) strcpy(pf64, "C:\\Program Files");
    join(g_workdir, sizeof g_workdir, pd, "ASSM-Tunnel");
    join(g_wgdir, sizeof g_wgdir, pf64, "WireGuard");
    join(g_wg, sizeof g_wg, g_wgdir, "wg.exe");
    join(g_wgexe, sizeof g_wgexe, g_wgdir, "wireguard.exe");
}
