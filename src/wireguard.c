/* wireguard.c
 * WireGuard 설치 확인, 공식 MSI 자동 설치(서명 검증), 키 생성.
 */
#include "assm.h"
#include <wintrust.h>
#include <softpub.h>
#include <wincrypt.h>

BOOL wg_installed(void) { return file_exists(g_wg) && file_exists(g_wgexe); }
static const char *wg_arch(void)
{
    SYSTEM_INFO si;
    GetNativeSystemInfo(&si);
    switch (si.wProcessorArchitecture) {
    case PROCESSOR_ARCHITECTURE_ARM64: return "arm64";
    case PROCESSOR_ARCHITECTURE_INTEL: return "x86";
    default: return "amd64";
    }
}

/* MSI 의 Authenticode 서명 검증 + 서명자가 WireGuard 인지 확인 */
static BOOL verify_signature(const char *path, char *signer, size_t sz)
{
    wchar_t wp[MAX_PATH];
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    BOOL ok = FALSE;
    signer[0] = 0;
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wp, MAX_PATH);

    for (int attempt = 0; attempt < 2 && !ok; attempt++) {
        WINTRUST_FILE_INFO fi;
        WINTRUST_DATA wd;
        LONG r;
        memset(&fi, 0, sizeof fi);
        fi.cbStruct = sizeof fi;
        fi.pcwszFilePath = wp;
        memset(&wd, 0, sizeof wd);
        wd.cbStruct = sizeof wd;
        wd.dwUIChoice = WTD_UI_NONE;
        wd.fdwRevocationChecks = attempt == 0 ? WTD_REVOKE_WHOLECHAIN : WTD_REVOKE_NONE;
        wd.dwUnionChoice = WTD_CHOICE_FILE;
        wd.pFile = &fi;
        wd.dwStateAction = WTD_STATEACTION_VERIFY;
        r = WinVerifyTrust((HWND)INVALID_HANDLE_VALUE, &action, &wd);
        if (r == 0) {
            CRYPT_PROVIDER_DATA *pd = WTHelperProvDataFromStateData(wd.hWVTStateData);
            CRYPT_PROVIDER_SGNR *sg = pd ? WTHelperGetProvSignerFromChain(pd, 0, FALSE, 0) : NULL;
            CRYPT_PROVIDER_CERT *pc = sg ? WTHelperGetProvCertFromChain(sg, 0) : NULL;
            if (pc && pc->pCert)
                CertGetNameStringA(pc->pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, signer, (DWORD)sz);
            ok = strstr(signer, "WireGuard") != NULL;
        }
        wd.dwStateAction = WTD_STATEACTION_CLOSE;
        WinVerifyTrust((HWND)INVALID_HANDLE_VALUE, &action, &wd);
        /* 폐지 서버에 닿지 못한 경우에만 폐지 검사 없이 재시도 */
        if (r == 0 || ((unsigned long)r != 0x80092013UL && (unsigned long)r != 0x80092012UL)) break;
        if (attempt == 0) warn("인증서 폐지 확인 서버에 연결할 수 없어 폐지 검사 없이 서명을 확인합니다.");
    }
    return ok;
}

static BOOL latest_wg_version(char *ver, size_t sz)
{
    char url[256], body[8192], pat[48], *p, *e;
    size_t n;
    snprintf(url, sizeof url, "%slatest.sig", WG_BASE_URL);
    if (!http_text(url, NULL, body, sizeof body, 8000)) return FALSE;
    snprintf(pat, sizeof pat, "wireguard-%s-", wg_arch());
    p = strstr(body, pat);
    if (!p) return FALSE;
    p += strlen(pat);
    e = strstr(p, ".msi");
    if (!e) return FALSE;
    n = (size_t)(e - p);
    if (!n || n >= sz) return FALSE;
    for (size_t i = 0; i < n; i++)
        if (!((p[i] >= '0' && p[i] <= '9') || p[i] == '.')) return FALSE;
    memcpy(ver, p, n);
    ver[n] = 0;
    return TRUE;
}

BOOL install_wireguard(void)
{
    char ver[32], url[256], tmpdir[MAX_PATH], msi[MAX_PATH], signer[256], cmd[2 * MAX_PATH + 64];
    Sink s = { NULL, 0, 0, INVALID_HANDLE_VALUE };
    DWORD code = 1;
    BOOL ok;

    step("WireGuard 설치");
    if (*O.wgver) snprintf(ver, sizeof ver, "%s", O.wgver);
    else if (!latest_wg_version(ver, sizeof ver)) {
        snprintf(ver, sizeof ver, "%s", DEFAULT_WG_VER);
        warn("최신 버전을 조회하지 못해 기본 버전 %s 을 사용합니다.", ver);
    }
    snprintf(url, sizeof url, "%swireguard-%s-%s.msi", WG_BASE_URL, wg_arch(), ver);
    GetTempPathA(sizeof tmpdir, tmpdir);
    snprintf(msi, sizeof msi, "%sassm-wireguard-%s.msi", tmpdir, ver);

    pf("  %s\n", url);
    s.file = CreateFileA(msi, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
    if (s.file == INVALID_HANDLE_VALUE) { say(C_RED, "임시 파일을 만들 수 없습니다: %s\n", msi); return FALSE; }
    ok = http_get(url, NULL, &s, 30000, TRUE);
    CloseHandle(s.file);
    if (!ok) {
        DeleteFileA(msi);
        say(C_RED, "다운로드 실패. 인터넷 연결을 확인하거나 -wg-version 으로 버전을 지정하세요.\n");
        return FALSE;
    }

    pf("  서명 검증 중...\n");
    if (!verify_signature(msi, signer, sizeof signer)) {
        DeleteFileA(msi);
        say(C_RED, "서명 검증 실패. 설치를 중단합니다. (서명자: %s)\n", *signer ? signer : "없음");
        return FALSE;
    }
    pf("  서명자: %s\n", signer);

    pf("  설치 중...\n");
    snprintf(cmd, sizeof cmd, "msiexec.exe /i \"%s\" /qn /norestart", msi);
    ok = run(cmd, NULL, NULL, 0, &code) && (code == 0 || code == 3010);
    DeleteFileA(msi);
    if (!ok || !wg_installed()) { say(C_RED, "WireGuard 설치 실패 (msiexec 코드 %lu)\n", (unsigned long)code); return FALSE; }
    say(C_GREEN, "WireGuard %s 설치 완료\n", ver);
    return TRUE;
}

BOOL ensure_wireguard(void)
{
    if (wg_installed()) return TRUE;
    if (O.no_auto_install) { say(C_RED, "WireGuard 가 설치되어 있지 않습니다. (-no-auto-install)\n"); return FALSE; }
    pf("WireGuard 가 없어 자동으로 설치합니다.\n");
    return install_wireguard();
}
BOOL gen_keypair(KeyPair *k)
{
    char cmd[MAX_PATH + 16], out[256];
    DWORD code = 1;
    snprintf(cmd, sizeof cmd, "\"%s\" genkey", g_wg);
    if (!run(cmd, NULL, out, sizeof out, &code) || code) return FALSE;
    trim(out);
    snprintf(k->priv, sizeof k->priv, "%s", out);
    snprintf(cmd, sizeof cmd, "\"%s\" pubkey", g_wg);
    if (!run(cmd, k->priv, out, sizeof out, &code) || code) return FALSE;
    trim(out);
    snprintf(k->pub, sizeof k->pub, "%s", out);
    return *k->priv && *k->pub;
}
