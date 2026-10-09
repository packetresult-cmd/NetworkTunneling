/* win/platform.c
 * Windows 경로 초기화.
 */
#include "platform.h"
#if ASSM_OS_WINDOWS   /* 이 파일 전체가 Windows 전용 */

#include "assm.h"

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

#else
typedef int assm_skip_win_platform_c;   /* 다른 OS 에서는 빈 번역 단위가 되지 않게 */
#endif /* ASSM_OS_WINDOWS */
