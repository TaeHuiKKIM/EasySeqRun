# 2026-11-16 파일 보호·붙여넣기·편집 흐름 개선

기준 5e879a5. 사용자 감사 후 “개선 ㄱㄱ” 요청으로 U01~U09와 개선 후보 3건을 수정했다. 구현·검증은 Codex(AI), 별도 소스 리뷰도 AI다.

- runner/parser: 출력 파일의 확인 당시 상태와 실제 열린 대상 검사 후 truncate, echo 글자 인자 구분, 붙인 옵션 값 처리.
- ui/builder/view: 붙여넣기 상태 처리, 명시적 승인, 최신 직접/옵션 편집 보존, cut 중복 방어, grep 정상 결과 학습 완료, 이전 결과 숨김, 종료 상태·숫자 값·긴 미리 보기 안내.
- cli/main: 선택적 --strict로 오류/상태 전달. 기본 계약 유지. repeat는 매 실행 전 파일 상태 재분석.
- tests/Makefile: user-safety-test, 실제 UI·CLI 및 출력 교체 5종 검사.
- [문제·중간 실패·수정](../troubleshooting/2026-11-16-user-fixes.md), [선택 근거](../decisions/2026-11-16-user-safety.md), [AI 활용](../ai-usage/2026-11-16-user-fixes.md), [최종 증거](../evidence/2026-11-16-user-fixes/README.md).
- 이전 감사는 당시 실패 기록으로 보존하고 후속 상태만 연결한다. README는 현재 조작과 --strict를 갱신한다. 명령 데이터와 정책 파일은 변경하지 않았다.
