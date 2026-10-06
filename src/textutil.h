/* textutil.h - 입력 검증과 단순 텍스트 파싱 */
#ifndef ASSM_TEXTUTIL_H
#define ASSM_TEXTUTIL_H
#include "common.h"

void trim(char *s);                 /* 앞뒤 공백/개행 제거 */
BOOL valid_ip(const char *s);
BOOL valid_subnet(const char *s);
BOOL valid_dns(const char *s);
BOOL parse_ports(const char *s, int *arr, int *n);
void ports_str(const int *a, int n, char *out, size_t sz);
BOOL json_val(const char *t, const char *section, const char *key, char *out, size_t sz);
BOOL conf_get(const char *text, const char *key, char *out, size_t sz);

#endif
