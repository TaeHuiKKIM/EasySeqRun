# 팀 문서 안내

현재 사용법은 프로젝트 README, 작업 규칙은 프로젝트 루트 AGENTS.md를 기준으로 한다.

| 목적 | 위치 | 작성 시점 |
| --- | --- | --- |
| 버전별 변경 요약 | [changes](changes/README.md) | 의미 있는 변경마다 |
| 문제 재현·원인·실패·해결 | [troubleshooting](troubleshooting/README.md) | 문제 조사 시작부터 |
| 핵심 AI 질문·채택·검증 | [ai-usage](ai-usage/README.md) | 핵심 AI 활용마다 |
| 합의·대안·범위·역할 결정 | [decisions](decisions/README.md) | 실제 결정/제안 발생 시 |
| 팀원·담당·충돌 예방 | [team](team/README.md) | 합의된 분담이 바뀔 때 |
| 로그·캡처·자료 보관 | [evidence](evidence/README.md) | 검증/시연 자료가 생길 때 |
| 발표 주장과 증거 | [presentation](presentation/README.md) | 발표에 쓸 근거가 생길 때 |
| 재사용 Markdown 양식 | [templates](templates/README.md) | 기록 작성 시 복사 |

## 기록 흐름
1. 관련 과거 이력을 읽고 작업한다.
2. 변경 기록을 작성한다. 문제가 있었다면 트러블슈팅에 원인·시도·실패·해결을 적어 연결한다.
3. 핵심 AI 활용과 실제 합의가 있다면 각각 기록한다.
4. README를 현재 상태로 갱신하고 실제 검증·증거를 연결한다.
5. 발표에 쓸 내용은 주장-근거 목록으로 연결한다. 같은 긴 내용을 여러 문서에 복사하지 않는다.

기존 [LEARNING.md](LEARNING.md)는 학습 설명, [ui-mouse-design.md](ui-mouse-design.md)와 [ui-gui-shell.md](ui-gui-shell.md)는 기존 설계/조사 문서다.
[test-results](test-results/README.md)는 원본 기록이며 [ui-qa-2026-11-11](ui-qa-2026-11-11/)은 후속 검증 로그다. 새 검증으로 혼동하지 않는다.

2026-11-11 변경: [부분 검색·목록·옵션 선택](changes/2026-11-11-search-catalog-options.md). 검색은 `src/cmddb.c`, 단일 명령 구성은 `src/builder.c`, 화면 이벤트는 `src/ui.c`를 본다. [해당 검증 자료](evidence/2026-11-11-discovery/README.md)는 원본 ZIP 로그와 구분한다.

수정 전 소스 감사: [2026-11-14 강한 사용·예외 경로 감사](troubleshooting/2026-11-14-hard-use-audit.md). 기존 검사 통과와 별개로 미해결 문제가 재현되었으며 제품 수정 전 결과다.

[2026-11-15 병합본 재확인](troubleshooting/2026-11-15-merged-audit-recheck.md): 당시 main 53f175d에서 기존 14항목 유지, 연결 원리 상세 가독성은 별도 개선 확인.

현재 후속 상태: [14항목 수정/검증 완료](troubleshooting/2026-11-15-hardening-fixes.md), [새 변경 기록](changes/2026-11-15-fourteen-fixes.md), [최종 로그/리뷰](evidence/2026-11-15-hardening/README.md), [실제 실행 사진](screenshots/README.md).
현재 사용법은 프로젝트 README로 모으고 이전 긴 명세는 [버전 보관본](history/readme-before-hardening-53f175d.md)으로 구분했다.

[2026-11-16 추가 사용자 감사](troubleshooting/2026-11-16-user-audit.md) — 5e879a5에서 재현된 문제 9건과 개선 후보 3건. 제품 수정 전 기록.

[2026-11-16 사용자 감사 후속 수정](troubleshooting/2026-11-16-user-fixes.md). 이전 감사의 미해결 표시는 당시 상태이며 후속 수정/검증을 함께 확인한다.

2026-11-16 화면 개선: [터미널 디자인 변경](changes/2026-11-16-terminal-design.md), [계획](plans/2026-11-16-terminal-design.md), [실패와 수정](troubleshooting/2026-11-16-terminal-design.md), [최종 검증·촬영 상태](evidence/2026-11-16-terminal-design/README.md). 이전 기능/감사 기록은 당시 버전의 이력으로 보존한다.

현재 사용자 흐름: [실시간 검색·작업 고정·실행 중지·연결 그림](changes/2026-11-18-live-workflow.md), [검증 자료](evidence/2026-11-18-live-workflow/README.md).
