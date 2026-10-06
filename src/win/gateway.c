/* win/gateway.c
 * Windows 게이트웨이 구성: 사전 점검, IP 포워딩, WinNAT(SNAT + 포트 DNAT), Windows 방화벽.
 *
 * NAT/방화벽 cmdlet 은 WMI 를 쓴다. WinNAT 이 없는 Windows 에서는 Get-NetNat 이
 * "잘못된 클래스입니다 (Invalid class, 0x80041010)" 로 실패하므로, 설치를 시작하기 전에
 * gateway_preflight() 에서 미리 확인하고 원인과 대안을 알려준다.
 */
#include "assm.h"

/* ------------------------------------------------------------------ 사전 점검 */

/* 각 WMI 기반 cmdlet 이 동작하는지 하나씩 확인. 오류 문구(로캘)에 의존하지 않고 HRESULT/CimException 으로 판별한다.
 * "없음(NotFound)" 오류는 클래스가 정상이라는 뜻이므로 OK 로 센다. */
static const char PREFLIGHT_PS[] =
    "function T($n,[scriptblock]$b){try{& $b | Out-Null;\"$n=OK\"}catch{"
    "$m=\"$($_.FullyQualifiedErrorId) $($_.Exception.Message)\";"
    "if($m -match '80041010|InvalidClass|Invalid class'){\"$n=INVALID_CLASS\"}"
    "elseif($m -match 'NotFound|ObjectNotFound|No MSFT_'){\"$n=OK\"}"
    "else{\"$n=ERROR\"}}};"
    "T 'NetNat' {Get-NetNat};"
    "T 'NetFirewall' {Get-NetFirewallRule -DisplayName 'assm-preflight-none'};"
    "T 'NetRoute' {Get-NetRoute -AddressFamily IPv4 -DestinationPrefix '0.0.0.0/0'};"
    "T 'NetIPInterface' {Get-NetIPInterface -AddressFamily IPv4};"
    "$o=@(Get-NetNat -ErrorAction SilentlyContinue | Where-Object Name -ne '" NAT_NAME "');"
    "if($o.Count){\"OtherNat=\"+($o.Name -join ',')}";

static void print_winnat_help(void)
{
    say(C_YELLOW,
        "\nWinNAT(WMI 클래스 MSFT_NetNat)을 이 Windows 에서 쓸 수 없습니다. (오류 0x80041010 \"잘못된 클래스입니다\")\n"
        "  흔한 원인: ① NAT 를 제공하는 Windows 기능(Hyper-V 등)이 없는 에디션/VPS 이미지  ② WMI 저장소 손상\n"
        "  해결 방법:\n"
        "   A) Linux VPS 에서 이 프로그램으로 vps-setup 을 실행하세요. (iptables 기반이라 이 문제가 없습니다. 권장)\n"
        "   B) Hyper-V 기능을 설치하고 재부팅한 뒤 다시 시도 (VPS 가 중첩 가상화를 지원해야 합니다):\n"
        "        Install-WindowsFeature Hyper-V -IncludeManagementTools   (Server)\n"
        "        Enable-WindowsOptionalFeature -Online -FeatureName Microsoft-Hyper-V-All   (Windows 10/11)\n"
        "   C) WMI 저장소 복구 (관리자 cmd, WMI 데이터가 초기화되므로 마지막 수단):\n"
        "        net stop winmgmt /y && winmgmt /salvagerepository && winmgmt /resetrepository  → 재부팅\n"
        "  아직 아무것도 설치/변경하지 않았습니다.\n");
}

static void print_wmi_help(const char *which)
{
    say(C_YELLOW,
        "\nWMI 클래스(%s)를 사용할 수 없습니다. (\"잘못된 클래스입니다\" / 0x80041010)\n"
        "  WMI 저장소가 손상된 경우가 많습니다. 관리자 cmd 에서:\n"
        "    net stop winmgmt /y && winmgmt /salvagerepository && winmgmt /resetrepository  → 재부팅\n"
        "  또는 Linux VPS 에서 이 프로그램을 쓰세요. 아직 아무것도 설치/변경하지 않았습니다.\n", which);
}

