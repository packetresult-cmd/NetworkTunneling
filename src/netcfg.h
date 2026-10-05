/* netcfg.h - IP 포워딩, 방화벽 */
#ifndef ASSM_NETCFG_H
#define ASSM_NETCFG_H
#include "common.h"

BOOL set_ip_forwarding(DWORD v);
BOOL firewall_remove(void);
BOOL firewall_rule(const char *name, const char *proto, const char *ports);
int  fw_count(void);

#endif
