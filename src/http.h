/* http.h - WinHTTP */
#ifndef ASSM_HTTP_H
#define ASSM_HTTP_H
#include "common.h"

/* 응답을 메모리(buf/cap) 또는 파일(file)로 받는다 */
typedef struct { char *buf; size_t cap, len; HANDLE file; } Sink;

BOOL http_get(const char *url, const char *hdrs, Sink *s, DWORD tmo, BOOL progress);
BOOL http_text(const char *url, const char *hdrs, char *out, size_t sz, DWORD tmo);
BOOL egress_ip(char *out, size_t sz);

#endif
