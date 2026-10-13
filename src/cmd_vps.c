/* cmd_vps.c
 * 명령: vps-setup / vps-status / vps-uninstall.
 */
#include "assm.h"

int cmd_vps_setup(void)
{
    char keyfile[MAX_PATH], sconf[MAX_PATH], cconf[MAX_PATH], pub[64], *kj = NULL, text[2048], s[4096], out[1024];
    KeyPair srv, cli;
    char udps[256], tcps[256], prefix[8];
    BOOL reuse = FALSE;
    int i;

    step("사전 확인");
    if (!ensure_wireguard()) return 1;
    if (!ps("if(-not (Get-Command New-NetNat -ErrorAction SilentlyContinue)){throw 'WinNAT (New-NetNat) is not available on this Windows.'};"
            "$o=@(Get-NetNat -ErrorAction SilentlyContinue | Where-Object Name -ne '" NAT_NAME "');"
            "if($o.Count){throw ('Another NAT network exists: ' + ($o.Name -join ', ') + '. WinNAT supports only one; remove it first.')}",
            out, sizeof out)) {
        trim(out);
        say(C_RED, "WinNAT 사용 불가 또는 다른 NAT 존재: %s\n", out);
        return 1;
    }
    if (!ensure_workdir()) return 1;
    join(keyfile, sizeof keyfile, g_workdir, "keys.json");
    join(sconf, sizeof sconf, g_workdir, TUN_VPS ".conf");
    join(cconf, sizeof cconf, g_workdir, "client-gamepc.conf");
    snprintf(prefix, sizeof prefix, "%s", strchr(O.subnet, '/') + 1);

    step("키 준비");
    if (!O.regenerate && (kj = read_file(keyfile)) != NULL) {
        reuse = json_val(kj, "Server", "Private", srv.priv, sizeof srv.priv) &&
                json_val(kj, "Server", "Public", srv.pub, sizeof srv.pub) &&
                json_val(kj, "Client", "Private", cli.priv, sizeof cli.priv) &&
                json_val(kj, "Client", "Public", cli.pub, sizeof cli.pub);
        free(kj);
    }
    if (reuse) {
        pf("  기존 키 재사용\n");
    } else {
        if (!gen_keypair(&srv) || !gen_keypair(&cli)) { say(C_RED, "키 생성 실패 (wg.exe)\n"); return 1; }
        snprintf(text, sizeof text,
                 "{\r\n  \"Server\": {\r\n    \"Private\": \"%s\",\r\n    \"Public\": \"%s\"\r\n  },\r\n"
                 "  \"Client\": {\r\n    \"Private\": \"%s\",\r\n    \"Public\": \"%s\"\r\n  }\r\n}\r\n",
                 srv.priv, srv.pub, cli.priv, cli.pub);
        if (!write_file(keyfile, text)) { say(C_RED, "keys.json 저장 실패\n"); return 1; }
        pf("  새 키 생성 (게임 PC 설정도 새로 적용해야 합니다)\n");
    }

    step("공인 IP 확인");
    snprintf(pub, sizeof pub, "%s", O.publicip);
    if (!*pub)
        http_text("http://169.254.169.254/metadata/instance/network/interface/0/ipv4/ipAddress/0/publicIpAddress?api-version=2021-02-01&format=text",
                  "Metadata: true", pub, sizeof pub, 3000);
    if (!valid_ip(pub)) pub[0] = 0;
    if (!*pub && !egress_ip(pub, sizeof pub)) { say(C_RED, "공인 IP를 알아내지 못했습니다. -public-ip 로 직접 지정하세요.\n"); return 1; }
    if (!valid_ip(pub)) { say(C_RED, "공인 IP 형식이 올바르지 않습니다: %s\n", pub); return 1; }
    pf("  VPS 공인 IP: %s\n", pub);

    step("WireGuard 서버 터널 설치");
    snprintf(text, sizeof text,
             "[Interface]\r\nPrivateKey = %s\r\nListenPort = %d\r\nAddress = %s/%s\r\n\r\n"
             "[Peer]\r\n# 게임 PC\r\nPublicKey = %s\r\nAllowedIPs = %s/32\r\n",
             srv.priv, O.wgport, O.serverip, prefix, cli.pub, O.clientip);
    if (!write_file(sconf, text)) { say(C_RED, "서버 설정 저장 실패\n"); return 1; }
    if (!tunnel_remove(TUN_VPS)) { say(C_RED, "기존 터널 서비스를 제거하지 못했습니다.\n"); return 1; }
    if (!tunnel_install(sconf)) { say(C_RED, "터널 서비스 설치 실패\n"); return 1; }
    for (i = 0; i < 60 && !adapter_exists(TUN_VPS); i++) Sleep(500);
    if (!adapter_exists(TUN_VPS)) { say(C_RED, "터널 어댑터(" TUN_VPS ")가 올라오지 않았습니다. 이벤트 뷰어를 확인하세요.\n"); return 1; }
    pf("  어댑터 " TUN_VPS " 활성\n");

    step("IP 포워딩 활성화");
    if (!set_ip_forwarding(1)) { say(C_RED, "레지스트리(IPEnableRouter) 설정 실패\n"); return 1; }
    if (!ps("$t='" TUN_VPS "';"
            "$e=(Get-NetRoute -DestinationPrefix '0.0.0.0/0' -AddressFamily IPv4 | Where-Object InterfaceAlias -ne $t | "
            "Sort-Object { $_.RouteMetric + (Get-NetIPInterface -InterfaceIndex $_.InterfaceIndex -AddressFamily IPv4).InterfaceMetric } | "
            "Select-Object -First 1).InterfaceAlias;"
            "if(-not $e){throw 'No external interface with a default route was found.'};"
            "foreach($a in @($t,$e)){Set-NetIPInterface -InterfaceAlias $a -AddressFamily IPv4 -Forwarding Enabled};"
            "[Console]::Out.Write($e)", out, sizeof out)) {
        trim(out);
        say(C_RED, "인터페이스 포워딩 설정 실패: %s\n", out);
        return 1;
    }
    pf("  포워딩: " TUN_VPS ", %s\n", out);

    ports_str(O.udp, O.nudp, udps, sizeof udps);
    ports_str(O.tcp, O.ntcp, tcps, sizeof tcps);
    if (!O.gw_mode) {
        step("WinNAT 구성");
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
        if (!ps_step(s, "NAT 구성")) return 1;
        for (i = 0; i < O.nudp; i++) pf("  UDP %d → %s:%d\n", O.udp[i], O.clientip, O.udp[i]);
        for (i = 0; i < O.ntcp; i++) pf("  TCP %d → %s:%d\n", O.tcp[i], O.clientip, O.tcp[i]);
    } else {
        step("게이트웨이 모드: 커널 DNAT 생략");
        pf("  'gateway' 명령이 공개 포트(UDP %s / TCP %s)를 직접 리슨·검증합니다.\n",
           O.nudp ? udps : "-", O.ntcp ? tcps : "-");
    }

    step("Windows 방화벽");
    /* 방화벽은 치명적 아님: 클라우드는 NSG 가 1차 관문이므로, 규칙 설정이 실패해도
     * 터널·conf 생성까지는 진행한다(필요 시 NSG/수동 허용). */
    if (!firewall_remove()) warn("기존 방화벽 규칙 제거 실패 — 계속 진행");
    snprintf(out, sizeof out, "%d", O.wgport);
    if (!firewall_rule("ASSM Tunnel - WireGuard", "UDP", out)) warn("WireGuard 방화벽 규칙 추가 실패 — NSG/수동 허용 필요할 수 있음");
    if (O.nudp && !firewall_rule("ASSM Tunnel - Game UDP", "UDP", udps)) warn("게임 UDP 방화벽 규칙 추가 실패 — NSG/수동 허용 필요할 수 있음");
    if (O.ntcp && !firewall_rule("ASSM Tunnel - Game TCP", "TCP", tcps)) warn("게임 TCP 방화벽 규칙 추가 실패 — NSG/수동 허용 필요할 수 있음");

    step("게임 PC용 설정 생성");
    /* 전체 터널: 0.0.0.0/0 대신 /1 두 개(wireguard-windows 킬스위치 회피).
     * 게이트웨이 모드: 스플릿 터널 — VPS 터널 IP 만 라우팅(게임 PC 는 자기 인터넷 유지). */
    {
        char allowed[64];
        if (O.gw_mode) snprintf(allowed, sizeof allowed, "%s/32", O.serverip);
        else           snprintf(allowed, sizeof allowed, "0.0.0.0/1, 128.0.0.0/1");
        snprintf(text, sizeof text,
                 "[Interface]\r\nPrivateKey = %s\r\nAddress = %s/%s\r\nDNS = %s\r\nMTU = %d\r\n\r\n"
                 "[Peer]\r\n# ASSM 게이트웨이\r\nPublicKey = %s\r\nEndpoint = %s:%d\r\n"
                 "AllowedIPs = %s\r\nPersistentKeepalive = 25\r\n",
                 cli.priv, O.clientip, prefix, O.dns, O.mtu, srv.pub, pub, O.wgport, allowed);
    }
    if (!write_file(cconf, text)) { say(C_RED, "클라이언트 설정 저장 실패\n"); return 1; }

    pf("\n");
    say(C_GREEN, "완료.\n");
    pf("  게임 PC 설정 파일 : %s\n", cconf);
    pf("    → 개인키가 들어 있으니 안전한 방법(RDP 클립보드/드라이브 등)으로 게임 PC에 옮기세요.\n\n");
    say(C_YELLOW, "남은 작업 (Azure 포털 → VM → 네트워킹 → 인바운드 포트 규칙):\n");
    pf("  UDP %d, %s 허용\n", O.wgport, udps);
    if (O.ntcp) pf("  TCP %s 허용\n", tcps);
    if (O.gw_mode) {
        pf("\n");
        say(C_CYAN, "이 VPS에서 게이트웨이를 실행하세요 (게임 PC 터널·서버가 올라온 뒤):\n");
        pf("  assm-tunnel gateway");
        if (O.nudp) pf(" -udp %s", udps);
        if (O.ntcp) pf(" -tcp %s", tcps);
        pf(" -backend-ip %s\n", O.clientip);
    }
    return 0;
}

