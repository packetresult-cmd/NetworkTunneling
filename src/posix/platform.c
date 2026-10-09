/* posix/platform.c
 * Linux 경로 초기화.
 */
#include "platform.h"
#if ASSM_OS_LINUX   /* 이 파일 전체가 Linux 전용 */

#include "assm.h"

void init_paths(void)
{
    snprintf(g_workdir, sizeof g_workdir, "/etc/assm-tunnel");
    snprintf(g_wgdir, sizeof g_wgdir, "/etc/wireguard");
    snprintf(g_wg, sizeof g_wg, "wg");
    snprintf(g_wgexe, sizeof g_wgexe, "wg-quick");
}

#else
typedef int assm_skip_posix_platform_c;   /* 다른 OS 에서는 빈 번역 단위가 되지 않게 */
#endif /* ASSM_OS_LINUX */
