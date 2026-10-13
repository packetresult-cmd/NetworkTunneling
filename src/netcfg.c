/* netcfg.c
 * IP 포워딩(레지스트리)과 Windows 방화벽 규칙.
 */
#include "assm.h"

BOOL set_ip_forwarding(DWORD v)
{
    HKEY k;
    LONG r = RegCreateKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters", 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL);
    if (r != ERROR_SUCCESS) return FALSE;
    r = RegSetValueExA(k, "IPEnableRouter", 0, REG_DWORD, (const BYTE *)&v, sizeof v);
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}

BOOL firewall_remove(void)
{
    /* 규칙이 없을 때(깨끗한 VPS) 빈 결과를 Remove- 에 파이프하면 에러가 나므로,
     * 존재할 때만 제거한다(멱등). */
    return ps_step("$r = Get-NetFirewallRule -Group '" FW_GROUP "' -ErrorAction SilentlyContinue;"
                   "if ($r) { $r | Remove-NetFirewallRule -ErrorAction SilentlyContinue }", "방화벽 규칙 제거");
}

BOOL firewall_rule(const char *name, const char *proto, const char *ports)
{
    char s[1024];
    snprintf(s, sizeof s,
             "New-NetFirewallRule -DisplayName '%s' -Group '" FW_GROUP "' -Direction Inbound -Protocol %s "
             "-LocalPort %s -Action Allow -Profile Any | Out-Null", name, proto, ports);
    return ps_step(s, "방화벽 규칙 추가");
}

int fw_count(void)
{
    char out[256];
    if (!ps("(Get-NetFirewallRule -Group '" FW_GROUP "' -ErrorAction SilentlyContinue | Measure-Object).Count", out, sizeof out)) return 0;
    return atoi(out);
}
