/* wireguard.h - WireGuard 설치/키 */
#ifndef ASSM_WIREGUARD_H
#define ASSM_WIREGUARD_H
#include "common.h"

typedef struct { char priv[64], pub[64]; } KeyPair;

BOOL wg_installed(void);
BOOL install_wireguard(void);   /* 공식 MSI 다운로드 + 서명 검증 + 무인 설치 */
BOOL ensure_wireguard(void);    /* 없으면 자동 설치 */
BOOL gen_keypair(KeyPair *k);   /* wg.exe genkey / pubkey */

#endif
