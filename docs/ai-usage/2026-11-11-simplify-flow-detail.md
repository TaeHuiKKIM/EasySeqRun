# 4단계(연결 원리) 자세히 읽기 간소화 AI 활용 기록

- ID / 날짜 / 작업자: AI-20261111-FLOW-SIMPLE / 2026-11-11 / 사용자 피드백 기반 AI(Gemini) 구현·검증
- 도구·모델 / 기준 버전: Gemini / `2026-11-11-search-catalog-options` 이후 작업본
- 목적 / 관련 변경: 4단계(`4 연결 원리`)의 `자세히 읽기` 화면이 초보자에게 과도하게 복잡해 핵심 정보만 남기도록 축소 ([변경 기록](../changes/2026-11-11-simplify-flow-detail.md))

## 실제 핵심 질문과 재질문
1. 질문 1: "이거 뭘 어떻게 수정하면 좋을지 알려줘 4단계(자세히 보기) 초보자가 보기에 너무 어려울거 같아서 조금 축소하기"
2. 질문 2: "github pr하기 좋게 잘 정리해서 전체 수정해줘"

## AI 제안과 사람의 판단
| 제안 | 채택/수정/기각 | 판단 주체 | 이유·근거 |
| --- | --- | --- | --- |
| CLI용 `view_flow()`는 유지하고 TUI 전용 `view_tui_flow_detail()`을 분리 | 채택 | AI 제안 → 사용자 전체 수정 승인 | `cli.c`(`--run`) 출력에 의존하는 `tests/run_tests.sh`(`F9b`) 회귀를 막으면서 TUI 화면만 초보자 눈높이로 줄일 수 있음 |
| 상자 그림의 `표준 오류(2) -> ESR (오류 통로)` 표기 및 하단 긴 주석 제거 | 채택 | AI 제안 → 사용자 승인 | 표준 입력(0)과 표준 출력(1)의 연결 흐름에 집중하도록 시각적 복잡도 축소 |
| `[실행 기록]`에서 `결과 수집 통로`, `오류 통로`, `exec 보고 통로`, `exec 확인` 제거 및 핵심 3가지(PID, 명령 연결 파이프, 종료 상태)만 표시 | 채택 | AI 제안 → 사용자 승인 | 명령 간 파이프와 ESR 내부 수집용 파이프가 섞여 초보자가 혼동하는 문제 해결 |
| `[일반 원리]`의 `runner.c` 5단계 내부 설명을 4단계 핵심 실행 순서(`pipe` -> `fork` -> `dup2/exec` -> `waitpid`)로 축소 | 채택 | AI 제안 → 사용자 승인 | 수업 핵심 시스템 콜 흐름은 유지하되 `poll()`, `exec 보고 통로` 등 내부 구현 세부사항 제거 |

## 적용한 코드와 실제 검증
- 적용 파일: `src/view.h`, `src/view.c`(`view_tui_flow_detail`, `add_tui_runtime_record`, `add_tui_theory`), `src/ui.c`(`rebuild_flow`, `handle_key`), `tests/mouse_check.py`.
- 검증 결과:
  - `make -B`: 경고 0개
  - `make test`: `run_tests.sh` PASS 212 / FAIL 0 (SKIP 1), `verify_examples.sh` PASS 15 / FAIL 0, `esr_feature_check` 8/8 PASS
  - `make tui-test`: PASS 36 / FAIL 0 (`T10`~`T10c`, `T20g` 포함)
  - `make mouse-test`: `mouse_check.py`(4단계 상세 검증 포함), `gui_check.py`, `small_window_check.py`, `tutorial_check.py` 전체 PASS
  - `make feature-test`: `discovery_check.py` 전체 PASS

## 기여와 이해 확인
- AI가 수행한 부분: 원인 분석, `view_tui_flow_detail` 분리 구현, 가운뎃점(`B3`) 및 페이지 이동(`T10c`) 경계 수정, 테스트 및 문서 갱신.
- 팀원이 직접 수행한 부분(확인된 것만): 4단계 자세히 보기가 초보자에게 어렵다는 문제 제기 및 축소 방향 요청.
- 실제로 자기 말로 설명해 본 사람·날짜·범위: 미확인 (발표 전 담당 팀원이 `view_tui_flow_detail`과 `view_flow`의 차이, `pipe`/`fork`/`dup2`/`exec`/`waitpid` 4단계 요약을 직접 확인해야 함).
