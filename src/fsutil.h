/* fsutil.h - 파일/폴더 유틸 */
#ifndef ASSM_FSUTIL_H
#define ASSM_FSUTIL_H
#include "common.h"

BOOL file_exists(const char *p);
char *read_file(const char *path);                 /* free() 필요. 실패 시 NULL */
BOOL write_file(const char *path, const char *text);
void join(char *out, size_t sz, const char *a, const char *b);
void rmtree(const char *dir);
void lock_dir(const char *dir);                    /* Administrators/SYSTEM 만 접근 */
BOOL ensure_workdir(void);

#endif