BOOL gateway_preflight(BOOL install_missing)
{
    char out[1024];
    BOOL ok = TRUE;
    (void)install_missing;

    if (!ps(PREFLIGHT_PS, out, sizeof out) && !*out) {
        say(C_RED, "PowerShell 점검을 실행하지 못했습니다.\n");
        return FALSE;
    }
    if (!strstr(out, "NetNat=")) {
        say(C_RED, "네트워크 cmdlet 점검 결과를 받지 못했습니다. PowerShell 5.1 이상과 NetNat/NetSecurity 모듈이 필요합니다.\n");
        return FALSE;
    }
    if (strstr(out, "NetNat=INVALID_CLASS")) { print_winnat_help(); return FALSE; }
    if (strstr(out, "NetFirewall=INVALID_CLASS")) { print_wmi_help("MSFT_NetFirewallRule"); return FALSE; }
    if (strstr(out, "NetRoute=INVALID_CLASS")) { print_wmi_help("MSFT_NetRoute"); return FALSE; }
    if (strstr(out, "NetIPInterface=INVALID_CLASS")) { print_wmi_help("MSFT_NetIPInterface"); return FALSE; }
    if (strstr(out, "NetNat=ERROR") || strstr(out, "NetFirewall=ERROR") || strstr(out, "NetRoute=ERROR") || strstr(out, "NetIPInterface=ERROR")) {
        say(C_RED, "네트워크 cmdlet 점검이 실패했습니다:\n%s\n", out);
        ok = FALSE;
    }
    {
        const char *p = strstr(out, "OtherNat=");
        if (p) {
            char names[256];
            snprintf(names, sizeof names, "%s", p + 9);
            trim(names);
            say(C_RED, "다른 NAT 네트워크가 이미 있습니다(%s). WinNAT 은 하나만 지원하므로 먼저 정리하세요.\n", names);
            ok = FALSE;
        }
    }
    return ok;
}

/* ------------------------------------------------------------------ 포워딩 / NAT */

void gateway_conf_extra(char *out, size_t sz)
{
    (void)sz;
    out[0] = 0;   /* Windows 는 터널 설정 파일에 NAT 규칙을 넣지 않는다 */
}

static BOOL set_ip_forwarding(DWORD v)
{
    HKEY k;
    LONG r = RegCreateKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters", 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL);
    if (r != ERROR_SUCCESS) return FALSE;
    r = RegSetValueExA(k, "IPEnableRouter", 0, REG_DWORD, (const BYTE *)&v, sizeof v);
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}

