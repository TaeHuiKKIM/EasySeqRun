#!/usr/bin/env bash
#
# tui_check.sh - tmux 안에서 화면 모드(ncursesw)를 키 입력으로 조작하며 확인
#
# 확인하는 것: 한글 검색/출력, 화면 이동, 구성 분석, 실행, 확인 창 취소,
# 연결 원리 화면, 여러 번 실행한 뒤 자식/fd 정리, 작은 터미널 안내,
# 종료 후 터미널 설정 복원(stty -g 비교), SIGTERM으로 끝낼 때의 복원.
#
# 한계: tmux send-keys 로 "완성된 UTF-8 글자"를 보낸다. 실제 한글 입력기(IME)의
# 조합 과정은 시험하지 못한다. 글자 색, 글꼴은 확인하지 않는다.

set -u
cd "$(dirname "$0")/.."
ROOT=$PWD
if ! command -v tmux >/dev/null; then
    echo "SKIP  tmux가 없어 화면 테스트를 하지 못했습니다 (sudo apt install tmux)"
    exit 0
fi

PASS=0 FAIL=0
pass() { echo "PASS  $1"; PASS=$((PASS + 1)); }
fail() { echo "FAIL  $1"; [ -n "${2:-}" ] && echo "      -> $2"; FAIL=$((FAIL + 1)); }

WORK=$(mktemp -d)
cp -r sample/. "$WORK/"
S="esr_tui_$$"
cleanup() { tmux kill-session -t "$S" 2>/dev/null; rm -rf "$WORK"; }
trap cleanup EXIT

