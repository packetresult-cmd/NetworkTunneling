/* service.h - WireGuard 터널 서비스/어댑터 */
#ifndef ASSM_SERVICE_H
#define ASSM_SERVICE_H
#include "common.h"

BOOL svc_state(const char *tunnel, DWORD *state);  /* 서비스 WireGuardTunnel$<tunnel> 존재 여부 */
const char *state_name(DWORD s);
BOOL tunnel_remove(const char *name);
BOOL tunnel_install(const char *conf);
BOOL adapter_exists(const char *name);
long handshake_age(const char *tunnel);            /* 초, 없으면 -1 */

#endif
