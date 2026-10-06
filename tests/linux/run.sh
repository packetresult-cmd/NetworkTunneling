#!/usr/bin/env bash
# Linux 회귀 테스트: 커널/네트워크를 건드리지 않고 vps-setup / gamepc-* 흐름을 검증한다.
#   sudo tests/linux/run.sh path/to/assm-tunnel
# 필요: root, wireguard-tools(wg), gcc.  /etc/assm-tunnel, /etc/wireguard/assm*.conf, /etc/sysctl.d/99-assm-tunnel.conf 를 만들고 지운다.
set -u
BIN=$(readlink -f "${1:?사용법: $0 <assm-tunnel 바이너리>}")
HERE=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d)
LOG=$T/calls.log; : > "$LOG"
IFDIR=$T/ifs; mkdir -p "$IFDIR" "$T/bin"
REAL_WG=$(command -v wg) || { echo "wg 가 필요합니다"; exit 1; }
fail=0
ok()   { echo "  ok   - $1"; }
bad()  { echo "  FAIL - $1"; fail=1; }
check(){ if eval "$2"; then ok "$1"; else bad "$1"; fi; }

cleanup() { rm -rf /etc/assm-tunnel /etc/wireguard/assm.conf /etc/wireguard/assm-gw.conf /etc/sysctl.d/99-assm-tunnel.conf "$T"; }
trap cleanup EXIT
cleanup_state() { rm -rf /etc/assm-tunnel /etc/wireguard/assm.conf /etc/wireguard/assm-gw.conf /etc/sysctl.d/99-assm-tunnel.conf; }
cleanup_state

gcc -shared -fPIC -o "$T/shim.so" "$HERE/ifindex_shim.c" || exit 1

# ---- 가짜 도구들 (호출을 기록만 한다)
mk() { printf '#!/bin/sh\n%s\n' "$2" > "$T/bin/$1"; chmod +x "$T/bin/$1"; }
mk wg-quick  'echo "wg-quick $*" >> "$ASSM_LOG"; case "$1" in up) : > "$ASSM_FAKE_IF_DIR/$2";; down) rm -f "$ASSM_FAKE_IF_DIR/$2";; esac'
mk systemctl 'echo "systemctl $*" >> "$ASSM_LOG"; for a in "$@"; do case "$a" in wg-quick@*) n=${a#wg-quick@};; esac; done
  case "$*" in *restart*) : > "$ASSM_FAKE_IF_DIR/$n";; *disable*) rm -f "$ASSM_FAKE_IF_DIR/$n";; esac'
mk iptables  'echo "iptables $*" >> "$ASSM_LOG"; case "$*" in "-t nat -S POSTROUTING") echo "-A POSTROUTING -s 10.8.0.0/24 -o eth0 -j MASQUERADE";; esac'
mk sysctl    'echo "sysctl $*" >> "$ASSM_LOG"'
mk ip        'echo "default via 10.0.0.1 dev eth0 proto dhcp"'
mk curl      'echo "curl $*" >> "$ASSM_LOG"; echo 203.0.113.5'
mk ufw       'echo "ufw $*" >> "$ASSM_LOG"; case "$1" in status) echo "Status: active";; esac'
mk wg        'if [ "$1" = show ]; then printf "PUBKEY\t%s\n" "$(date +%s)"; else exec '"$REAL_WG"' "$@"; fi'

export ASSM_LOG="$LOG" ASSM_FAKE_IF_DIR="$IFDIR"
run() { PATH="$T/bin:$PATH" LD_PRELOAD="$T/shim.so" "$BIN" "$@" 2>&1; }

echo "== vps-check"
out=$(run vps-check); check "vps-check 통과" '[ $? -eq 0 ] && echo "$out" | grep -q "외부 인터페이스: eth0"'

