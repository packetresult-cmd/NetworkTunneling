/* admin.h - 관리자 권한 */
#ifndef ASSM_ADMIN_H
#define ASSM_ADMIN_H
#include "common.h"

BOOL is_admin(void);
BOOL relaunch_elevated(void);   /* runas 로 자기 자신을 다시 실행 */

#endif
