/* win/process.c
 * 자식 프로세스 실행(출력 수집)과 PowerShell 호출 (Windows).
 */
#include "assm.h"

BOOL run(const char *cmd, const char *input, char *out, size_t outsz, DWORD *code)
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE or_, ow, ir, iw;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    char *cl;
    size_t used = 0;
    DWORD got;
    char tmp[1024];

    if (out && outsz) out[0] = 0;
    if (!CreatePipe(&or_, &ow, &sa, 0)) return FALSE;
    if (!CreatePipe(&ir, &iw, &sa, 0)) { CloseHandle(or_); CloseHandle(ow); return FALSE; }
    SetHandleInformation(or_, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(iw, HANDLE_FLAG_INHERIT, 0);

    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = si.hStdError = ow;
    si.hStdInput = ir;

    cl = _strdup(cmd);
    if (!cl) return FALSE;
    if (!CreateProcessA(NULL, cl, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        free(cl);
        CloseHandle(or_); CloseHandle(ow); CloseHandle(ir); CloseHandle(iw);
        return FALSE;
    }
    free(cl);
    CloseHandle(ow);
    CloseHandle(ir);
    if (input) WriteFile(iw, input, (DWORD)strlen(input), &got, NULL);
    CloseHandle(iw);

    while (ReadFile(or_, tmp, sizeof tmp, &got, NULL) && got) {
        if (out && used + got < outsz) { memcpy(out + used, tmp, got); used += got; out[used] = 0; }
    }
    CloseHandle(or_);
    WaitForSingleObject(pi.hProcess, INFINITE);
    if (code) GetExitCodeProcess(pi.hProcess, code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return TRUE;
}

BOOL run_ok(const char *cmd)
{
    DWORD code = 1;
    return run(cmd, NULL, NULL, 0, &code) && code == 0;
}

static BOOL b64(const unsigned char *d, size_t n, char *o)
{
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i, k = 0;
    for (i = 0; i + 2 < n; i += 3) {
        o[k++] = T[d[i] >> 2];
        o[k++] = T[((d[i] & 3) << 4) | (d[i + 1] >> 4)];
        o[k++] = T[((d[i + 1] & 15) << 2) | (d[i + 2] >> 6)];
        o[k++] = T[d[i + 2] & 63];
    }
    if (i < n) {
        o[k++] = T[d[i] >> 2];
        if (i + 1 < n) {
            o[k++] = T[((d[i] & 3) << 4) | (d[i + 1] >> 4)];
            o[k++] = T[(d[i + 1] & 15) << 2];
        } else {
            o[k++] = T[(d[i] & 3) << 4];
            o[k++] = '=';
        }
        o[k++] = '=';
    }
    o[k] = 0;
    return TRUE;
}

/* PowerShell 스크립트를 -EncodedCommand 로 실행(따옴표 문제 회피). 메시지는 ASCII 로 유지할 것. 성공=TRUE */
BOOL ps(const char *script, char *out, size_t outsz)
{
    static char wrapped[16384];
    wchar_t *w;
    char *enc, *cmd, root[MAX_PATH];
    int wl;
    DWORD code = 1;
    BOOL ok;

    snprintf(wrapped, sizeof wrapped,
             "$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue';"
             "try{[Console]::OutputEncoding=(New-Object System.Text.UTF8Encoding($false))}catch{};"
             "try{%s}catch{[Console]::Out.WriteLine($_.Exception.Message);exit 1}", script);
    wl = MultiByteToWideChar(CP_UTF8, 0, wrapped, -1, NULL, 0);
    w = (wchar_t *)malloc((size_t)wl * sizeof(wchar_t));
    enc = (char *)malloc((size_t)wl * 4 + 16);
    cmd = (char *)malloc((size_t)wl * 4 + 600);
    if (!w || !enc || !cmd) { free(w); free(enc); free(cmd); return FALSE; }
    MultiByteToWideChar(CP_UTF8, 0, wrapped, -1, w, wl);
    b64((const unsigned char *)w, (size_t)(wl - 1) * sizeof(wchar_t), enc);

    if (!GetEnvironmentVariableA("SystemRoot", root, sizeof root)) strcpy(root, "C:\\Windows");
    snprintf(cmd, (size_t)wl * 4 + 600,
             "\"%s\\System32\\WindowsPowerShell\\v1.0\\powershell.exe\" -NoProfile -NonInteractive "
             "-ExecutionPolicy Bypass -EncodedCommand %s", root, enc);
    ok = run(cmd, NULL, out, outsz, &code) && code == 0;
    free(w); free(enc); free(cmd);
    return ok;
}

/* 실패 시 PowerShell 출력까지 보여주는 래퍼 */
BOOL ps_step(const char *script, const char *what)
{
    char out[4096];
    if (ps(script, out, sizeof out)) return TRUE;
    trim(out);
    say(C_RED, "실패: %s%s%s\n", what, *out ? " - " : "", out);
    return FALSE;
}
