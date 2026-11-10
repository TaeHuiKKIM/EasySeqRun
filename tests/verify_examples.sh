#!/usr/bin/env bash
#
# verify_examples.sh - 데이터 파일의 고정 예시(example.*)가 실제 실행 결과와 같은지 확인
#
# 명령마다 빈 임시 디렉터리를 새로 만들고, example.file 을 example.in 내용으로
# 만든 뒤 example.cmd 를 실행해 example.out 과 비교한다.
#   (1) 일반 셸(bash)로 실행한 결과
#   (2) ESR 실행 엔진(--run --raw)으로 실행한 결과
# 두 가지 모두 비교한다. 로케일은 C.UTF-8로 고정한다.

set -u
cd "$(dirname "$0")/.."
ROOT=$PWD
ESR="$ROOT/esr"
export LC_ALL=C.UTF-8
PASS=0 FAIL=0

setup_dir() {   # $1 = 명령 이름. 새 임시 디렉터리 경로를 출력
    local d f
    d=$(mktemp -d)
    f=$("$ESR" --example-file "$1")
    [ -n "$f" ] && "$ESR" --example-in "$1" > "$d/$f"
    echo "$d"
}

for name in $("$ESR" --list-commands); do
    cmd=$("$ESR" --example-cmd "$name") || { echo "SKIP  $name (고정 예시 없음)"; continue; }
    want=$("$ESR" --example-out "$name")

    d=$(setup_dir "$name")
    got_bash=$(cd "$d" && timeout 10 bash -c "$cmd" 2>&1)
    rm -rf "$d"

    d=$(setup_dir "$name")
    got_esr=$(cd "$d" && timeout 10 "$ESR" --run "$cmd" --yes --raw 2>&1)
    rm -rf "$d"

    if [ "$got_bash" == "$want" ] && [ "$got_esr" == "$want" ]; then
        echo "PASS  $name: $cmd"
        PASS=$((PASS + 1))
    else
        echo "FAIL  $name: $cmd"
        echo "      기대: $(tr '\n' '/' <<<"$want")"
        echo "      bash: $(tr '\n' '/' <<<"$got_bash")"
        echo "      ESR : $(tr '\n' '/' <<<"$got_esr")"
        FAIL=$((FAIL + 1))
    fi
done
echo
echo "고정 예시 검증: PASS $PASS, FAIL $FAIL"
[ "$FAIL" -eq 0 ]
