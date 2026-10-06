/* relay.h — ARK Relay CLI 공통 선언
 *
 * 리눅스 중계 VPS에서 WireGuard + nftables(DNAT/SNAT)로 ARK 게임 포트만
 * 집 게임 PC로 넘겨 주는 도구. "부분 터널": 게임 PC의 일반 트래픽은 집 회선으로
 * 나가고, 공개 포트로 들어온 게임 트래픽만 터널을 통해 오간다.
 *
 * 설계 원칙
 *   - nftables 규칙은 config의 순수 함수다. 모든 변경은 config를 갱신한 뒤
 *     apply()로 "전체 재적용"한다 → 항상 멱등(S-04).
 *   - 비밀번호/SSH 키/WireGuard 개인키는 라이선스 서버로 보내지 않는다(L-02).
 *   - 종료 코드: 0 성공, 1 실패, 2 인자 오류. 모든 명령이 --json 을 지원한다.
 */
#ifndef RELAY_H
#define RELAY_H

#include <stddef.h>
#include <stdbool.h>

#ifndef RELAY_VERSION
#define RELAY_VERSION "0.0.0"
#endif

/* 종료 코드 (기존 Windows 도구와 동일) */
#define EX_OK   0
#define EX_FAIL 1
#define EX_ARGS 2

/* 기본값 — 기존 assm-tunnel 과 일치시킨다 */
#define DEF_WG_IFACE   "ark0"
#define DEF_WG_PORT    51820
#define DEF_SUBNET     "10.8.0.0/24"
#define DEF_SERVER_IP  "10.8.0.1"
#define DEF_FIRST_PEER 2            /* 10.8.0.2 부터 */
#define DEF_MTU        1420
#define DEF_DNS        "1.1.1.1"
#define DEF_UDP_PORTS  "7777,7778,27015"
#define DEF_TCP_PORTS  ""
#define DEF_QUERY_PORT 27015
#define NFT_TABLE      "ark_relay"
#define SERVICE_NAME   "ark-relay"

/* 상태 디렉터리 (루트 전용, 0700) */
#define ETC_DIR        "/etc/ark-relay"
#define CONF_PATH      ETC_DIR "/relay.conf"
#define KEY_PRIV       ETC_DIR "/server.key"
#define KEY_PUB        ETC_DIR "/server.pub"
#define PEERS_DIR      ETC_DIR "/peers"
#define TOKEN_PATH     ETC_DIR "/token.json"

#define MAX_PORTS 32
#define MAX_PEERS 16

/* ---- 전역 실행 옵션 ---- */
typedef struct {
    bool json;      /* --json: 기계가 읽는 출력 */
    bool dry_run;   /* --dry-run: 특권 명령을 실행하지 않고 보여만 준다 */
    bool yes;       /* --yes/-y: 확인 질문 생략 */
    bool quiet;     /* --quiet */
    int  verbose;   /* -v */
} g_opts_t;

extern g_opts_t G;

/* ---- 포트 목록 ---- */
typedef struct {
    int udp[MAX_PORTS]; int n_udp;
    int tcp[MAX_PORTS]; int n_tcp;
} ports_t;

/* ---- 피어(게임 PC) ---- */
typedef struct {
    char   name[64];
    char   pubkey[64];     /* base64 WireGuard 공개키 */
    char   wg_ip[48];      /* 터널 주소 예 10.8.0.2 */
    ports_t ports;         /* 이 피어로 DNAT 할 공개 포트. 비면 config 기본 포트 */
} peer_t;

/* ---- config ---- */
typedef struct {
    char  wan_iface[32];   /* 공개 인터넷 쪽 NIC. 비면 기본 라우트에서 자동 탐지 */
    char  public_ip[48];   /* 중계 VPS 공인 IP */
    int   wg_port;
    char  wg_iface[32];
    char  subnet[48];
    char  server_ip[48];
    int   mtu;
    char  dns[64];
    ports_t ports;         /* 기본 공개 포트 집합 */
    peer_t peers[MAX_PEERS];
    int   n_peers;
    int   next_host;       /* 다음 피어에 줄 10.8.0.<next_host> */
    bool  has_server_keys;
} config_t;

/* ---- args.c : 인자/플래그 파서 ---- */
/* -name value / --name=value / --name value / -flag 모두 허용 */
const char *arg_str(int argc, char **argv, const char *name, const char *dflt);
int         arg_int(int argc, char **argv, const char *name, int dflt);
bool        arg_flag(int argc, char **argv, const char *name);
void        parse_global_opts(int argc, char **argv);
const char *positional(int argc, char **argv, int idx); /* 명령 뒤 위치 인자 */

