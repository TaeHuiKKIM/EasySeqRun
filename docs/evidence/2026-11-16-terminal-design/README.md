# 터미널 디자인 검증 근거 — 2026-11-16

기준 `9ff5ffb` 이후 이 문서를 포함한 디자인 작업 상태. 구현·자동 검사·소스 리뷰·촬영은 Codex AI가 수행했다. 사용자는 범위와 GitHub push를 승인했다. 반영 커밋은 이 문서가 추가된 Git 이력에서 확인한다.

## 환경과 최종 결과

Ubuntu 24.04.5 Docker 컨테이너, GCC, C/ncursesw, C.UTF-8, tmux 실제 PTY. 터미널 검사는 SIGTERM 간섭을 피하도록 순차 실행했다. [검사 소스/실행 파일 SHA-256](tested-sha256.txt)을 보관한다. 실행 엔진·파서·데이터는 기준 커밋과 동일하다.

| 명령·검사 | 결과 | 원본 로그 |
| --- | --- | --- |
| `make test` | 실행 214개, 고정 예시 15개, 검색/구성 단위 8그룹 PASS | [CLI](design-cli.log) |
| `make design-test` | 새 디자인 여정 5건 PASS | [최종](design-journey-final3.log) |
| `make tui-test` | 36 PASS, 0 FAIL | [최종](design-tui-final3.log) |
| `make mouse-test` | 마우스 9, GUI 6, 작은 창 16, 튜토리얼 3 PASS | [최종](design-mouse-final3.log) |
| `make feature-test` | 단위 8그룹, 실제 UI 4그룹 PASS | [최종](design-feature-final3.log) |
| `make hardening-test` | 엔진 7그룹 OK, UI 8 PASS | [전체](design-hardening-final2.log) |
| `python3 tests/hardening_ui.py` | 최종 팝업 높이 변경 후 UI 8 PASS 재확인 | [최종](design-hardening-ui-final3.log) |
| `make user-safety-test` | 기존 안전성 16 + 출력 파일 교체 5 PASS | [최종](design-safety-final2.log) |
| 별도 view 검증 코드 | 출력 안 제목 문자열, 오류 순서, stderr, grep 1, 시간초과, 준비 실패 PASS | [코드](design-view-check.c), [결과](view-check.log) |

`design-safety-final2.log`의 빌드가 최종 ui.c를 컴파일했다. 그 뒤 design/tui/mouse/feature/hardening UI를 final3 로그로 다시 확인했다. CLI와 엔진 검사는 마지막 UI 전용 팝업 높이 조정 전 수행했으며, 해당 엔진·view 소스는 이후 변경하지 않았다. [최종 빌드 상태](design-build-final.log).

## 화면과 회귀 범위

- 80×24, 100×30, 140×40 검색→설명→옵션 직접 편집→실행→상세→60×15 축소→복구→종료.
- 120열 분기에서 정확한 검색 예시 유지, 미리보기 중복 방지.
- 긴 설명의 옵션값을 스크롤 밖으로 이동한 뒤 타이핑/붙여넣기: 활성 값이 다시 보이는지 확인.
- 버튼 전체 3행 색상 경계, 고정 탐색/동작, 팝업 배경 차단, 보이지 않는 승인 차단, q/Q/Ctrl+C와 터미널 복구.
- 검색/목록/옵션·파일 승인·붙여넣기·원본 출력 보존·튜토리얼 완료 표식 유지.
- [실제 촬영 5장과 환경](../../screenshots/2026-11-16/README.md): 120×30 검색/옵션/파이프 실행, 80×24 결과, 60×15 안내. 크기를 다시 키워 결과 복구도 눈으로 확인했다.

## 중간 실패와 최종 리뷰

[첫 디자인 검사 실패](design-red.log)는 기존 하단 종료와 새 상단 종료의 차이를 확인한다. [초기 통합 실패](design-green-initial.log)는 테스트 클릭 도우미의 이전 종료 좌표 가정이었다. [기존 TUI 실패](design-tui.log)는 PageUp 횟수, [기존 GUI 실패](design-mouse.log)는 이전 버튼 색칠 범위 기대였다.

[검색 축소 검사 실패](design-resize-red.log)는 이름 검색 예시를 잘못 기대한 테스트 오류이며, 제품 회귀 재현 증거로 세지 않는다. [긴 옵션값 입력 실패](design-focus-red-final.log)는 실제 숨은 활성 값 문제를 재현했다. 최종 디자인 검사에서는 `값: abc9`와 `값: abc98` 자체를 확인한다. [원인·수정 기록](../../troubleshooting/2026-11-16-terminal-design.md).

별도 AI 소스 리뷰에서 검색 문서 캐시와 활성 값 따라가기 두 문제를 발견해 수정했다. 최종 옵션 팝업 높이 조정까지 재검토한 결과 추가 미해결 기능 회귀는 발견하지 못했다. 최종 리뷰는 정적 검토이며 테스트 실행과 구분한다.

## 한계

컨테이너/PTY 검사와 실제 브라우저 터미널 촬영이다. 사용자 Ubuntu 데스크톱의 한글 IME 조합, 모든 터미널·글꼴·파일시스템, 실제 사람의 편의성 정량 개선은 검증하지 않았다. 테스트 개수에는 일부 중복 검사 그룹이 있으므로 합계를 고유 사용자 시나리오 수로 발표하지 않는다. 민감정보·사용자 실제 파일은 사용하지 않았다.

원본 로그의 명령 끝 공백·캡처 빈 줄은 그대로 보존한다. `git diff --check`의 공백 경고는 이 원본 `.log` 파일에만 남고, 코드·문서·테스트에는 없다.
