#!/usr/bin/env bash
#
# run_tests.sh - EasySeqRun 자동 테스트 (텍스트 모드)
#
# 화면 모드(ncurses)는 여기서 다루지 않는다 -> tests/tui_check.sh
# 모든 테스트는 임시 디렉터리에 sample/ 을 복사해서 그 안에서 실행하고,
# 끝나면 임시 디렉터리를 지운다. 각 명령에는 시간 제한(timeout)을 둔다.
#
# 결과: PASS / FAIL / SKIP 줄과 마지막 요약. 하나라도 FAIL이면 종료 코드 1.

set -u
cd "$(dirname "$0")/.."
ROOT=$PWD
ESR="$ROOT/esr"
TEST_ALLOW="$ROOT/tests/allow_test.txt"
export LC_ALL=C.UTF-8
T=20                      # 명령 하나의 시간 제한(초)

PASS=0 FAIL=0 SKIP=0
pass() { echo "PASS  $1"; PASS=$((PASS + 1)); }
fail() { echo "FAIL  $1"; [ -n "${2:-}" ] && echo "      -> $2"; FAIL=$((FAIL + 1)); }
skip() { echo "SKIP  $1 ($2)"; SKIP=$((SKIP + 1)); }

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
cp -r sample/. "$WORK/"
cd "$WORK"

# ESR 실행 도우미. 결과는 $OUT(출력), $RC(종료 코드)에 넣는다.
run_esr()      { OUT=$(timeout $T "$ESR" "$@" 2>&1); RC=$?; }
# 테스트용 허용 목록과 도우미 프로그램 경로를 쓰는 버전
run_esr_test() { OUT=$(PATH="$ROOT/tests/bin:$PATH" timeout $T "$ESR" -a "$TEST_ALLOW" "$@" 2>&1); RC=$?; }

# "re:"로 시작하면 정규식(grep -E), 아니면 글자 그대로 찾는다.
has() {
    case $1 in
        re:*) grep -qE -- "${1#re:}" <<<"$OUT" ;;
        *)    grep -qF -- "$1" <<<"$OUT" ;;
    esac
}
# 이름, 기대 종료 코드, 출력에 있어야 할 문구들...
expect() {
    local name=$1 rc=$2; shift 2
    if [ "$RC" -ne "$rc" ]; then fail "$name" "종료 코드 $RC (기대 $rc)"; return; fi
    for p in "$@"; do
        if ! has "$p"; then fail "$name" "출력에 '$p' 없음"; return; fi
    done
    pass "$name"
}

echo "== A. 빌드 =="
WARN_COUNT=$(make -C "$ROOT" -B esr 2>&1 | grep -c -i "warning")
[ "$WARN_COUNT" -eq 0 ] && pass "A1 make -B: 컴파일 경고 0개" || fail "A1 컴파일 경고" "$WARN_COUNT개"

