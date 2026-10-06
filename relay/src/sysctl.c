/* sysctl.c — IPv4 포워딩 켜기/끄기. 런타임 + 영구(/etc/sysctl.d). */
#include "relay.h"
#include <stdio.h>
#include <string.h>

#define SYSCTL_FILE "/etc/sysctl.d/99-ark-relay.conf"

int sysctl_enable_forwarding(void) {
    const char *rt[] = { "sysctl", "-w", "net.ipv4.ip_forward=1", NULL };
    run(rt, NULL);
    if (!G.dry_run)
        write_file(SYSCTL_FILE, "# ark-relay\nnet.ipv4.ip_forward=1\n", 0644);
    else
        printf("+ write %s (net.ipv4.ip_forward=1)\n", SYSCTL_FILE);
    return 0;
}

int sysctl_disable_forwarding(void) {
    /* 우리가 만든 영구 파일만 지운다. 다른 서비스가 포워딩을 쓸 수 있으니
     * 런타임 값은 함부로 0 으로 되돌리지 않는다. */
    if (!G.dry_run) {
        const char *argv[] = { "rm", "-f", SYSCTL_FILE, NULL };
        run(argv, NULL);
    } else {
        printf("+ rm -f %s\n", SYSCTL_FILE);
    }
    return 0;
}
