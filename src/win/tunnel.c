/* win/tunnel.c
 * WireGuard 터널 서비스와 네트워크 어댑터 (Windows).
 * 터널 서비스 이름: WireGuardTunnel$<name>
 */
#include "assm.h"
#include <iphlpapi.h>

static BOOL svc_query(const char *name, DWORD *state)
{
    SC_HANDLE m = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT), s;
    SERVICE_STATUS st;
    char full[96];
    BOOL ok = FALSE;
    if (!m) return FALSE;
    snprintf(full, sizeof full, "WireGuardTunnel$%s", name);
    s = OpenServiceA(m, full, SERVICE_QUERY_STATUS);
    if (s) {
        ok = TRUE;
        if (state) *state = QueryServiceStatus(s, &st) ? st.dwCurrentState : 0;
        CloseServiceHandle(s);
    }
    CloseServiceHandle(m);
    return ok;
}

const char *tunnel_status(const char *name)
{
    DWORD st = 0;
    if (!svc_query(name, &st)) return NULL;
    switch (st) {
    case SERVICE_RUNNING: return "Running";
    case SERVICE_STOPPED: return "Stopped";
    case SERVICE_START_PENDING: return "StartPending";
    case SERVICE_STOP_PENDING: return "StopPending";
    default: return "Unknown";
    }
}

BOOL tunnel_remove(const char *name)
{
    char cmd[MAX_PATH + 64];
    int i;
    if (!svc_query(name, NULL)) return TRUE;
    if (wg_installed()) snprintf(cmd, sizeof cmd, "\"%s\" /uninstalltunnelservice %s", g_wgexe, name);
    else snprintf(cmd, sizeof cmd, "sc.exe delete \"WireGuardTunnel$%s\"", name);   /* WireGuard 가 이미 지워진 경우 */
    run_ok(cmd);
    for (i = 0; i < 40 && svc_query(name, NULL); i++) Sleep(500);
    return !svc_query(name, NULL);
}

BOOL tunnel_install(const char *name, const char *conf)
{
    char cmd[2 * MAX_PATH + 64];
    (void)name;   /* 서비스 이름은 설정 파일 이름(<name>.conf)에서 정해진다 */
    snprintf(cmd, sizeof cmd, "\"%s\" /installtunnelservice \"%s\"", g_wgexe, conf);
    return run_ok(cmd);
}

static BOOL adapter_exists(const char *name)
{
    ULONG sz = 16384, r;
    IP_ADAPTER_ADDRESSES *a, *p;
    wchar_t wn[64];
    BOOL found = FALSE;
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wn, 64);
    for (int tries = 0; tries < 3; tries++) {
        a = (IP_ADAPTER_ADDRESSES *)malloc(sz);
        if (!a) return FALSE;
        r = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, NULL, a, &sz);
        if (r == ERROR_SUCCESS) {
            for (p = a; p; p = p->Next)
                if (p->FriendlyName && !_wcsicmp(p->FriendlyName, wn)) { found = TRUE; break; }
            free(a);
            return found;
        }
        free(a);
        if (r != ERROR_BUFFER_OVERFLOW) break;
    }
    return FALSE;
}


BOOL tunnel_wait_ready(const char *name, int timeout_ms)
{
    for (int waited = 0; waited <= timeout_ms; waited += 500) {
        if (adapter_exists(name)) return TRUE;
        Sleep(500);
    }
    return FALSE;
}
