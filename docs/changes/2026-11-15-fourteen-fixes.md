# 2026-11-15 감사 14항목 수정과 README 실행 사진

- 기준: main 53f175d. 사용자 요청: 14항목 전부 수정·기존 기능 유지·문서/실제 실행 사진·GitHub 푸시.
- 구현/검증/기록: Codex(AI), 엔진 구현과 독립 모듈/전체 소스 리뷰를 분리. 팀원 기여·회의/이해 확인은 미확인.
- 변경 전/원인: [원래 감사](../troubleshooting/2026-11-14-hard-use-audit.md), [최신 병합 대조](../troubleshooting/2026-11-15-merged-audit-recheck.md).
- 수정 파일: runner/parser/cmddb/main의 실행·입력 경계, doc/view의 긴 출력 복사, builder/ui의 명령 출처와 상태, 신규 엔진/UI 회귀, Makefile hardening-test.
- README: 현재 사용법만 정리하고 원본 상세 명세를 [보관](../history/readme-before-hardening-53f175d.md), 실제 Ubuntu ncursesw 화면 JPEG 3장을 추가했다.
- 중간 실패/대안/리뷰: [해결 기록](../troubleshooting/2026-11-15-hardening-fixes.md). 초기 RED, 검색 문맥 리뷰 수정, 튜토리얼 fixture 보완, 문서 목록 충돌 양쪽 보존, 캡처 viewport 문제를 기록했다.
- 검증: 기존 실행 214/예시 15/TUI 36/마우스 9/GUI 6/작은 창 16/튜토리얼 3/단위 8/기능 4, 추가 엔진 7그룹/UI 8개. 257옵션 조합/무작위 5만 분석의 빈 계획 194→0. [로그](../evidence/2026-11-15-hardening/README.md).
- 기존 기능: 명령 데이터/허용 정책 파일은 바꾸지 않았다. 파일 확인·튜토리얼·PR #1의 쉬운 원리 화면·CLI 계약을 유지했다.
- 남은 경계: 실제 Ubuntu IME·모든 OS/권한/커널 I/O 조건·사람 사용성 수치는 미검증. 미지원 셸 구문을 추가하지 않았다.
- 반영 커밋은 이 문서/코드를 포함한 Git 이력에서 확인한다. 자기 커밋 해시를 문서 안에 미리 만들지 않는다.