screen_text() { tmux capture-pane -p -t "$S"; }
keys()        { tmux send-keys -t "$S" "$@"; sleep 0.4; }
text()        { tmux send-keys -t "$S" -l "$1"; sleep 0.4; }
# 화면에 문구가 나타날 때까지 최대 5초 기다린다
wait_for() {
    for _ in $(seq 1 25); do
        screen_text | grep -qF -- "$1" && return 0
        sleep 0.2
    done
    return 1
}
check() {   # 이름, 문구...
    local name=$1; shift
    for p in "$@"; do
        if ! wait_for "$p"; then
            fail "$name" "화면에 '$p' 없음"
            screen_text | sed 's/^/      | /' | head -40
            return
        fi
    done
    pass "$name"
}
esr_pid()  { pgrep -P "$(tmux display-message -p -t "$S" "#{pane_pid}")" -x esr | head -1; }
fd_count() { ls "/proc/$1/fd" | wc -l; }

start_session() {   # $1 = 끝난 뒤 남길 파일 접두사
    tmux new-session -d -s "$S" -x 100 -y 30 \
        "cd '$WORK' && export LC_ALL=C.UTF-8; stty -g > $1_before; '$ROOT/esr'; echo \$? > $1_exit; stty -g > $1_after; sleep 60"
}

echo "== 화면 모드 (tmux 100x30) =="
start_session normal
check "T1 시작 화면" "검색어>" "명령 찾기" "예: 줄 수"
check "T1b 검색어 아래 구분선의 기호 사용법 안내" "기호 사용법 F5"

text "복사"; keys Enter
check "T2 한글 검색어 입력과 결과" "cp -v fruits.txt backup.txt" "함께 알아볼 명령" "원본은 그대로 남음"
keys Down
check "T3 아래 키로 선택 이동 -> 미리 보기 mv" "mv -v memo.txt memo_old.txt"
keys Up
check "T4 결과 화면에서 바로 실행 준비, 설명은 버튼으로" "실행 준비" "설명 보기" "옵션 선택"
keys o
check "T4b o -> 설명 보기 팝업" " 명령 설명 " "명령어 cp" "[고정 예시]" "파일 변경 전 확인 필요"
keys Escape
if screen_text | grep -qF ' 명령 설명 '; then fail "T4c Esc로 설명 팝업 닫기"; else pass "T4c Esc로 설명 팝업 닫기"; fi
keys Enter
check "T5 결과에서 Enter -> 설명 화면 없이 구성/실행 입력창으로" "명령> cp -v fruits.txt backup.txt" "파일 변경 전 확인"
keys Enter
check "T6 파일을 바꾸는 명령은 확인 창" "실행할까요?" "[y] 실행"
keys n
check "T6b n -> 취소" "실행을 취소했습니다"
[ ! -e "$WORK/backup.txt" ] && pass "T6c 취소 후 backup.txt 가 생기지 않음" || fail "T6c"

keys e; keys C-u; text "cat input.txt | wc -l"; keys Enter
check "T7 분석: 실행 가능" "실행하기" "파이프"
keys Enter
check "T8 실행: 결과와 종료 상태" "[실행 결과]" "실행을 마쳤습니다"
keys o; keys Home
screen_text | grep -q "명령: cat input.txt | wc -l" && pass "T8b 위로 스크롤하면 구성 설명" || fail "T8b"
keys End
check "T8c 출력 6" "      6"

PID=$(esr_pid)
FD1=$(fd_count "$PID")
for _ in 1 2 3 4 5; do keys x; done
sleep 0.5
FD2=$(fd_count "$PID")
CH=$(ps -o pid= --ppid "$PID" | wc -l)
[ "$FD1" == "$FD2" ] && [ "$CH" -eq 0 ] && pass "T9 5번 더 실행 후 ESR의 fd($FD1->$FD2), 남은 자식 $CH개" \
    || fail "T9 정리" "fd $FD1->$FD2, 자식 $CH"

keys 3; keys Home
check "T10 간단 흐름: 한 줄에 파일, 두 명령, 실제 출력" "input.txt" "cat" "파이프" "wc -l" "6줄"
screen_text | grep -qE 'input[.]txt.*cat.*wc -l.*6줄' && pass "T10s 파일에서 결과까지 가로로 배치" || fail "T10s 가로 그림"
screen_text | grep -qF '│ ───▶ │' && pass "T10u 상자와 화살표 양쪽 여백" || fail "T10u 연결 그림 간격"
cp "$WORK/input.txt" "$WORK/input.before"
printf 'CHANGED_AFTER_RUN\n' > "$WORK/input.txt"
keys Home
check "T10t 원본 변경과 무관한 실행 기록" "6줄"
if screen_text | grep -qF -e 'CHANGED_AFTER_RUN' -e '표시 시점' -e '동시 실행과 EOF'; then fail "T10t 간단 화면에 현재 파일이나 긴 설명 노출"; fi
mv "$WORK/input.before" "$WORK/input.txt"
keys d
check "T10a 상세 흐름: fork, execvp, dup2, 종료 상태" "fork()" "자식 1: cat input.txt" "execvp()" "dup2" "종료 코드 0 (성공)"
keys End
check "T10b 상세 흐름: 보조 정보 PID, fd" "읽기 끝 fd" "cat PID:" "wc PID:"
if screen_text | grep -qF -e '[일반 원리]' -e '[핵심 실행 순서]'; then fail "T10c 중복 원리 표 제거"; else pass "T10c 중복 원리 표 제거"; fi
tmux resize-window -t "$S" -x 80 -y 24; sleep 0.6; keys Home
check "T10d 80x24 상세: 가로 그림 유지" "input.txt" "cat" "wc -l" "6줄"
keys d; keys Home
check "T10e 80x24 간단 보기로 전환" "6줄"
if screen_text | grep -qF -e 'fork()' -e 'execvp()'; then fail "T10e 상세 정보 숨김"; fi
tmux resize-window -t "$S" -x 140 -y 40; sleep 0.6
check "T10f 넓은 창: 실제 결과 유지" "input.txt" "wc -l" "6줄"
tmux resize-window -t "$S" -x 100 -y 30; sleep 0.6

keys 2; keys e; keys C-u; text "grep 바나나 korean.txt"; keys Enter; keys Enter; keys End
check "T11 한글 인자 실행과 한글 출력" "      바나나"

keys e; keys C-u; text "ls *.txt | sort | head"; keys Enter
check "T12 지원하지 않는 구문은 실행 판정 불가" "실행 판정: 불가" "와일드카드" "파이프는 1개까지만"

keys e; keys C-u; text "seq 1 100000"; keys Enter; keys Enter
check "T13 긴 출력: 스크롤 안내" "아래에 더 있음: PgDn"
keys End
check "T13b 긴 출력: 잘림 안내" "[출력 일부만 표시]"

# 기획안 테스트: 기존 파일이 있을 때 확인 창이 뜨고, 취소하면 파일이 그대로인지
cp "$WORK/memo.txt" "$WORK/memo.orig"
keys e; keys C-u; text "sort fruits.txt > memo.txt"; keys Enter
check "T20 > 분석: 실행 가능, 확인 필요" "파일 변경 전 확인"
keys Enter
check "T20b 기존 파일이 있으면 확인 창에 현재 상태와 덮어쓰기 경고" "> memo.txt" "있음 (파일, 7바이트)" "기존 내용을 모두 지우고"
keys n
check "T20c n 으로 취소" "실행을 취소했습니다"
cmp -s "$WORK/memo.txt" "$WORK/memo.orig" && pass "T20d 취소 후 memo.txt 내용 그대로" || fail "T20d memo.txt 가 바뀜"
keys Enter
wait_for "실행할까요?" || fail "T20e 확인 창 다시 열기"
keys y
check "T20e y 로 실행: 출력은 파일로" "출력은 파일로 갔으므로 화면에는 보이지 않습니다" "실행 후 memo.txt: 있음 (파일, 20바이트)"
[ "$(cat "$WORK/memo.txt")" == "$(cd "$WORK" && sort fruits.txt)" ] && pass "T20f memo.txt 가 sort 결과로 바뀜" || fail "T20f"
keys 3
check "T20g 연결 원리: 마지막에 파일" "memo.txt"
keys 2; keys e; keys C-u; text "wc -l < input.txt"; keys Enter; keys Enter; keys o; keys End
check "T21 < 실행 (확인 창 없이)" "input.txt 파일 (< 리다이렉션)" "      6"

tmux resize-window -t "$S" -x 60 -y 20; sleep 0.6
check "T14 작은 터미널: 최소 크기 안내 (충돌 없음)" "터미널이 작습니다" "최소 80x24"
tmux resize-window -t "$S" -x 100 -y 30; sleep 0.6
check "T14b 다시 키우면 기존 실행 화면 유지" "명령> wc -l < input.txt"

keys F5
check "T22 F5 -> 파이프와 리다이렉션 사용법" " 파이프와 리다이렉션 사용법 " "예시> cat fruits.txt | sort" "명령창에 넣기"
keys Down; keys Enter
check "T22b 예시를 고르고 Enter -> 명령창에 넣고 분석만" "명령> cat input.txt | wc -l" "실행하기"
keys 1; keys o
check "T23 찾기 결과에서 설명 팝업 다시 열기" " 명령 설명 " "명령어 cp"
keys r
check "T23b 설명 팝업에서 r -> 실행 준비" "명령> cp -v fruits.txt backup.txt"

keys "?"
check "T15 도움말" " 도움말 ─" "마우스로 버튼을 누르거나 키보드 단축키를 사용하세요." "화면별 안내 켜기" "닫기"
keys Escape; sleep 0.3
keys q
check "T16a 종료 확인" "프로그램을 종료할까요?"
keys y
for _ in $(seq 1 25); do [ -e "$WORK/normal_exit" ] && break; sleep 0.2; done
if [ -e "$WORK/normal_exit" ]; then
    [ "$(cat "$WORK/normal_exit")" == "0" ] && pass "T16 q로 정상 종료 (종료 코드 0)" || fail "T16" "종료 코드 $(cat "$WORK/normal_exit")"
    cmp -s "$WORK/normal_before" "$WORK/normal_after" && pass "T17 종료 후 터미널 설정 복원 (stty -g 같음)" \
        || fail "T17 터미널 설정이 다름"
else
    fail "T16 q로 종료되지 않음"
fi
tmux kill-session -t "$S" 2>/dev/null

echo "== SIGTERM으로 끝낼 때 =="
start_session term
wait_for "검색어>" || fail "T18 시작"
kill -TERM "$(esr_pid)"
for _ in $(seq 1 25); do [ -e "$WORK/term_exit" ] && break; sleep 0.2; done
if [ -e "$WORK/term_exit" ]; then
    cmp -s "$WORK/term_before" "$WORK/term_after" && pass "T18 SIGTERM 후 터미널 설정 복원" || fail "T18 설정 다름"
else
    fail "T18 SIGTERM 후 끝나지 않음"
fi
tmux kill-session -t "$S" 2>/dev/null

echo "== 실행 중에 SIGTERM을 받을 때 =="
# 실행 중 SIGTERM을 받아도 두 자식과 터미널을 즉시 정리한다.
tmux new-session -d -s "$S" -x 100 -y 30 \
    "cd '$WORK' && export LC_ALL=C.UTF-8; stty -g > busy_before; '$ROOT/esr' -t 3; echo \$? > busy_exit; stty -g > busy_after; sleep 60"
wait_for "검색어>" || fail "T19 시작"
keys Tab; text "seq 1 999999999 | wc -l"; keys Enter
wait_for "실행하기" || fail "T19 분석"
PID=$(esr_pid)
tmux send-keys -t "$S" Enter; sleep 1
CH_RUNNING=$(ps -o pid= --ppid "$PID" | wc -l)
kill -TERM "$PID"
T0=$(date +%s)
for _ in $(seq 1 50); do [ -e "$WORK/busy_exit" ] && break; sleep 0.2; done
T1=$(date +%s)
LEFT=$(pgrep -f "^seq 1 999999999" | wc -l)
if [ -e "$WORK/busy_exit" ] && cmp -s "$WORK/busy_before" "$WORK/busy_after" && [ "$LEFT" -eq 0 ]; then
    pass "T19 실행 중(자식 ${CH_RUNNING}개) SIGTERM -> 실행 중지 후 종료($((T1 - T0))초 뒤), 터미널 복원, 남은 seq 없음"
else
    fail "T19" "exit 파일 $( [ -e "$WORK/busy_exit" ] && echo 있음 || echo 없음), 남은 seq $LEFT"
fi
tmux kill-session -t "$S" 2>/dev/null

echo
echo "화면 테스트: PASS $PASS, FAIL $FAIL"
[ "$FAIL" -eq 0 ]