/* ------------------------------------------------------------------ 명령: vps-status / vps-uninstall */
int cmd_vps_status(void)
{
    DWORD st = 0;
    char cmd[MAX_PATH + 64], out[2048];
    BOOL have = svc_state(TUN_VPS, &st);
    pf("터널 서비스 " TUN_VPS " : %s\n", have ? state_name(st) : "없음");
    if (have && wg_installed()) {
        snprintf(cmd, sizeof cmd, "\"%s\" show " TUN_VPS, g_wg);
        if (run(cmd, NULL, out, sizeof out, NULL)) { trim(out); pf("%s\n", out); }
    }
    if (ps("if(Get-NetNat -Name '" NAT_NAME "' -ErrorAction SilentlyContinue){'있음'}else{'없음'}", out, sizeof out))
        pf("NAT " NAT_NAME "  : %s\n", out);
    pf("방화벽 규칙 : %d개\n", fw_count());
    return 0;
}

int cmd_vps_uninstall(void)
{
    char out[256];
    DWORD st = 0;
    BOOL svc = svc_state(TUN_VPS, &st), nat = FALSE;
    int fw = fw_count();

    if (svc_state(TUN_GAMEPC, NULL)) {
        warn("이 PC에는 게임 PC용 터널(" TUN_GAMEPC ")이 있습니다. 여기는 게임 PC 같습니다. '게임 PC 제거'를 쓰세요.");
        if (!svc) return 0;
    }
    if (ps("if(Get-Command Get-NetNat -ErrorAction SilentlyContinue){if(Get-NetNat -Name '" NAT_NAME "' -ErrorAction SilentlyContinue){'1'}}", out, sizeof out))
        nat = out[0] == '1';
    if (!svc && !nat && !fw && !file_exists(g_workdir)) {
        say(C_YELLOW, "제거할 ASSM 터널 설정이 없습니다. (이미 제거됐거나 VPS가 아닙니다)\n");
        return 0;
    }
    pf("발견한 설정:\n  터널 서비스 " TUN_VPS " : %s\n  NAT " NAT_NAME "            : %s\n  방화벽 규칙            : %d개\n  설정 폴더              : %s\n\n",
       svc ? state_name(st) : "없음", nat ? "있음" : "없음", fw, file_exists(g_workdir) ? g_workdir : "없음");
    if (!O.force) {
        say(C_YELLOW, "게임 PC에서 먼저 '터널 끄기/제거'를 실행하셨나요? (VPS를 먼저 지우면 게임 PC 인터넷이 끊깁니다)\n");
        if (!confirm("계속하려면 y 입력")) { pf("취소했습니다.\n"); return 0; }
    }

    step("터널 서비스 제거");
    if (svc) {
        if (!wg_installed()) { char c[128]; snprintf(c, sizeof c, "sc.exe delete \"WireGuardTunnel$%s\"", TUN_VPS); run(c, NULL, NULL, 0, NULL); }
        else tunnel_remove(TUN_VPS);
        pf("  %s\n", svc_state(TUN_VPS, NULL) ? "실패: 서비스가 남아 있습니다" : "완료");
    } else pf("  없음\n");

    step("NAT 규칙 제거");
    if (nat) {
        ps_step("Get-NetNatStaticMapping -NatName '" NAT_NAME "' -ErrorAction SilentlyContinue | Remove-NetNatStaticMapping -Confirm:$false;"
                "Remove-NetNat -Name '" NAT_NAME "' -Confirm:$false", "NAT 제거");
        pf("  완료\n");
    } else pf("  없음\n");

    step("방화벽 규칙 제거");
    if (fw) { firewall_remove(); pf("  완료\n"); } else pf("  없음\n");

    if (O.disable_routing) {
        step("IP 포워딩 끄기");
        set_ip_forwarding(0);
        ps_step("Get-NetIPInterface -AddressFamily IPv4 | Where-Object Forwarding -eq 'Enabled' | "
                "ForEach-Object { Set-NetIPInterface -InterfaceIndex $_.InterfaceIndex -AddressFamily IPv4 -Forwarding Disabled }", "포워딩 해제");
        pf("  완료 (재부팅 후 완전히 적용)\n");
    }
    if (O.purge) {
        step("키와 설정 파일 삭제");
        if (file_exists(g_workdir)) { rmtree(g_workdir); pf("  %s 삭제\n", g_workdir); } else pf("  없음\n");
        pf("  다시 설치하면 새 키가 만들어지므로 게임 PC에도 새 conf를 설치해야 합니다.\n");
    }
    pf("\n");
    say(C_GREEN, "VPS 쪽 제거 완료.\n");
    if (!O.purge) pf("  키와 설정은 %s 에 남아 있습니다. 다시 설치하면 같은 키를 재사용합니다.\n", g_workdir);
    pf("  Azure/호스팅 쪽 인바운드 규칙(UDP %d, 게임 포트)은 직접 지우세요.\n", O.wgport);
    pf("  WireGuard 프로그램 자체는 지우지 않았습니다(필요하면 앱 및 기능에서 제거).\n");
    return 0;
}
