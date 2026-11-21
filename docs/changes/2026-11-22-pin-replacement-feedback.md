# 고정 교체 안내와 기본 선택 검사 보완

2026-11-22 · PR #7 기준 7ec8f57 · 사용자 요청, Codex 구현과 검증

리뷰에서 네 번째 작업을 고정할 때 기존 항목이 빠졌다는 안내가 없었고, 실시간 검색 검사가 이전 기본 선택을 기대하는 문제를 확인했다. 사용자는 두 문제의 수정, 기존 기능 검증, README와 docs 갱신 및 병합을 요청했다.

## 변경

- 최대 세 개의 고정 목록에 새 명령을 추가하면 어떤 명령 대신 고정했는지 표시한다.
- 교체된 명령은 저장 잠금을 잡고 다시 읽은 목록에서 결정한다. 다른 창에서 고정 목록을 바꿨어도 실제 저장 결과를 안내한다.
- 기존 pins_toggle 호출은 유지하고, 교체 결과가 필요한 화면은 pins_toggle_with_replacement를 사용한다.
- live_search_check는 빈 검색창에서 Enter로 첫 예시 wc를 열고, 돌아와 Up으로 고정한 head를 고른 다음 Enter로 여는 두 흐름을 검사한다.
- feature_check는 다른 창의 오래된 목록으로 고정해도 실제 교체된 wc를 반환하는지 검사한다.
- mouse_check는 80×24에서 네 번째 고정 안내와 저장된 목록을 함께 확인한다.

## 근거

[트러블슈팅](../troubleshooting/2026-11-22-pin-replacement-feedback.md) · [AI 사용](../ai-usage/2026-11-22-pin-replacement-feedback.md)

변경 파일은 src/pins.c, src/pins.h, src/ui.c 및 관련 검사다. 최종 검사 결과는 아래에 기록했다. 팀원 PC의 입력기와 실제 사용자 평가는 미확인이다.

## 검증 결과

Ubuntu 컨테이너의 최종 수정 상태에서 다음 검사를 순서대로 실행했고 종료 코드 0을 확인했다.

```sh
make test feature-test live-search-test mouse-test design-test tui-test hardening-test user-safety-test live-run-test
```

기본 검사 214개, 고정 예시 15개, 화면 검사 43개가 통과했다. 옵션 선택, 실시간 초성 검색, 고정 목록 교체와 해제·재시작, 80×24·100×30·140×40의 화면 흐름, 작은 창의 종료 확인과 복원, 실행 중지·자식 정리 검사도 통과했다.

[실제 검사 로그](../evidence/2026-11-22-pr7-regression.log). 별도 코드 검토는 읽기 전용으로 진행했고 추가 수정 사항이 없었다.