/* ---- jout.c : 아주 작은 JSON 출력기 ---- */
typedef struct jout jout;
jout *jout_begin(void);               /* 최상위 객체 시작 */
void  jout_kv_str(jout *, const char *k, const char *v);
void  jout_kv_int(jout *, const char *k, long v);
void  jout_kv_bool(jout *, const char *k, bool v);
void  jout_kv_raw(jout *, const char *k, const char *raw_json); /* 이미 JSON 인 값 */
void  jout_arr_begin(jout *, const char *k);
void  jout_arr_obj_begin(jout *);
void  jout_arr_obj_end(jout *);
void  jout_arr_end(jout *);
char *jout_finish(jout *);            /* malloc 된 문자열 반환, 호출자가 free */

/* ---- log.c : journald 친화 로깅(stderr) ---- */
void log_info(const char *fmt, ...);
void log_warn(const char *fmt, ...);
void log_err (const char *fmt, ...);
void log_dbg (const char *fmt, ...);

/* ---- util.c ---- */
/* argv 배열로 직접 exec(쉘 미사용). out!=NULL 이면 stdout 을 캡처(호출자 free).
 * 반환: 자식 종료 코드. dry_run 이면 명령을 출력하고 0 반환. */
int  run(const char *const argv[], char **out);
int  run_in(const char *const argv[], const char *stdin_data, char **out); /* stdin 공급 */
bool have_cmd(const char *name);          /* PATH 에 명령이 있는가 */
bool is_root(void);
bool file_exists(const char *path);
int  write_file(const char *path, const char *data, int mode);
char *read_file(const char *path);        /* malloc, 실패시 NULL */
int  mkdir_p(const char *path, int mode);
char *trim(char *s);
int  split_ports(const char *csv, int *out, int max);  /* "7777,27015" -> 배열 */
char *ports_join(const int *arr, int n);  /* 배열 -> "7777,27015" (malloc) */
bool detect_wan_iface(char *buf, size_t n);  /* 기본 라우트의 NIC */
bool detect_public_ip(char *buf, size_t n);  /* 공인 IP 추정 */
bool confirm(const char *question);        /* --yes 면 무조건 true */

/* ---- config.c ---- */
void config_defaults(config_t *c);
int  config_load(config_t *c);     /* 없으면 기본값으로 둠, 반환 0=로드됨 -1=신규 */
int  config_save(const config_t *c);
peer_t *config_find_peer(config_t *c, const char *name);
peer_t *config_add_peer(config_t *c, const char *name); /* wg_ip 자동 배정 */

/* ---- wg.c ---- */
int  wg_ensure_keys(config_t *c, bool regenerate);  /* 서버 키 생성/적재 */
char *wg_server_pubkey(void);                       /* KEY_PUB 내용(malloc) */
char *wg_genkey(char **pub_out);                    /* 새 키쌍 생성(테스트/피어용) */
int  wg_iface_up(const config_t *c);                /* ip link + addr + wg set */
int  wg_iface_down(const config_t *c);
int  wg_sync_peers(const config_t *c);              /* wg set peer ... */
char *wg_dump_json(const config_t *c);              /* 핸드셰이크/전송량 (malloc) */
char *wg_client_config(const config_t *c, const peer_t *p, const char *client_priv);

/* ---- nft.c ---- */
char *nft_render(const config_t *c);  /* config → 완전한 nft 테이블 문서(malloc) */
int  nft_apply(const config_t *c);    /* 테이블 삭제 후 재생성(멱등) */
int  nft_clear(void);                 /* 우리 테이블만 제거 */
char *nft_counters_json(const config_t *c); /* 포트별 패킷/바이트(malloc) */

/* ---- sysctl.c ---- */
int  sysctl_enable_forwarding(void);  /* net.ipv4.ip_forward=1 (영구) */
int  sysctl_disable_forwarding(void); /* 우리가 켰던 것만 되돌림 */

/* ---- service.c (systemd) ---- */
int  service_install(void);   /* ark-relay.service 설치 + enable */
int  service_remove(void);
char *service_status_json(void);

/* ---- a2s.c : Source 쿼리(A2S_INFO) ---- */
/* host:port 로 A2S_INFO 를 보내 응답 여부/서버명을 확인. 반환 0=응답 */
int  a2s_info(const char *host, int port, int timeout_ms, char *name_out, size_t n);

/* ---- 명령 구현 (cmd_*.c) ---- */
int cmd_setup(int argc, char **argv);
int cmd_add_peer(int argc, char **argv);
int cmd_status(int argc, char **argv);
int cmd_check(int argc, char **argv);
int cmd_license(int argc, char **argv, const char *which); /* activate/update */
int cmd_uninstall(int argc, char **argv);
int cmd_internal_up(int argc, char **argv);   /* systemd ExecStart */
int cmd_internal_down(int argc, char **argv); /* systemd ExecStop */

/* 공통: config 로부터 전체 재적용(인터페이스+nft+sysctl). 멱등. */
int relay_apply(const config_t *c);
int relay_teardown(const config_t *c);

#endif /* RELAY_H */
