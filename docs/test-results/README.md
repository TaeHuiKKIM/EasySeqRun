# 테스트 실행 기록 (가공하지 않은 출력)

이 초안(0.2)을 만들면서 실제로 실행한 테스트의 출력 그대로입니다.

- 날짜: 2026-11-03
- 환경: Ubuntu 24.04.5 LTS (컨테이너, root 계정), gcc (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, ncurses 6.4, GNU coreutils 9.4, tmux 3.4, LC_ALL=C.UTF-8
- 실행 위치: 프로젝트를 새 디렉터리에 복사한 뒤 `make` 부터 다시 실행

| 파일 | 명령 | 요약 |
|---|---|---|
| build.log | `make` | 컴파일 경고 0개 |
| run_tests.log | `tests/run_tests.sh` | 결과: PASS 214, FAIL 0, SKIP 0 |
| verify_examples.log | `tests/verify_examples.sh` | 고정 예시 검증: PASS 15, FAIL 0 (pwd는 고정 예시가 없어 SKIP) |
| tui_check.log | `tests/tui_check.sh` | 화면 테스트: PASS 35, FAIL 0 |
| asan_ubsan_run_tests.log | `CFLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer"` 로 빌드 후 `tests/run_tests.sh` | 결과: PASS 213, FAIL 1, SKIP 0 (FAIL 1건 설명은 상위 README 8장) |

팀원의 환경에서 다시 실행한 결과는 이 기록과 다를 수 있습니다 (PID, 임시 디렉터리 이름, 걸린 시간 등).