BOOL gateway_apply(void)
{
    char s[4096], out[1024], udps[256], tcps[256];
    int i;

    step("IP 포워딩 활성화");
    if (!set_ip_forwarding(1)) { say(C_RED, "레지스트리(IPEnableRouter) 설정 실패\n"); return FALSE; }
    if (!ps("$t='" TUN_VPS "';"
            "$e=(Get-NetRoute -DestinationPrefix '0.0.0.0/0' -AddressFamily IPv4 | Where-Object InterfaceAlias -ne $t | "
            "Sort-Object { $_.RouteMetric + (Get-NetIPInterface -InterfaceIndex $_.InterfaceIndex -AddressFamily IPv4).InterfaceMetric } | "
            "Select-Object -First 1).InterfaceAlias;"
            "if(-not $e){throw 'No external interface with a default route was found.'};"
            "foreach($a in @($t,$e)){Set-NetIPInterface -InterfaceAlias $a -AddressFamily IPv4 -Forwarding Enabled};"
            "[Console]::Out.Write($e)", out, sizeof out)) {
        trim(out);
        say(C_RED, "인터페이스 포워딩 설정 실패: %s\n", out);
        return FALSE;
    }
    pf("  포워딩: " TUN_VPS ", %s\n", out);

    step("WinNAT 구성");
    ports_str(O.udp, O.nudp, udps, sizeof udps);
    ports_str(O.tcp, O.ntcp, tcps, sizeof tcps);
    snprintf(s, sizeof s,
             "Get-NetNatStaticMapping -NatName '" NAT_NAME "' -ErrorAction SilentlyContinue | Remove-NetNatStaticMapping -Confirm:$false;"
             "Get-NetNat -Name '" NAT_NAME "' -ErrorAction SilentlyContinue | Remove-NetNat -Confirm:$false;"
             "New-NetNat -Name '" NAT_NAME "' -InternalIPInterfaceAddressPrefix '%s' | Out-Null;", O.subnet);
    if (O.nudp)
        snprintf(s + strlen(s), sizeof s - strlen(s),
                 "foreach($p in %s){Add-NetNatStaticMapping -NatName '" NAT_NAME "' -Protocol UDP -ExternalIPAddress '0.0.0.0/24' "
                 "-ExternalPort $p -InternalIPAddress '%s' -InternalPort $p | Out-Null};", udps, O.clientip);
    if (O.ntcp)
        snprintf(s + strlen(s), sizeof s - strlen(s),
                 "foreach($p in %s){Add-NetNatStaticMapping -NatName '" NAT_NAME "' -Protocol TCP -ExternalIPAddress '0.0.0.0/24' "
                 "-ExternalPort $p -InternalIPAddress '%s' -InternalPort $p | Out-Null};", tcps, O.clientip);
    if (!ps_step(s, "NAT 구성")) {
        say(C_YELLOW, "일부 설정이 이미 적용됐을 수 있습니다. 되돌리려면: vps-uninstall -force\n");
        return FALSE;
    }
    for (i = 0; i < O.nudp; i++) pf("  UDP %d → %s:%d\n", O.udp[i], O.clientip, O.udp[i]);
    for (i = 0; i < O.ntcp; i++) pf("  TCP %d → %s:%d\n", O.tcp[i], O.clientip, O.tcp[i]);
    return TRUE;
}

BOOL gateway_present(void)
{
    char out[64];
    /* 클래스가 없는 Windows 에서도 오류 없이 "없음" 으로 처리되도록 try/catch */
    if (!ps("try{if(Get-NetNat -Name '" NAT_NAME "' -ErrorAction Stop){'1'}}catch{}", out, sizeof out)) return FALSE;
    return out[0] == '1';
}

BOOL gateway_remove(void)
{
    return ps_step("try{Get-NetNatStaticMapping -NatName '" NAT_NAME "' -ErrorAction Stop | Remove-NetNatStaticMapping -Confirm:$false}catch{};"
                   "Remove-NetNat -Name '" NAT_NAME "' -Confirm:$false", "NAT 제거");
}

BOOL gateway_disable_routing(void)
{
    set_ip_forwarding(0);
    return ps_step("Get-NetIPInterface -AddressFamily IPv4 | Where-Object Forwarding -eq 'Enabled' | "
                   "ForEach-Object { Set-NetIPInterface -InterfaceIndex $_.InterfaceIndex -AddressFamily IPv4 -Forwarding Disabled }",
                   "포워딩 해제");
}

void gateway_status(void)
{
    pf("NAT " NAT_NAME "  : %s\n", gateway_present() ? "있음" : "없음");
}

/* ------------------------------------------------------------------ Windows 방화벽 */

const char *firewall_label(void) { return "Windows 방화벽"; }

BOOL firewall_remove(void)
{
    return ps_step("Get-NetFirewallRule -Group '" FW_GROUP "' -ErrorAction SilentlyContinue | Remove-NetFirewallRule", "방화벽 규칙 제거");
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