echo "== B. 데이터 =="
run_esr --check
expect "B1 데이터 읽기" 0 "명령어 16개" "키워드 23개" "실행 허용 16개"
run_esr -a "$TEST_ALLOW" --check
expect "B2 허용 목록의 rm, vim 은 코드에서 막아 무시" 0 "무시한 명령: rm, vim"
# 화면 정렬을 깨뜨릴 수 있는 폭이 애매한 기호가 데이터와 화면 문구에 없는지
AMBIG='[·→←↑↓─│┌┐└┘▶▼▲◀—–※…①②③“”‘’■□●○★]'
ambiguous=$(grep -nP "$AMBIG" "$ROOT/data/commands.txt" "$ROOT"/src/*.c | grep -vE "/src/view[.]c:[0-9]+:.*flow_glyph\(" || true)
if [ -n "$ambiguous" ]; then
    fail "B3 폭이 애매한 기호 없음" "$(printf '%s\n' "$ambiguous" | head -3)"
else
    pass "B3 폭이 애매한 기호 없음 (data, src)"
fi
LC_ALL=C timeout $T "$ESR" --check >/dev/null 2>&1; RC=$?
OUT=$(LC_ALL=C timeout $T "$ESR" --check 2>&1)
expect "B4 UTF-8이 아닌 로케일은 거부" 1 "UTF-8 로케일이 아닙니다"

echo "== C. 한글 키워드 검색 =="
run_esr --search 복사
expect "C1 복사 -> cp 직접, mv 함께" 0 "cp -v fruits.txt backup.txt" "직접 관련" "원본은 그대로 남음" \
       "mv -v memo.txt memo_old.txt" "함께 알아볼 명령" "원본이 옮겨져 사라짐, 복사 아님"
run_esr --search "줄수"
expect "C2 공백 무시: 줄수 -> wc -l" 0 "wc -l input.txt" "cat input.txt | wc -l" "함께 쓰는 예"
run_esr --search 고양이
expect "C3 등록 안 된 키워드: 결과 없음 + 키워드 목록" 2 "검색 결과가 없습니다" "등록된 키워드"
run_esr --search grep
expect "C4 명령어 이름으로 검색" 0 "명령어 이름"
run_esr --search "파일을 복사하고 싶어요"
expect "C5 문장은 이해하지 않음 (결과 없음)" 2 "검색 결과가 없습니다"
run_esr --search 검색
expect "C6 검색 키워드: grep + find 미등록 안내" 0 "grep -n apple input.txt" "find 는 이 초안에 등록되어 있지 않습니다"

echo "== D. 설명과 구성 분석 =="
run_esr --show wc
expect "D1 wc 설명 + 고정 예시 구분" 0 "줄바꿈 문자(\\n)의 개수" "[고정 예시]" "이번에 실행한 결과가 아닙니다" \
       "3 fruits.txt" "마지막 줄 끝에 줄바꿈이 없으면 2"
printf 'banana\napple\ncarrot' > nonl.txt   # 마지막 줄에 줄바꿈 없음
OUT=$(timeout $T "$ESR" --run "wc -l nonl.txt" --raw)
[ "$OUT" == "2 nonl.txt" ] && pass "D1b 예시 참고 문구 확인: 마지막 줄바꿈이 없으면 wc -l 은 2" || fail "D1b" "$OUT"
run_esr --run "cat nonl.txt"
expect "D1c 출력 끝에 줄바꿈이 없음을 표시" 0 "(마지막 줄 끝에 줄바꿈 없음)"
run_esr --show cp
expect "D2 설명 화면에 실행 허용 여부 따로 표시" 0 "실행 허용" "실행 전에 확인을 받음"
run_esr --explain "ls -ial"
expect "D3 ls -ial -> -i, -a, -l" 0 "-ial" "묶인 옵션" "inode 번호" "숨김 항목" "긴 형식"
run_esr --explain "sort -n numbers.txt | head -n 3"
expect "D4 같은 -n, 명령마다 다른 뜻" 0 "숫자 크기 순서" "지정한 줄 수만큼" "-n 옵션의 값(줄수)"
run_esr --explain "ls -Z"
expect "D5 미등록 옵션은 추측 안 함" 2 "[등록 안 됨]" "man ls" "등록되지 않은 옵션이 있어 실행하지 않습니다"
run_esr --explain "foo bar"
expect "D6 미등록 명령" 2 "설명 데이터에 없는 명령어" "실행 허용 목록에 없는 명령"
run_esr --explain "ls -ial > output.txt"
expect "D7 > 설명 + 실행 가능(확인 필요) 판정" 0 "> output.txt" "덮어씁니다" "실행 전 확인 필요" "모든 부분을 설명했습니다"
[ ! -e output.txt ] && pass "D7b --explain 은 output.txt 를 만들지 않음" || fail "D7b output.txt 가 생김"
run_esr --explain "wc -l < input.txt"
expect "D8 < 설명 + 확인 없이 실행 가능" 0 "< input.txt" "표준 입력(0번)을 input.txt 파일에서 읽습니다" "파일 변경 없음"
run_esr --explain "uniq -u dup.txt"
expect "D12 같은 -u, sort 와 다른 뜻 (uniq)" 0 "이웃한 같은 줄이 없는 줄만" "sort -u 의 중복 제거와 뜻이 다름"
run_esr --explain "cut -d , -f 1 scores.txt"
expect "D13 cut 값 옵션 두 개" 0 "-d 옵션의 값(구분문자)" "-f 옵션의 값(칸번호)"
run_esr --show touch
expect "D14 출력 없는 고정 예시" 0 "(출력 없음)" "실행 전에 확인을 받음"
run_esr --search 이어쓰기
expect "D15 리다이렉션 키워드 검색" 0 "echo 추가한줄 >> memo.txt" "기존 내용은 그대로"
run_esr_test --explain "yes"
expect "D9 설명 데이터 없음 + 실행 허용 (두 정책이 별개)" 0 "설명 데이터에 없는 명령어" "실행할 수 있습니다"
run_esr --explain "grep -c an fruits.txt"
expect "D10 인자 역할 (grep 패턴/파일)" 0 "인자(패턴)" "인자(파일)"
run_esr --explain "cp a.txt b.txt dir"
expect "D11 인자 역할 (cp 원본/대상)" 0 "인자(원본)" "인자(대상)" "실행 전 확인 필요"

echo "== E. 지원하지 않는 입력 거부 (실행 전 전체 검사) =="
# 형식: 입력 @@ 출력에 있어야 할 문구
while read -r line; do
    input=${line%% @@ *}
    want=${line#* @@ }
    [ -z "$input" ] && continue
    run_esr --run "$input"
    if [ "$RC" -eq 2 ] && has "$want" && has "이 명령은 실행할 수 없습니다"; then
        pass "E 거부: $input"
    else
        fail "E 거부: $input" "rc=$RC, '$want' 확인 필요"
    fi
done <<'EOF'
cat 'input.txt' @@ 따옴표
cat "input.txt" @@ 따옴표
cat in\put.txt @@ 이스케이프
ls *.txt @@ 와일드카드
ls ?.txt @@ 와일드카드
ls [ab].txt @@ 와일드카드
cat $HOME @@ 환경변수 치환
cat `ls` @@ 역따옴표
cat $(ls) @@ 명령 치환
ls ~ @@ 홈 디렉터리
ls {a,b} @@ 중괄호
ls #x @@ 주석
ls !x @@ 기록 확장
ls ; ls @@ ; (명령 이어 실행)
ls && ls @@ && 연산자
ls || ls @@ || 연산자
ls & @@ & (백그라운드 실행)
ls | sort | head @@ 파이프는 1개까지만
ls > a.txt > b.txt @@ 한 번만 쓸 수 있습니다
cat < input.txt < fruits.txt @@ < 는 한 번만
ls > a.txt | wc -l @@ 마지막 명령에만
ls | wc -l < input.txt @@ 첫 번째 명령에만
sort fruits.txt > fruits.txt @@ 같은 파일입니다
cat fruits.txt >> fruits.txt @@ 같은 파일입니다
sort < fruits.txt > fruits.txt @@ 같은 파일입니다
ls > . @@ 디렉터리에는 출력할 수 없습니다
ls > /dev/zero @@ 일반 파일이 아니라
ls > @@ 뒤에 파일 이름이 없습니다
cat < @@ 뒤에 파일 이름이 없습니다
ls > *.txt @@ 와일드카드
uniq dup.txt out.txt @@ 파일 인자를 하나만
pwd x @@ 인자를 받지 않습니다
tail -f input.txt @@ 등록되지 않은 옵션
ls 2> err.txt @@ 이 형식의 리다이렉션은 지원하지 않습니다
ls |&  wc @@ 연산자는 지원하지 않습니다
vim input.txt @@ 대화형 프로그램
less input.txt @@ 대화형 프로그램
top @@ 대화형 프로그램
rm input.txt @@ 삭제 명령
find . -name x @@ 우회
sh -c ls @@ 셸은
/bin/ls @@ 경로(/)로 지정한
./esr @@ 경로(/)로 지정한
python3 @@ 실행 허용 목록에 없는
ls | @@ 연산자의 앞이나 뒤에 명령이 없습니다
| wc @@ 연산자의 앞이나 뒤에 명령이 없습니다
head -n @@ 값이 필요한 옵션에 값이 없습니다
ls --color @@ 등록되지 않은 옵션
EOF
# 부작용이 없어야 하는 거부
run_esr --run "mkdir -v e_semi ; ls"
[ "$RC" -eq 2 ] && [ ! -e e_semi ] && pass "E2 ; 가 섞이면 앞부분(mkdir)도 실행하지 않음" || fail "E2 mkdir ; ls"
run_esr --run "ls > e_out.txt"
[ "$RC" -eq 3 ] && [ ! -e e_out.txt ] && pass "E3 확인(--yes) 없이는 > 가 파일을 만들지 않음" || fail "E3 > 파일" "rc=$RC"
cp fruits.txt fruits.bak
run_esr --run "sort fruits.txt > fruits.txt" --yes
[ "$RC" -eq 2 ] && cmp -s fruits.txt fruits.bak && pass "E3b sort fruits.txt > fruits.txt 는 --yes 여도 실행 안 함, 내용 그대로" || fail "E3b"
run_esr --run "uniq dup.txt out.txt" --yes
[ "$RC" -eq 2 ] && [ ! -e out.txt ] && pass "E3c uniq 두 번째 인자(출력 파일)를 만들지 않음" || fail "E3c"
run_esr_test --run "rm input.txt"
[ "$RC" -eq 2 ] && [ -e input.txt ] && pass "E4 허용 목록에 rm이 있어도 실행 안 함" || fail "E4 rm"
run_esr --run ""
expect "E5 빈 입력" 2 "명령을 입력하세요"
LONG=$(printf 'a%.0s' $(seq 1 257))
run_esr --run "ls $LONG"
expect "E6 입력 길이 257바이트 초과" 2 "입력이 너무 깁니다"
OK256="ls $(printf 'a%.0s' $(seq 1 253))"   # 정확히 256바이트
run_esr --explain "$OK256"
[ ${#OK256} -eq 256 ] && ! has "너무 깁니다" && pass "E7 256바이트는 허용 (경계값)" || fail "E7 256바이트"
run_esr --run "ls a b c d e f g h i j k l m n o p"
expect "E8 단어 17개 초과" 2 "단어는 최대 16개"
run_esr --explain $'\xff\xfe ls'
expect "E9 잘못된 UTF-8" 2 "UTF-8이 아닌 글자"
run_esr --explain $'ls\x01'
expect "E10 제어 문자" 2 "제어 문자"

echo "== F. 실행 엔진 =="
# F1: 일반 터미널(bash) 결과와 바이트 단위 비교
while read -r cmd; do
    [ -z "$cmd" ] && continue
    want=$(bash -c "$cmd" 2>/dev/null; echo "rc=$?")
    got=$(timeout $T "$ESR" --run "$cmd" --raw 2>/dev/null; echo "rc=0")
    # bash 쪽 종료 코드가 0인 명령만 넣었으므로 rc=0 끼리 비교
    if [ "$want" == "$got" ]; then pass "F1 bash와 같은 출력: $cmd"; else fail "F1 bash와 다른 출력: $cmd"; fi
done <<'EOF'
ls
ls -l
ls -a
ls -i
cat input.txt
cat -n fruits.txt
cat -E fruits.txt
wc input.txt
wc -m korean.txt
grep -n an fruits.txt
grep 바나나 korean.txt
sort fruits.txt
sort -n numbers.txt
sort -rn numbers.txt
head -n 3 input.txt
head -c 5 input.txt
head -1 input.txt
seq 1 20000
cat input.txt | wc -l
sort -n numbers.txt | head -n 3
cat korean.txt | sort
pwd
echo 안녕 리눅스
echo -n 끝
tail -n 2 fruits.txt
tail -n +2 numbers.txt
tail -c 4 fruits.txt
uniq dup.txt
uniq -c dup.txt
uniq -d dup.txt
sort dup.txt | uniq
sort dup.txt | uniq -c
cut -d , -f 2 scores.txt
cut -d , -f 1,2 scores.txt
cut -c 1-3 input.txt
wc -l < input.txt
cat < korean.txt
sort -n < numbers.txt | head -n 3
grep -c a < fruits.txt
EOF
# F1b: 실패하는 경우를 포함해 마지막 명령의 종료 코드도 bash와 비교
for cmd in "cat < nofile.txt" "grep zzz < fruits.txt" "cat nofile.txt | wc -l"; do
    want=$(bash -c "$cmd" >/dev/null 2>&1; echo $?)
    OUT=$(timeout $T "$ESR" --run "$cmd" 2>&1)
    last=$(sed -n "/종료 상태 (waitpid로 확인)/,/안내/p" <<<"$OUT" | grep -E "종료 코드|실행 실패" | tail -n 1)
    if grep -qE "종료 코드 $want([^0-9]|$)" <<<"$last"; then pass "F1b bash와 같은 마지막 종료 코드($want): $cmd"
    else fail "F1b 종료 코드: $cmd" "bash=$want, ESR: $last"; fi
done

run_esr --run "cat input.txt | wc -l"
expect "F2 cat input.txt | wc -l = 6, 두 자식 모두 종료 코드 0" 0 "      6" \
       "re:cat input.txt +종료 코드 0 \(성공\)" "re:wc -l +종료 코드 0 \(성공\)"
[ "$(grep -c '종료 코드 0' <<<"$OUT")" -ge 2 ] && pass "F2b 종료 상태 2개 확인" || fail "F2b"

run_esr --run "cat nofile.txt | wc -l"
expect "F3 없는 파일: 원래 오류 + 각자 종료 상태 + 안내" 0 \
       "cat: nofile.txt: No such file or directory" "종료 코드 1 (0이 아님" "종료 코드 0 (성공)" \
       "nofile.txt 을(를) 찾을 수 없습니다" "앞 명령이 파이프로 보낸 내용만 받습니다"
BASH_CODES=$(bash -c 'cat nofile.txt 2>/dev/null | wc -l >/dev/null; echo "${PIPESTATUS[*]}"')
[ "$BASH_CODES" == "1 0" ] && has "      0" && pass "F3b bash PIPESTATUS(1 0)와 같은 결과" || fail "F3b" "$BASH_CODES"

run_esr --run "ls nofile"
expect "F3c ls 오류 문구에서 파일 이름 추출" 0 "nofile 을(를) 찾을 수 없습니다" "종료 코드 2"

run_esr --run "grep zzz fruits.txt"
expect "F4 grep 종료 코드 1의 뜻 (오류 아님)" 0 "종료 코드 1 (선택된 줄이 하나도 없습니다. (오류가 아님))"

START=$(date +%s)
run_esr --run "seq 1 100000"
END=$(date +%s)
expect "F5 큰 출력(seq 1 100000)에서 멈추지 않음" 0 "전체 588895바이트, 줄바꿈 100000개" "출력 일부만 표시"
echo "      (걸린 시간 약 $((END - START))초)"
OUT=$(timeout $T "$ESR" --run "seq 1 100000 | wc -l" --raw); RC=$?
[ "$RC" -eq 0 ] && [ "$OUT" == "100000" ] && pass "F5b seq 1 100000 | wc -l = 100000" || fail "F5b" "$OUT"

run_esr_test --run "esr_bigboth"
expect "F6 표준 오류를 먼저 200000바이트 써도 교착 없음 (poll)" 0 \
       "[일부만 표시] 전체 200000바이트" "re:esr_bigboth +종료 코드 0 \(성공\)"
OUT=$(PATH="$ROOT/tests/bin:$PATH" timeout $T "$ESR" -a "$TEST_ALLOW" --run "esr_bigboth | wc -c" --raw); RC=$?
[ "$RC" -eq 0 ] && [ "$OUT" == "200000" ] && pass "F6b esr_bigboth | wc -c = 200000" || fail "F6b" "rc=$RC out=$OUT"

START=$(date +%s)
run_esr_test --run "yes | head -1"
END=$(date +%s)
if [ "$RC" -eq 0 ] && has "re:head -1 +종료 코드 0 \\(성공\\)" && [ $((END - START)) -lt 5 ]; then
    if has "시그널 13(SIGPIPE)로 종료"; then
        pass "F7 yes | head -1: head 0, yes는 SIGPIPE (정상적인 파이프 동작으로 안내)"
        has "정상적으로 생길 수 있습니다" || fail "F7b SIGPIPE 안내 문구"
    else
        pass "F7 yes | head -1: 종료됨 (yes가 SIGPIPE가 아닌 방식으로 끝남)"
    fi
else
    fail "F7 yes | head -1" "rc=$RC"
fi
run_esr --run "seq 1 1000000 | head -n 1"
expect "F7c seq 1 1000000 | head -n 1 (기본 허용 목록)" 0 "      1" "re:head -n 1 +종료 코드 0 \(성공\)"

START=$(date +%s)
run_esr_test -t 2 --run "yes"
END=$(date +%s)
expect "F8 시간 제한: yes 단독 -> SIGKILL 후 회수" 0 "시간 제한(2초)을 넘어 SIGKILL로 강제 종료" \
       "회수하지 않은 자식: 없음"
[ $((END - START)) -lt 6 ] && pass "F8b 2초 제한이 실제로 지켜짐 ($((END - START))초)" || fail "F8b" "$((END - START))초"
run_esr -t 2 --run "seq 1 999999999 | wc -l"
expect "F8c 시간 제한: 파이프의 두 자식 모두 강제 종료 후 회수" 0 "re:seq 1 999999999 +ESR이 시간 제한" \
       "re:wc -l +ESR이 시간 제한" "회수하지 않은 자식: 없음"

run_esr_test --run "esr_no_such_cmd"
expect "F9 exec 실패를 실제로 확인 (보고 통로)" 0 "실행 실패: 자식이 execvp 단계의 실패를 보고함 (No such file or directory)" \
       "프로그램을 찾을 수 없습니다"
run_esr_test --run "esr_exit127"
expect "F9b 명령 자체가 127로 끝난 경우와 구별" 0 "종료 코드 127" "exec는 성공했고 명령 자체가 127로 끝났습니다" \
       "오류 보고 없이 통로가 닫힘"
run_esr_test --run "esr_no_such_cmd | wc -l"
expect "F9c 앞 명령 exec 실패여도 뒤 명령은 실행 (bash와 같음)" 0 "      0" "re:wc -l +종료 코드 0 \(성공\)"

for cmd in "cat input.txt | wc -l" "cat nofile.txt | wc -l" "ls" "grep zzz fruits.txt"; do
    run_esr --run "$cmd" --repeat 200
    line=$(grep "\[정리 확인\]" <<<"$OUT")
    before=$(sed -E 's/.*실행 전 ([0-9]+)개.*/\1/' <<<"$line")
    after=$(sed -E 's/.*실행 후 ([0-9]+)개.*/\1/' <<<"$line")
    if [ "$RC" -eq 0 ] && [ "$before" == "$after" ] && has "회수하지 않은 자식: 없음"; then
        pass "F10 200회 반복 후 fd($before->$after)와 자식 정리: $cmd"
    else
        fail "F10 반복 실행: $cmd" "$line"
    fi
done
run_esr_test --run "esr_no_such_cmd | wc -l" --repeat 100
has "회수하지 않은 자식: 없음" && pass "F10b exec 실패 100회 반복 후 정리" || fail "F10b"

OUT=$(timeout $T "$ESR" --run "ls /proc/self/fd" --raw | tr '\n' ' ')
[ "$OUT" == "0 1 2 3 " ] && pass "F11 자식이 물려받은 fd는 0,1,2 뿐 (3은 ls가 연 디렉터리)" || fail "F11" "$OUT"
OUT=$(timeout $T "$ESR" --run "ls -l /proc/self/fd/0" --raw)
grep -q "/dev/null" <<<"$OUT" && pass "F11b 첫 명령의 표준 입력은 /dev/null" || fail "F11b" "$OUT"
OUT=$(timeout $T "$ESR" --run "seq 3 | ls -l /proc/self/fd/0" --raw)
grep -q "pipe:" <<<"$OUT" && pass "F11c 둘째 명령의 표준 입력은 파이프" || fail "F11c" "$OUT"

run_esr --run "cp fruits.txt copy1.txt"
expect "F12 cp는 확인 없이 실행하지 않음" 3 "실행할까요?" "copy1.txt" "없음" "보안 장치가 아닙니다"
[ ! -e copy1.txt ] && pass "F12b 확인 전에는 파일이 생기지 않음" || fail "F12b"
run_esr --run "cp fruits.txt copy1.txt" --yes
[ "$RC" -eq 0 ] && cmp -s fruits.txt copy1.txt && pass "F12c --yes 확인 후 복사됨" || fail "F12c"
run_esr --run "cp fruits.txt copy1.txt"
expect "F12d 대상이 이미 있으면 현재 상태를 보여 줌" 3 "있음 (파일, 20바이트)"
run_esr --run "mv copy1.txt moved.txt" --yes
[ ! -e copy1.txt ] && [ -e moved.txt ] && pass "F12e mv 실행" || fail "F12e"
run_esr --run "mkdir -v newdir" --yes
expect "F12f mkdir 실행" 0 "mkdir: created directory 'newdir'"
run_esr --run "mkdir newdir" --yes
expect "F12g mkdir 이미 있음 -> 안내" 0 "File exists" "같은 이름이 이미 있습니다"
run_esr --run "cp newdir x" --yes
expect "F12h 디렉터리 복사에 -r 필요 안내" 0 "디렉터리를 복사하려면 -r 옵션이 필요합니다"

run_esr --run "wc -l"
expect "F13 파일 인자 없으면 /dev/null을 읽는다고 안내" 0 "표준 입력은 /dev/null(빈 입력)" "      0"
OUT=$(timeout 5 "$ESR" --run "cat" --raw); RC=$?
[ "$RC" -eq 0 ] && [ -z "$OUT" ] && pass "F13b 인자 없는 cat 이 입력을 기다리지 않고 끝남" || fail "F13b" "rc=$RC"

run_esr --run "cat -E fruits.txt"
expect "F14 고정 예시 아님 표시" 0 "[실행 결과]" "고정 예시 아님"

echo "== H. 리다이렉션 실행 (<, >, >>) =="
# 결과 파일은 같은 작업을 bash로 한 결과와 비교한다
run_esr --run "sort fruits.txt > h_sorted.txt"
[ "$RC" -eq 3 ] && [ ! -e h_sorted.txt ] && has "새 파일을 만들고" && pass "H1 > : 확인 창, 확인 전에는 파일 없음" || fail "H1" "rc=$RC"
run_esr --run "sort fruits.txt > h_sorted.txt" --yes
bash -c "sort fruits.txt > h_bash.txt"
[ "$RC" -eq 0 ] && cmp -s h_sorted.txt h_bash.txt && has "출력은 파일로 갔으므로 화면에는 보이지 않습니다" \
    && pass "H1b > 실행: 파일 내용이 bash 결과와 같음, 화면에는 출력 안 함" || fail "H1b"
run_esr --run "echo 새내용 > h_sorted.txt"
expect "H2 > 대상이 있으면 현재 크기와 덮어쓰기 경고" 3 "있음 (파일, 20바이트)" "기존 내용을 모두 지우고"
cmp -s h_sorted.txt h_bash.txt && pass "H2b 확인하지 않으면(--yes 없음) 기존 파일 그대로" || fail "H2b"
run_esr --run "echo 새내용 > h_sorted.txt" --yes
[ "$(cat h_sorted.txt)" == "새내용" ] && pass "H2c --yes 후 덮어씀" || fail "H2c" "$(cat h_sorted.txt)"
cp memo.txt h_memo.txt; cp memo.txt h_memo_bash.txt
for w in 하나 둘; do
    timeout $T "$ESR" --run "echo $w >> h_memo.txt" --yes >/dev/null 2>&1
    bash -c "echo $w >> h_memo_bash.txt"
done
cmp -s h_memo.txt h_memo_bash.txt && [ "$(wc -l < h_memo.txt)" -eq 3 ] && pass "H3 >> 두 번: 기존 내용 + 두 줄 (bash와 같음)" || fail "H3"
run_esr --run "echo 셋 >> h_memo.txt"
expect "H3b >> 확인 창: 덧붙이기 안내" 3 "기존 내용은 그대로 두고, 끝에 출력을 덧붙입니다"
run_esr --run "echo 처음 >> h_new.txt" --yes
[ "$(cat h_new.txt)" == "처음" ] && pass "H3c >> 대상이 없으면 새로 만듦" || fail "H3c"
run_esr --run "sort -n < numbers.txt | head -n 3 > h_top.txt" --yes
bash -c "sort -n < numbers.txt | head -n 3 > h_top_bash.txt"
[ "$RC" -eq 0 ] && cmp -s h_top.txt h_top_bash.txt && has "numbers.txt 파일 (< 리다이렉션)" \
    && pass "H4 < 와 > 와 파이프를 함께: bash와 같은 파일" || fail "H4"
run_esr --run "cat input.txt | wc -l > h_count.txt" --yes
[ "$(cat h_count.txt)" == "6" ] && pass "H5 cat input.txt | wc -l > h_count.txt = 6" || fail "H5"
run_esr --run "cat < nofile.txt"
expect "H6 < 파일이 없음: 자식이 open 실패 보고, 종료 코드 1, 안내" 0 \
       "자식이 입력 파일 열기(< 의 open) 단계의 실패를 보고함 (No such file or directory)" "종료 코드 1" \
       "< 의 입력 파일 nofile.txt 을(를) 찾을 수 없습니다"
run_esr --run "ls > nodir/x.txt" --yes
expect "H7 > 경로의 디렉터리가 없음: open 실패 보고" 0 "출력 파일 열기(> 또는 >> 의 open) 단계의 실패" \
       "출력 파일을 열지 못해 아무것도 쓰지 않았습니다" "경로 중간의 디렉터리가 있는지"
run_esr --run "cat < nofile.txt | wc -l"
expect "H7b 앞 명령의 < 가 실패해도 뒤 명령은 실행 (bash와 같음)" 0 "      0" "re:wc -l +종료 코드 0 \(성공\)"
ln -s fruits.txt h_link.txt
run_esr --run "ls > h_link.txt" --yes
[ "$RC" -eq 2 ] && has "심볼릭 링크에는 출력하지 않습니다" && cmp -s fruits.txt fruits.bak \
    && pass "H8 심볼릭 링크 대상 거부, 원본 그대로" || fail "H8"
rm -f h_link.txt
OUT=$(timeout $T "$ESR" --run "ls -l /proc/self/fd/0" --raw; timeout $T "$ESR" --run "ls -l /proc/self/fd/0 < input.txt" --raw)
grep -q "/dev/null" <<<"$OUT" && grep -q "input.txt" <<<"$OUT" && pass "H9 < 를 쓰면 자식의 0번이 /dev/null 대신 그 파일" || fail "H9" "$OUT"
run_esr --run "ls /proc/self/fd > h_fds.txt" --yes
[ "$(tr '\n' ' ' < h_fds.txt)" == "0 1 2 3 " ] && pass "H9b > 를 써도 자식에 남는 fd는 0,1,2 뿐 (직접 연 fd를 닫음)" || fail "H9b" "$(cat h_fds.txt)"
run_esr --run "ls -l /proc/self/fd/1 > h_fd1.txt" --yes
grep -q "h_fd1.txt" h_fd1.txt && pass "H9c > 를 쓰면 자식의 1번이 그 파일" || fail "H9c"
run_esr --run "ls > /dev/null" --yes
expect "H10 > /dev/null 은 허용" 0 "출력을 버립니다" "출력은 /dev/null 로 가서 버려졌습니다"
run_esr --run "echo x >> h_rep.txt" --yes --repeat 100
line=$(grep "\[정리 확인\]" <<<"$OUT")
before=$(sed -E 's/.*실행 전 ([0-9]+)개.*/\1/' <<<"$line"); after=$(sed -E 's/.*실행 후 ([0-9]+)개.*/\1/' <<<"$line")
[ "$(wc -l < h_rep.txt)" -eq 100 ] && [ "$before" == "$after" ] && has "회수하지 않은 자식: 없음" \
    && pass "H11 >> 100회 반복: 100줄, fd($before->$after), 자식 정리" || fail "H11" "$line"
run_esr --run "cat < nofile.txt" --repeat 100
has "회수하지 않은 자식: 없음" && has "실행 전 3개, 실행 후 3개" && pass "H11b < 실패 100회 반복 후 정리" || fail "H11b"
run_esr_test -t 1 --run "yes > /dev/null" --yes
expect "H12 > 로 보내는 끝나지 않는 명령도 시간 제한 후 회수" 0 "ESR이 시간 제한(1초)을 넘어 SIGKILL로 강제 종료" "회수하지 않은 자식: 없음"
run_esr --run "touch h_touch.txt"
[ "$RC" -eq 3 ] && [ ! -e h_touch.txt ] && pass "H13 touch 는 확인 없이 실행 안 함" || fail "H13"
run_esr --run "touch h_touch.txt" --yes
[ -e h_touch.txt ] && [ ! -s h_touch.txt ] && pass "H13b --yes 후 0바이트 파일 생성" || fail "H13b"
run_esr --run "cp fruits.txt h_cp.txt > h_cp_log.txt"
expect "H14 cp 와 > 둘 다 확인 창에 표시" 3 "cp fruits.txt h_cp.txt" "> h_cp_log.txt"
for n in 8 10 11 12 13; do
    OUT=$( (ulimit -n $n; timeout $T "$ESR" --run "sort < numbers.txt > h_ul.txt" --yes) 2>&1 ); RC=$?
    line=$(grep "\[정리 확인\]" <<<"$OUT")
    before=$(sed -E 's/.*실행 전 ([0-9]+)개.*/\1/' <<<"$line"); after=$(sed -E 's/.*실행 후 ([0-9]+)개.*/\1/' <<<"$line")
    what=$(grep -oE "pipe\(\) 실패 \([^)]*\)|파일 열기\([^)]*\) 단계의 실패를 보고함 \([^)]*\)|종료 코드 0 \(성공\)" <<<"$OUT" | sort -u | tr '\n' ',')
    if { [ "$RC" -eq 0 ] || [ "$RC" -eq 4 ]; } && [ "$before" == "$after" ] && grep -q "회수하지 않은 자식: 없음" <<<"$line"; then
        pass "H15 ulimit -n $n + 리다이렉션: 멈춤/누수 없음 [$what]"
    else
        fail "H15 ulimit -n $n" "rc=$RC $line"
    fi
done

echo "== G. 실패 경로 (자원 제한으로 pipe/fork 실패 만들기) =="
seen=""
for n in 4 5 6 7 8 9 10 11 12 13 14 16; do
    OUT=$( (ulimit -n $n; timeout $T "$ESR" --run "cat input.txt | wc -l") 2>&1 ); RC=$?
    line=$(grep "\[정리 확인\]" <<<"$OUT")
    if [ "$RC" -ne 0 ] && [ "$RC" -ne 4 ]; then
        fail "G1 ulimit -n $n" "rc=$RC $(head -2 <<<"$OUT")"
        continue
    fi
    if ! grep -q "회수하지 않은 자식: 없음" <<<"$line"; then
        fail "G1 ulimit -n $n: 자식 정리" "$line"; continue
    fi
    before=$(sed -E 's/.*실행 전 ([0-9]+)개.*/\1/' <<<"$line")
    after=$(sed -E 's/.*실행 후 ([0-9]+)개.*/\1/' <<<"$line")
    if [ "$before" != "$after" ]; then fail "G1 ulimit -n $n: fd" "$line"; continue; fi
    what=$(grep -oE "pipe\(\) 실패 \([^)]*\)|/dev/null 열기 단계의 실패|SIGKILL로 강제 종료|종료 코드 0 \(성공\)" <<<"$OUT" | sort -u | tr '\n' ',')
    pass "G1 ulimit -n $n: rc=$RC, 멈춤/누수 없음 [$what]"
    seen="$seen $what"
done
for w in "결과 수집 통로" "오류 통로" "명령 연결 파이프" "exec 보고 통로"; do
    grep -q "$w" <<<"$seen" && pass "G1b '$w' pipe() 실패 경로를 실제로 지남" || skip "G1b '$w' pipe() 실패" "이 fd 제한 값들에서는 생기지 않음"
done

if [ "$(id -u)" -eq 0 ] && command -v setpriv >/dev/null && command -v prlimit >/dev/null; then
    # nobody 사용자로 바꿔 프로세스 수를 제한하면 fork()가 실패한다.
    NB=$(mktemp -d); chmod 755 "$NB"; cp -r "$ROOT/esr" "$ROOT/data" "$NB/"; cp "$WORK/input.txt" "$NB/"
    chmod -R a+rX "$NB"
    for np in 1 2; do
        OUT=$(cd "$NB" && timeout $T prlimit --nproc=$np setpriv --reuid=65534 --regid=65534 --clear-groups \
              ./esr -d "$NB/data" --run "cat input.txt | wc -l" 2>&1); RC=$?
        if [ "$RC" -eq 4 ] && grep -q "fork() 실패" <<<"$OUT" && grep -q "회수하지 않은 자식: 없음" <<<"$OUT"; then
            extra=""
            grep -q "ESR이 정리를 위해 SIGKILL로 강제 종료" <<<"$OUT" && extra=" (첫 자식은 SIGKILL 후 회수)"
            pass "G2 프로세스 수 제한 $np: fork 실패 보고, 자식 정리$extra"
        else
            fail "G2 nproc=$np" "rc=$RC $(grep -aE 'fork|정리' <<<"$OUT" | head -3)"
        fi
    done
    rm -rf "$NB"
else
    skip "G2 fork 실패" "root 권한과 setpriv/prlimit 필요"
fi

echo
echo "결과: PASS $PASS, FAIL $FAIL, SKIP $SKIP"
[ "$FAIL" -eq 0 ]
