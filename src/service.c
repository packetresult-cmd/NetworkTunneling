/* service.c
 * WireGuard 터널 서비스, 네트워크 어댑터, 핸드셰이크 조회.
 */
#include "assm.h"
#include <iphlpapi.h>

BOOL svc_state(const char *name, DWORD *state)
{
    SC_HANDLE m = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT), s;
    SERVICE_STATUS st;
    char full[96];
    BOOL ok = FALSE;
    if (!m) return FALSE;
    snprintf(full, sizeof full, "WireGuardTunnel$%s", name);
    s = OpenServiceA(m, full, SERVICE_QUERY_STATUS);
    if (s) {
        if (QueryServiceStatus(s, &st)) { ok = TRUE; if (state) *state = st.dwCurrentState; }
        else { ok = TRUE; if (state) *state = 0; }
        CloseServiceHandle(s);
    }
    CloseServiceHandle(m);
    return ok;
}

const char *state_name(DWORD s)
{
    switch (s) {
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
    if (!svc_state(name, NULL)) return TRUE;
    snprintf(cmd, sizeof cmd, "\"%s\" /uninstalltunnelservice %s", g_wgexe, name);
    run(cmd, NULL, NULL, 0, NULL);
    for (i = 0; i < 40 && svc_state(name, NULL); i++) Sleep(500);
    return !svc_state(name, NULL);
}

BOOL tunnel_install(const char *conf)
{
    char cmd[2 * MAX_PATH + 64];
    DWORD code = 1;
    snprintf(cmd, sizeof cmd, "\"%s\" /installtunnelservice \"%s\"", g_wgexe, conf);
    return run(cmd, NULL, NULL, 0, &code) && code == 0;
}

BOOL adapter_exists(const char *name)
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

/* 마지막 핸드셰이크 이후 초. 없으면 -1 */
long handshake_age(const char *tunnel)
{
    char cmd[MAX_PATH + 64], out[512];
    DWORD code = 1;
    char *p;
    long long epoch;
    snprintf(cmd, sizeof cmd, "\"%s\" show %s latest-handshakes", g_wg, tunnel);
    if (!run(cmd, NULL, out, sizeof out, &code) || code != 0) return -1;
    p = strpbrk(out, " \t");
    if (!p) return -1;
    epoch = _strtoi64(p + 1, NULL, 10);
    if (epoch <= 0) return -1;
    return (long)((long long)time(NULL) - epoch);
}
