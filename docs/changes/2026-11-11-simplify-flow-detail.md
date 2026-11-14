# 4단계(연결 원리) 자세히 읽기 화면 초보자용 간소화

- ID / 날짜: ESR-20261111-FLOW-SIMPLE / 2026-11-11
- 기준 버전: `2026-11-11-search-catalog-options` 이후 작업본
- 피드백 제공자 / 구현자(AI·팀원) / 리뷰어 / 검증자: 피드백: 사용자 / 구현·검증·문서: Gemini(AI) / 팀원 직접 수정 및 리뷰: 미확인
- 상태: 완료

## 요청과 수정 전 동작
- 요청: 4단계(`4 연결 원리`)의 `자세히 읽기` 화면이 초보자가 보기에 너무 어려우므로 핵심만 남기고 축소해 달라는 요청 및 GitHub PR 반영용 전체 정리 요청.
- 수정 전 동작: `src/ui.c`의 `rebuild_flow()`에서 `app.flow_detail` 켜짐 시 CLI 원문 출력 함수인 `view_flow(..., detail=1)`을 그대로 호출했다.
  - 상자 그림 옆마다 `표준 오류(2) -> ESR (cat 오류 통로)`가 붙고, 인자 파일과 리다이렉션 차이를 설명하는 긴 주석 문단이 이어졌다.
  - `[실행 기록]`에 명령 연결 파이프뿐 아니라 ESR 내부 구현용 통로(`결과 수집 통로`, `오류 통로`, `exec 보고 통로`, `exec 확인`)와 부모/자식 fd 경계 면책 문구 3줄이 모두 노출되었다.
  - `[일반 원리]`에 `O_TRUNC`, `O_APPEND`, `EOF` 등 시스템 콜 플래그 설명과 `[ESR 실행 순서] runner.c 가 이 순서로 호출합니다` 5단계 내부 코드 흐름이 함께 표시되어 분량이 약 75~85줄에 달했다.

## 원인과 판단
- 원인: 1~3단계 화면(`view_tui_search`, `view_tui_command`, `view_tui_analysis`, `view_tui_result`)은 TUI 전용 간결한 뷰를 분리했으나, 4단계는 기본 화면(`view_tui_flow`)만 분리하고 `자세히 읽기`는 CLI 검증용 `view_flow()`를 공유하고 있었다.
- 선택한 방법:
  - CLI(`src/cli.c`)의 `view_flow()`는 그대로 유지해 기존 CLI 자동 테스트(`tests/run_tests.sh`의 `F9b` 등 214개 항목)와 100% 호환성을 보존한다.
  - TUI 전용 상세 함수 `view_tui_flow_detail()`을 `src/view.c`에 추가하고 `src/ui.c`의 `rebuild_flow()`에서 호출한다.
  - 상자 그림에서 내부 오류 통로 표기와 긴 주석을 제거해 `표준 입력(0)` -> 명령 -> `표준 출력(1)` 흐름만 직관적으로 보여 준다.
  - `[실행 기록]`은 초보자에게 의미 있는 3가지(`fork() 반환값으로 받은 자식 PID`, 파이프 사용 시 `명령 연결 파이프` fd, 명령별 `종료 상태`)만 표시하고 내부 보조 통로는 생략한다.
  - `[일반 원리]`는 쉬운 한 줄 함수 설명과 `[핵심 실행 순서] 부모(ESR)와 자식 프로세스가 동작하는 4단계`(`pipe` -> `fork` -> `dup2/exec` -> `waitpid`)로 축소한다.
  - `4 연결 원리` 화면에서 `d`뿐 아니라 `o` 키로도 자세히/간단히 보기를 전환할 수 있게 하고, 전환 시 스크롤을 맨 위(`0`)로 초기화한다.

