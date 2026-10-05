/* process.h - 외부 프로세스/PowerShell 실행 */
#ifndef ASSM_PROCESS_H
#define ASSM_PROCESS_H
#include "common.h"

/* cmd 실행, stdout+stderr 를 out 에 수집. 실행 자체의 성공 여부 반환 */
BOOL run(const char *cmd, const char *input, char *out, size_t outsz, DWORD *code);
/* PowerShell 스크립트 실행(-EncodedCommand). 성공(종료코드 0)=TRUE. 메시지는 ASCII 로 유지할 것 */
BOOL ps(const char *script, char *out, size_t outsz);
/* ps() + 실패 시 이유를 화면에 출력 */
BOOL ps_step(const char *script, const char *what);

#endif
