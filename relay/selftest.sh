#!/bin/sh
# selftest.sh — 외부 네트워크/커널을 건드리지 않고 relay 로직을 점검한다.
# wg/ip/nft/systemctl/sysctl 를 스텁으로 가로채고, 격리된 상태 디렉터리에서 실행.
# root 가 아니면 --dry-run 점검만 수행한다.
set -eu

HERE="$(cd "$(dirname "$0")" && pwd)"
BIN="$HERE/build/relay"
[ -x "$BIN" ] || { echo "먼저 'make' 로 빌드하세요: $BIN 없음"; exit 1; }

PASS=0; FAIL=0
ok(){ PASS=$((PASS+1)); echo "  ok   - $1"; }
no(){ FAIL=$((FAIL+1)); echo "  FAIL - $1"; }
have(){ echo "$1" | grep -q "$2"; }

echo "== dry-run 점검 (root 불필요) =="
OUT="$($BIN setup --dry-run --public-ip 203.0.113.9 --wan eth0 --udp 7777,27015 2>/dev/null)"
have "$OUT" 'table ip ark_relay'          && ok "setup nft 테이블 렌더" || no "setup nft 테이블 렌더"
have "$OUT" 'ark-relay.service'            && ok "systemd 유닛 렌더"     || no "systemd 유닛 렌더"
$BIN status  --dry-run >/dev/null 2>&1 || true
rc=0; $BIN badcmd       >/dev/null 2>&1 || rc=$?; [ "$rc" -eq 2 ] && ok "알 수 없는 명령 → exit 2" || no "알 수 없는 명령 exit"
rc=0; $BIN activate NOPE >/dev/null 2>&1 || rc=$?; [ "$rc" -eq 2 ] && ok "잘못된 키 → exit 2" || no "잘못된 키 exit"

if [ "$(id -u)" -ne 0 ]; then
  echo
  echo "root 가 아니라 통합(스텁) 점검은 건너뜁니다. ($PASS 통과, $FAIL 실패)"
  [ "$FAIL" -eq 0 ] || exit 1
  exit 0
fi

echo "== 통합 점검 (스텁 wg/ip/nft/systemctl) =="
D="$(mktemp -d)"
mkdir -p "$D/bin"
cat > "$D/bin/wg" <<'EOF'
#!/bin/sh
case "$1 $2" in
 "genkey ") echo "PRIVxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx=";;
 "pubkey ") cat >/dev/null; echo "PUBxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx=";;
 "show "*) [ "$3" = dump ] && { printf 'A\tB\t51820\toff\n'; printf 'PUBPEER\t(none)\t1.2.3.4:4\t10.8.0.2/32\t1728200000\t10\t20\toff\n'; };;
esac
EOF
cat > "$D/bin/ip" <<'EOF'
#!/bin/sh
case "$*" in *"route get"*) echo "1.1.1.1 dev eth0 src 203.0.113.50 uid 0";; esac
exit 0
EOF
cat > "$D/bin/nft" <<'EOF'
#!/bin/sh
[ "$1" = "-f" ] && { cat >/dev/null; exit 0; }
[ "$1 $2" = "list table" ] && { echo "table ip ark_relay { }"; exit 0; }
[ "$1" = "-j" ] && { echo '{"nftables":[{"counter":{"name":"c_udp_7777","packets":5,"bytes":100}}]}'; exit 0; }
exit 0
EOF
cat > "$D/bin/systemctl" <<'EOF'
#!/bin/sh
[ "$1" = "is-active" ] && { echo active; exit 0; }
exit 0
EOF
cat > "$D/bin/sysctl" <<'EOF'
#!/bin/sh
exit 0
EOF
chmod +x "$D"/bin/*
PATH="$D/bin:$PATH"; export PATH

rm -rf /etc/ark-relay /etc/sysctl.d/99-ark-relay.conf /etc/systemd/system/ark-relay.service

$BIN setup -y --public-ip 203.0.113.9 --udp 7777,27015 >/dev/null 2>&1 && ok "setup 성공" || no "setup 성공"
[ -f /etc/ark-relay/server.key ] && [ "$(stat -c %a /etc/ark-relay/server.key)" = 600 ] && ok "서버 키 0600" || no "서버 키 0600"
$BIN add-peer --name gamepc --pubkey PUBPEERxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx= -y >/dev/null 2>&1 && ok "add-peer 성공" || no "add-peer 성공"
grep -q 'peer.0.wg_ip=10.8.0.2' /etc/ark-relay/relay.conf && ok "피어 IP 10.8.0.2 배정" || no "피어 IP 배정"
$BIN status --json 2>/dev/null | python3 -c 'import sys,json;json.load(sys.stdin)' 2>/dev/null && ok "status 유효 JSON" || no "status 유효 JSON"
cp /etc/ark-relay/relay.conf "$D/c1"; $BIN setup -y >/dev/null 2>&1
diff -q "$D/c1" /etc/ark-relay/relay.conf >/dev/null && ok "재실행 멱등(config 동일)" || no "재실행 멱등"
$BIN uninstall -y --purge >/dev/null 2>&1 && ok "uninstall --purge 성공" || no "uninstall --purge"
[ -d /etc/ark-relay ] && no "purge 후 디렉터리 제거" || ok "purge 후 디렉터리 제거"

rm -rf "$D"
echo
echo "결과: $PASS 통과, $FAIL 실패"
[ "$FAIL" -eq 0 ]