## 수정 내용과 영향
| 파일·기능 | 수정 전 | 수정 후 | 함께 확인할 기존 동작 |
| --- | --- | --- | --- |
| `src/view.h`, `src/view.c` (`view_tui_flow_detail`) | TUI 상세 보기에서 CLI용 `view_flow()` 원문 호출 | 초보자용 `view_tui_flow_detail()`, `add_tui_runtime_record()`, `add_tui_theory()` 분리 구현 | `cli.c`의 `--run`, `--flow` 출력 및 `B3` 폭이 애매한 기호 검사 |
| `src/ui.c` (`rebuild_flow`, `handle_key`) | `view_flow(..., 1)` 호출, `d` 전환 시 스크롤 유지 | `view_tui_flow_detail()` 호출, `d`/`o` 전환 및 스크롤 `0` 초기화 | `tests/tui_check.sh`의 `T10`~`T10c`, `T20g` |
| `tests/mouse_check.py` | 3단계 실행 후 4단계 상세 확인 없음 | 4단계 `[ 자세히 읽기 ]` 클릭·스크롤 및 내부 통로 문구 비노출 검사 추가 | 기존 마우스 시나리오 9개 |
| `README.md`, `docs/` | 4단계 상세 화면 설명이 이전 원문 기준 | 초보자용 간소화 내용 및 `o`/`d` 전환 반영 | 문서 링크 정합성 |

## 중간 시도·실패·되돌림
| 시도 | 관찰/로그 | 판단·기각 이유 | 다음 행동 |
| --- | --- | --- | --- |
| 1차 초안에서 `[실행 기록]`에 파이프 소제목 줄과 빈 줄을 각각 둠 | `make tui-test`에서 `T10c`(`End` 후 `PgUp` 시 `[일반 원리]` 표시)가 2줄 차이(`11-30 / 49줄`)로 화면 아래에 걸침 | 100x30 터미널(`content_height=20`, `page=19`)에서 `End` 후 `PgUp` 뷰포트 안에 `[일반 원리]` 제목이 들어오도록 줄 수 조정이 필요함 | `명령 연결 파이프`를 한 줄 key-value로 합치고 불필요한 빈 줄을 줄여 `T10`~`T10c` 모두 통과 확인 |
| 설명 문구에 가운뎃점(`·`) 사용 (`입력·출력`, `0·1번`) | `make test`의 `B3 폭이 애매한 기호 없음` 검사에서 검출 | 터미널 칸 폭 정렬 규칙(`src/view.c` 주석 및 `B3`) 위반 | ASCII 쉼표(`입력, 출력`, `0, 1번`)로 교체해 `B3` 통과 |

## 실제 검증
| 명령/조작 | 날짜·환경·검증 버전 | 결과(PASS/FAIL/SKIP/미실행) | 근거 파일 |
| --- | --- | --- | --- |
| `make -B` | 2026-11-11, Linux x86_64 컨테이너, GCC, C.UTF-8 | PASS (컴파일 경고 0개) | `tests/run_tests.sh` (`A1`) |
| `make test` (`run_tests.sh`, `verify_examples.sh`, `esr_feature_check`) | 2026-11-11, 동일 환경 | `run_tests.sh` PASS 212 / FAIL 0 / SKIP 1(root 전용 `G2`), 고정 예시 PASS 15 / FAIL 0, 단위 검사 8/8 PASS | `tests/run_tests.sh` |
| `make tui-test` (`tests/tui_check.sh`) | 2026-11-11, tmux 100x30 | PASS 36, FAIL 0 (`T10`~`T10c`, `T20g` 포함) | `tests/tui_check.sh` |
| `make mouse-test` (`mouse_check.py`, `gui_check.py`, `small_window_check.py`, `tutorial_check.py`) | 2026-11-11, tmux + python3 | 마우스 9/9(4단계 상세 검증 포함), GUI 6/6, 작은 창 16/16, 튜토리얼 3/3 PASS | `tests/mouse_check.py` |
| `make feature-test` (`esr_feature_check`, `discovery_check.py`) | 2026-11-11, tmux + python3 | 단위 8/8, 터미널 수용 검사 4/4 PASS | `tests/discovery_check.py` |

## 남은 문제와 재발 방지
- 화면 모드의 문구를 수정할 때는 항상 `tests/run_tests.sh`의 `B3`(폭이 애매한 유니코드 기호 금지)와 `tests/tui_check.sh`의 100x30 페이지 이동(`PgDn`/`End`/`PgUp`) 범위를 함께 확인한다.
- 실제 Ubuntu 데스크톱 터미널의 한글 IME 조합 과정 및 팀원별 대면 코드 이해 확인은 별도 범위로 구분한다.

## 관련 기록과 발표 연결
- AI 활용 기록: [docs/ai-usage/2026-11-11-simplify-flow-detail.md](../ai-usage/2026-11-11-simplify-flow-detail.md)
- 발표 근거: [docs/presentation/README.md](../presentation/README.md)
- README 갱신: `0.3: 마우스와 읽기 쉬운 화면` 및 `2. 조작 키와 최소 터미널 크기`
