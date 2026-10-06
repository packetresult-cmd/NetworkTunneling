#!/bin/sh
# ark-relay 한 줄 설치 스크립트 (고객 리눅스 VPS용).
#
#   curl -fsSL https://<배포주소>/install.sh | sudo sh
#   또는 레포에서:  sudo ./install.sh
#
# 하는 일: 의존 패키지(wireguard-tools, nftables) 설치 → relay 바이너리 배치 →
#          기본 setup 실행(공인 IP 자동 감지). 게임 PC 등록은 별도(add-peer).
#
# 안전: 이미 있으면 덮어쓰기만 한다(멱등). 비밀번호·키를 외부로 보내지 않는다.
set -eu

BIN_DEST="/usr/local/bin/relay"
RELEASE_BASE="${RELAY_RELEASE_BASE:-}"   # 설정 시 prebuilt 바이너리를 내려받음

need_root() {
  if [ "$(id -u)" -ne 0 ]; then
    echo "root 권한이 필요합니다: sudo sh install.sh" >&2
    exit 1
  fi
}

detect_pm() {
  if command -v apt-get >/dev/null 2>&1; then echo apt; return; fi
  if command -v dnf >/dev/null 2>&1; then echo dnf; return; fi
  if command -v yum >/dev/null 2>&1; then echo yum; return; fi
  if command -v pacman >/dev/null 2>&1; then echo pacman; return; fi
  echo unknown
}

install_deps() {
  pm="$(detect_pm)"
  echo "[1/3] 의존 패키지 설치 ($pm): wireguard-tools nftables"
  case "$pm" in
    apt)    export DEBIAN_FRONTEND=noninteractive
            apt-get update -qq
            apt-get install -y -qq wireguard-tools nftables ca-certificates ;;
    dnf)    dnf install -y -q wireguard-tools nftables ;;
    yum)    yum install -y -q wireguard-tools nftables ;;
    pacman) pacman -Sy --noconfirm wireguard-tools nftables ;;
    *) echo "  알 수 없는 패키지 매니저. wireguard-tools 와 nftables 를 직접 설치하세요." >&2 ;;
  esac
}

place_binary() {
  echo "[2/3] relay 바이너리 설치 → $BIN_DEST"
  arch="$(uname -m)"
  if [ -n "$RELEASE_BASE" ]; then
    case "$arch" in
      x86_64|amd64)  asset="relay-linux-x86_64" ;;
      aarch64|arm64) asset="relay-linux-arm64" ;;
      *) echo "  지원하지 않는 아키텍처: $arch" >&2; exit 1 ;;
    esac
    tmp="$(mktemp)"
    curl -fsSL "$RELEASE_BASE/$asset" -o "$tmp"
    install -m 0755 "$tmp" "$BIN_DEST"
    rm -f "$tmp"
  elif [ -x "./build/relay" ]; then
    install -m 0755 ./build/relay "$BIN_DEST"
  elif command -v make >/dev/null 2>&1 && [ -f ./Makefile ]; then
    echo "  소스에서 빌드합니다 (make static)"
    make static >/dev/null
    install -m 0755 ./build/relay "$BIN_DEST"
  else
    echo "  relay 바이너리를 찾을 수 없습니다. 먼저 'make' 로 빌드하거나 RELAY_RELEASE_BASE 를 지정하세요." >&2
    exit 1
  fi
}

run_setup() {
  echo "[3/3] 기본 구성 (relay setup)"
  # 추가 인자를 그대로 넘긴다: install.sh 뒤에 -public-ip 등을 줄 수 있음
  "$BIN_DEST" setup -y "$@"
  echo
  echo "설치 완료. 다음 단계:"
  echo "  1) 클라우드 보안그룹/방화벽에서 UDP $(/usr/local/bin/relay status --json 2>/dev/null | sed -n 's/.*\"wg_port\":\\([0-9]*\\).*/\\1/p') 와 게임 포트를 여세요."
  echo "  2) 게임 PC 공개키로:  relay add-peer --name gamepc --pubkey <공개키>"
  echo "  3) 점검:  relay status   /   relay check"
}

need_root
install_deps
place_binary
run_setup "$@"
