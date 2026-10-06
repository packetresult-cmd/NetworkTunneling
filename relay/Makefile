# ARK Relay CLI (Linux) — 단일 정적 바이너리
#
#   make            # 네이티브 빌드 -> build/relay
#   make static     # 정적 링크(배포용)
#   make arm64      # aarch64 크로스 (gcc-aarch64-linux-gnu 필요)
#   make test       # --dry-run 자체 점검
#   make clean
#
# 외부 라이브러리 없음. C11 + POSIX 만 사용한다.
# 런타임 의존: wireguard-tools(wg), nftables(nft), iproute2(ip). 설치는 install.sh 가 한다.

CC      ?= cc
CSTD     = -std=c11
WARN     = -Wall -Wextra -Wshadow -Wpointer-arith -Wwrite-strings
OPT     ?= -O2
CFLAGS  += $(CSTD) $(WARN) $(OPT) -D_GNU_SOURCE -Isrc
LDFLAGS +=

BUILD    = build
BIN      = $(BUILD)/relay
SRC      = $(wildcard src/*.c)
OBJ      = $(patsubst src/%.c,$(BUILD)/%.o,$(SRC))

VERSION ?= $(shell cat VERSION 2>/dev/null || echo 0.1.0)
CFLAGS  += -DRELAY_VERSION=\"$(VERSION)\"

.PHONY: all static arm64 test clean install

all: $(BIN)

$(BIN): $(OBJ)
	$(CC) $(OBJ) -o $@ $(LDFLAGS)
	@echo "built $@ ($(VERSION))"

$(BUILD)/%.o: src/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD):
	@mkdir -p $(BUILD)

# 배포용 정적 바이너리 (glibc 정적; musl 툴체인이 있으면 CC=musl-gcc 로 더 작게)
static: LDFLAGS += -static
static: clean $(BIN)
	@strip $(BIN) 2>/dev/null || true
	@echo "static: $(BIN)"

# ARM64 크로스 컴파일 (단일 호출로 정적 바이너리 생성)
arm64:
	@mkdir -p build-arm64
	aarch64-linux-gnu-gcc $(CFLAGS) $(SRC) -o build-arm64/relay -static
	@aarch64-linux-gnu-strip build-arm64/relay 2>/dev/null || true
	@echo "built build-arm64/relay"

test: $(BIN)
	@sh ./selftest.sh

install: $(BIN)
	install -m 0755 $(BIN) $(DESTDIR)/usr/local/bin/relay

clean:
	@rm -rf $(BUILD) build-arm64
