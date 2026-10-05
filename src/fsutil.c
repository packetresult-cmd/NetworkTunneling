/* fsutil.c
 * 파일 읽기/쓰기, 경로 결합, 폴더 삭제, 설정 폴더 보호.
 */
#include "assm.h"

BOOL file_exists(const char *p) { return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES; }

char *read_file(const char *path)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD sz, got;
    char *b;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    sz = GetFileSize(h, NULL);
    if (sz == INVALID_FILE_SIZE || sz > (1u << 20)) { CloseHandle(h); return NULL; }
    b = (char *)malloc(sz + 1);
    if (!b || !ReadFile(h, b, sz, &got, NULL)) { CloseHandle(h); free(b); return NULL; }
    CloseHandle(h);
    b[got] = 0;
    return b;
}

BOOL write_file(const char *path, const char *text)
{
    HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD n;
    BOOL ok;
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    ok = WriteFile(h, text, (DWORD)strlen(text), &n, NULL);
    CloseHandle(h);
    return ok;
}

void join(char *out, size_t sz, const char *a, const char *b)
{
    snprintf(out, sz, "%s\\%s", a, b);
}

/* 설정 폴더만 지운다. 경로 끝이 ASSM-Tunnel 인지 확인 */
void rmtree(const char *dir)
{
    char pat[MAX_PATH], p[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    snprintf(pat, sizeof pat, "%s\\*", dir);
    h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
            join(p, sizeof p, dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveDirectoryA(p); else DeleteFileA(p);
            } else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                rmtree(p);
            } else {
                SetFileAttributesA(p, FILE_ATTRIBUTE_NORMAL);
                DeleteFileA(p);
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryA(dir);
}
void lock_dir(const char *dir)
{
    char cmd[MAX_PATH + 160];
    snprintf(cmd, sizeof cmd, "icacls \"%s\" /inheritance:r /grant:r *S-1-5-32-544:(OI)(CI)F *S-1-5-18:(OI)(CI)F", dir);
    run(cmd, NULL, NULL, 0, NULL);
}

BOOL ensure_workdir(void)
{
    CreateDirectoryA(g_workdir, NULL);
    if (!file_exists(g_workdir)) { say(C_RED, "폴더를 만들 수 없습니다: %s\n", g_workdir); return FALSE; }
    lock_dir(g_workdir);
    return TRUE;
}
