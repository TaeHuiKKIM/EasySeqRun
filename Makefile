# EasySeqRun (ESR) Makefile
#
#   make            빌드 (./esr)
#   make lab        연습용 디렉터리 lab/ 를 sample/ 로 새로 만듦
#   make run        빌드 후 lab/ 에서 화면 모드 실행
#   make test       자동 테스트 (텍스트 모드, 고정 예시 검증, 실패 경로)
#   make tui-test   tmux로 화면 모드 확인 (tmux 필요)
#   make clean

CC      = gcc
CFLAGS  ?= -O2 -g
WARN    := -std=c11 -Wall -Wextra -Wshadow -Wformat=2 -Wpedantic

# ncursesw 컴파일/링크 옵션은 pkg-config에서 가져오고, 없으면 기본값을 쓴다.
NCURSES_CFLAGS := $(shell pkg-config --cflags ncursesw 2>/dev/null || echo -D_DEFAULT_SOURCE -D_XOPEN_SOURCE=600)
NCURSES_LIBS   := $(shell pkg-config --libs ncursesw 2>/dev/null || echo -lncursesw)

# 데이터 파일 위치를 실행 파일에 넣어 둔다. (-d 옵션으로 바꿀 수 있음)
DATA_DIR := $(CURDIR)/data
CPPFLAGS += $(NCURSES_CFLAGS) -DESR_DATA_DIR='"$(DATA_DIR)"'

SRCS := src/main.c src/util.c src/doc.c src/cmddb.c src/policy.c \
        src/builder.c src/parser.c src/runner.c src/view.c src/ui.c src/cli.c src/pins.c
OBJS := $(SRCS:.c=.o)
HDRS := $(wildcard src/*.h)

HELPERS := tests/bin/esr_exit127 tests/bin/esr_bigboth tests/bin/esr_feature_check tests/bin/esr_runner_live

.PHONY: all clean lab run test tui-test mouse-test feature-test hardening-test user-safety-test helpers

all: esr

esr: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(NCURSES_LIBS)

src/%.o: src/%.c $(HDRS)
	$(CC) $(WARN) $(CFLAGS) $(CPPFLAGS) -c $< -o $@

# 테스트 전용 도우미 프로그램 (기본 허용 목록에는 없음)
helpers: $(HELPERS)

tests/bin/esr_exit127: tests/helpers/exit127.c
	@mkdir -p tests/bin
	$(CC) $(WARN) $(CFLAGS) -o $@ $<

tests/bin/esr_bigboth: tests/helpers/bigboth.c
	@mkdir -p tests/bin
	$(CC) $(WARN) $(CFLAGS) -o $@ $<

lab:
	rm -rf lab
	cp -r sample lab
	@echo "lab/ 를 새로 만들었습니다. cd lab && ../esr 로 실행하세요."

run: esr
	@test -d lab || $(MAKE) --no-print-directory lab
	cd lab && LANG=$${LANG:-C.UTF-8} ../esr

test: esr helpers tests/bin/esr_feature_check
	tests/run_tests.sh
	tests/verify_examples.sh
	tests/bin/esr_feature_check data/commands.txt

tests/bin/esr_feature_check: tests/feature_check.c src/builder.c src/cmddb.c src/util.c src/pins.c $(HDRS)
	@mkdir -p tests/bin
	$(CC) $(WARN) $(CFLAGS) $(CPPFLAGS) -Isrc -o $@ tests/feature_check.c src/builder.c src/cmddb.c src/util.c src/pins.c

feature-test: esr tests/bin/esr_feature_check
	tests/bin/esr_feature_check data/commands.txt
	python3 tests/discovery_check.py

# Audited failure paths, then real-terminal UI regressions (run sequentially).
hardening-test: esr
	python3 tests/hardening_engine.py
	python3 tests/hardening_ui.py

user-safety-test: esr
	python3 tests/user_safety_check.py
	python3 tests/output_guard_check.py

.PHONY: design-test live-search-test live-run-test

live-search-test: esr
	python3 tests/live_search_check.py

live-run-test: tests/bin/esr_runner_live
	tests/bin/esr_runner_live

tests/bin/esr_runner_live: tests/runner_live_check.c src/runner.c src/util.c $(HDRS)
	@mkdir -p tests/bin
	$(CC) $(WARN) $(CFLAGS) $(CPPFLAGS) -Isrc -o $@ tests/runner_live_check.c src/runner.c src/util.c
design-test: esr
	python3 tests/design_check.py

tui-test: esr
	tests/tui_check.sh

# Optional real-terminal mouse integration (tmux and python3)
mouse-test: esr
	python3 tests/mouse_check.py
	python3 tests/gui_check.py
	python3 tests/small_window_check.py
	python3 tests/contextual_help_check.py

clean:
	rm -f esr $(OBJS) $(HELPERS)
	rm -rf tests/out