echo "== vps-setup"
out=$(run vps-setup -public-ip 203.0.113.5 -udp 7777,27015 -tcp 27020); rc=$?
check "종료 코드 0" "[ $rc -eq 0 ]"
check "서버 설정 /etc/wireguard/assm-gw.conf (0600)" '[ "$(stat -c %a /etc/wireguard/assm-gw.conf)" = 600 ]'
check "MASQUERADE PostUp" 'grep -q "PostUp = iptables -t nat -A POSTROUTING -s 10.8.0.0/24 -o eth0 -j MASQUERADE" /etc/wireguard/assm-gw.conf'
check "UDP DNAT 7777" 'grep -q -- "-p udp --dport 7777 -j DNAT --to-destination 10.8.0.2:7777" /etc/wireguard/assm-gw.conf'
check "TCP DNAT 27020" 'grep -q -- "-p tcp --dport 27020 -j DNAT --to-destination 10.8.0.2:27020" /etc/wireguard/assm-gw.conf'
check "PostDown 규칙 대칭" 'grep -q "PostDown = iptables -t nat -D POSTROUTING" /etc/wireguard/assm-gw.conf'
check "설정에 CR 없음" '! grep -q $'"'"'\r'"'"' /etc/wireguard/assm-gw.conf'
check "keys.json (0600)" '[ "$(stat -c %a /etc/assm-tunnel/keys.json)" = 600 ]'
check "client-gamepc.conf Endpoint" 'grep -q "Endpoint = 203.0.113.5:51820" /etc/assm-tunnel/client-gamepc.conf'
check "client-gamepc.conf AllowedIPs /1 두 개" 'grep -q "AllowedIPs = 0.0.0.0/1, 128.0.0.0/1" /etc/assm-tunnel/client-gamepc.conf'
check "sysctl 영구 설정" 'grep -q "net.ipv4.ip_forward = 1" /etc/sysctl.d/99-assm-tunnel.conf'
check "터널 기동 호출" 'grep -Eq "wg-quick up assm-gw|systemctl restart wg-quick@assm-gw" "$LOG"'
check "ufw 51820/udp 허용" 'grep -q "ufw allow 51820/udp" "$LOG"'
check "ufw 27020/tcp 허용" 'grep -q "ufw allow 27020/tcp" "$LOG"'
check "방화벽 기록 4건 (WireGuard + UDP 2 + TCP 1)" '[ "$(wc -l < /etc/assm-tunnel/firewall.rules)" -eq 4 ]'
PRIV1=$(grep -o "PrivateKey = .*" /etc/assm-tunnel/client-gamepc.conf)
run vps-setup -public-ip 203.0.113.5 >/dev/null
check "재실행 시 키 재사용" '[ "$PRIV1" = "$(grep -o "PrivateKey = .*" /etc/assm-tunnel/client-gamepc.conf)" ]'

echo "== vps-status"
out=$(run vps-status); check "상태 출력" 'echo "$out" | grep -q "Running" && echo "$out" | grep -q "NAT (10.8.0.0/24) : 있음"'

cp /etc/assm-tunnel/client-gamepc.conf "$T/client.conf"
sed -i 's/$/\r/' "$T/client.conf"      # Windows 에서 만든 파일(CRLF) 흉내

echo "== vps-uninstall (같은 PC 에 게임 PC 터널이 없을 때)"
out=$(run vps-uninstall -force -purge -disable-routing); rc=$?
check "종료 코드 0" "[ $rc -eq 0 ]"
check "서버 설정 삭제" '[ ! -e /etc/wireguard/assm-gw.conf ]'
check "설정 폴더 삭제(-purge)" '[ ! -e /etc/assm-tunnel ]'
check "sysctl 파일 삭제" '[ ! -e /etc/sysctl.d/99-assm-tunnel.conf ]'
check "ufw 규칙 삭제 호출" 'grep -q "ufw delete allow 51820/udp" "$LOG"'
check "터널 중지 호출" 'grep -Eq "wg-quick down assm-gw|systemctl disable --now wg-quick@assm-gw" "$LOG"'

echo "== gamepc"
out=$(run gamepc-install -config "$T/client.conf" -udp 7777); rc=$?
check "gamepc-install 종료 코드 0" "[ $rc -eq 0 ]"
check "CR 제거됨" '! grep -q $'"'"'\r'"'"' /etc/assm-tunnel/assm.conf'
check "ufw 7777/udp 허용" 'grep -q "ufw allow 7777/udp" "$LOG"'
out=$(run gamepc-up); rc=$?
check "gamepc-up 성공(출구 IP == VPS IP)" '[ $rc -eq 0 ] && echo "$out" | grep -q "성공"'
check "/etc/wireguard/assm.conf (0600)" '[ "$(stat -c %a /etc/wireguard/assm.conf)" = 600 ]'
out=$(run gamepc-status); check "gamepc-status Running" 'echo "$out" | grep -q "Running"'
out=$(run gamepc-down); check "gamepc-down" '[ $? -eq 0 ] && [ ! -e /etc/wireguard/assm.conf ]'
out=$(run gamepc-uninstall -force); check "gamepc-uninstall" '[ $? -eq 0 ] && [ ! -e /etc/assm-tunnel ]'

echo "== 입력 검증"
out=$(run vps-setup -udp abc); check "잘못된 포트 거부" '[ $? -eq 2 ]'
out=$(run vps-setup -ext-iface "eth0;rm"); check "ext-iface 인젝션 거부" '[ $? -eq 2 ]'

[ $fail -eq 0 ] && echo "ALL PASSED" || { echo "SOME FAILED"; exit 1; }
