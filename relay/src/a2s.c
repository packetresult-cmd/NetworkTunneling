/* a2s.c — Source 서버 쿼리(A2S_INFO). relay check 에서 게임 서버가 응답하는지 본다.
 * 외부 라이브러리 없이 UDP 소켓으로 직접 구현. 챌린지(0x41) 재시도 포함. */
#include "relay.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>

static int send_query(int fd, const unsigned char *challenge, int clen) {
    unsigned char pkt[64];
    int n = 0;
    pkt[n++]=0xFF; pkt[n++]=0xFF; pkt[n++]=0xFF; pkt[n++]=0xFF;
    pkt[n++]='T';
    const char *payload = "Source Engine Query";
    memcpy(pkt + n, payload, strlen(payload) + 1); /* 널 포함 */
    n += (int)strlen(payload) + 1;
    if (challenge && clen == 4) { memcpy(pkt + n, challenge, 4); n += 4; }
    return (int)send(fd, pkt, (size_t)n, 0);
}

int a2s_info(const char *host, int port, int timeout_ms, char *name_out, size_t name_n) {
    if (name_out && name_n) name_out[0] = '\0';
    /* 대상은 항상 숫자 IPv4(피어 터널/공인 IP)뿐이라 DNS/NSS 가 필요 없다.
     * inet_pton 으로 직접 처리 → 정적 바이너리가 완전히 자립한다. */
    struct sockaddr_in sa = {0};
    sa.sin_family = AF_INET;
    sa.sin_port = htons((unsigned short)port);
    if (inet_pton(AF_INET, host, &sa.sin_addr) != 1) return -1;

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    struct timeval tv = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0) { close(fd); return -1; }

    unsigned char buf[2048];
    for (int attempt = 0; attempt < 2; attempt++) {
        unsigned char challenge[4]; bool have_ch = false;
        /* 이전 응답이 챌린지였으면 재전송 시 challenge 사용 */
        if (attempt == 1) { /* challenge 는 아래에서 채움 */ }
        send_query(fd, have_ch ? challenge : NULL, have_ch ? 4 : 0);
        ssize_t r = recv(fd, buf, sizeof buf, 0);
        if (r < 5) { close(fd); return -1; }
        unsigned char type = buf[4];
        if (type == 0x41 && r >= 9) {
            /* 챌린지 응답: 바이트 5..8 을 붙여 재전송 */
            send_query(fd, buf + 5, 4);
            r = recv(fd, buf, sizeof buf, 0);
            if (r < 5) { close(fd); return -1; }
            type = buf[4];
        }
        if (type == 0x49) {
            /* A2S_INFO 응답: [header][protocol][name\0]... name 추출 */
            if (name_out && name_n && r > 6) {
                const char *nm = (const char *)(buf + 6);
                size_t max = (size_t)r - 6;
                size_t k = 0;
                while (k < max && k < name_n - 1 && nm[k]) { name_out[k] = nm[k]; k++; }
                name_out[k] = '\0';
            }
            close(fd);
            return 0;
        }
    }
    close(fd);
    return -1;
}
