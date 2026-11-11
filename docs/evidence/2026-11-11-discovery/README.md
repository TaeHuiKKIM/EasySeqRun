# 검색·목록·옵션 선택 검증 자료

- 날짜: 2026-11-11(KST). 기준 d5ac1f8 + 이 자료를 포함한 기능 변경 작업 상태. 검증/기록: Codex(AI).
- 환경: Ubuntu 24.04.5 LTS 컨테이너(root), GCC 13.3.0, ncursesw, tmux 3.4, C.UTF-8, xterm-256color.
- 검증 중 사용자 파일은 사용하지 않고 임시 디렉터리와 sample만 사용했다. 튜토리얼 설정도 임시 XDG_CONFIG_HOME으로 격리했다.

## 실행 명령과 결과

각 명령은 `/src`에서 실행했다. UI 검사는 동시에 실행하지 않았다.

| 명령 | 결과 | 원본 로그 |
| --- | --- | --- |
| `make test` | 기존 실행 PASS 214/FAIL 0/SKIP 0, 고정 예시 PASS 15/FAIL 0(pwd 고정 예시 없음 1회 건너뜀), 신규 C 검사 8그룹 통과 | [cli.log](cli.log) |
| `make tui-test` | PASS 36/FAIL 0 | [tui.log](tui.log) |
| `make mouse-test` | 마우스 9/GUI 6/작은 창 16/튜토리얼 3개 통과 | [mouse.log](mouse.log) |
| `make feature-test` | 신규 검색·구성 단위 검사 8그룹 + 실제 CLI/터미널 조작 4그룹 통과 | [feature.log](feature.log) |

컴파일 경고 플래그: `-Wall -Wextra -Wshadow -Wformat=2 -Wpedantic`. 최종 `make test`의 재빌드 로그에서 경고 없음.
옵션 선택 후 명령 확인은 실행하지 않는 것, cp 파일 변경 확인/취소, 잘못된 값/연결 기호 차단, 작은 창 종료/보이지 않는 승인 무시와 터미널 설정 복원을 확인했다.

## 실패 기록과 재실행 구분

- [초기 실제 터미널 검사 실패](startup-failed.log): 목록 검사는 통과했지만 다음 옵션 검사 시작 화면이 비어 실패. 준비 상태 대기 보강. 정확한 1회 원인은 미확정.
- [키보드 기대값 실패](keyboard-failed.log): 기본 head 예시 fruits.txt를 input.txt로 잘못 기대한 마지막 실패 기록. 최종 feature.log와 구분한다.
- [동시 TUI 검사 실패](tui-concurrent-failed.log), [동시 마우스 검사 실패](mouse-concurrent-failed.log): SIGTERM 대상 조회가 다른 ESR 검사와 간섭. 이후 순차 검사 로그를 별도로 저장했다.
- 초기 기능 부재, 옵션 순서 assertion, C 로케일, xterm Home/End 실패는 당시 도구 출력과 [트러블슈팅 요약](../../troubleshooting/2026-11-11-builder-argument-order.md)에 기록했다. 해당 도구 출력 전체를 별도 로그 파일로 소급 생성하지 않았다.

## 실제 화면 캡처

`.txt`/`.ansi`는 실제 tmux 셀 캡처다. 줄 끝 공백과 파일 끝 빈 줄만 제거해 Git에서 확인하기 쉽게 보관한다. 로그도 내용은 유지하고 같은 공백 정리만 적용했다.
PNG는 같은 ANSI 셀을 Windows 글꼴로 옮긴 검토용 이미지이며 실제 사용자 Ubuntu 글꼴/IME 캡처가 아니다.
100x30·80x24에서 줄바꿈, 팝업 입력/버튼 경계와 색상을 검토했다.

| 화면 | 셀 텍스트 / ANSI | 검토용 이미지 |
| --- | --- | --- |
| 전체 목록 100x30 | [텍스트](catalog-100x30.txt) / [ANSI](catalog-100x30.ansi) | [PNG](catalog-100x30.png) |
| ls 옵션 100x30 | [텍스트](options-ls-100x30.txt) / [ANSI](options-ls-100x30.ansi) | [PNG](options-ls-100x30.png) |
| 목록 마지막 항목 80x24 | [텍스트](catalog-80x24.txt) / [ANSI](catalog-80x24.ansi) | 없음 |
| head 옵션 값 80x24 | [텍스트](options-head-80x24.txt) / [ANSI](options-head-80x24.ansi) | [PNG](options-head-80x24.png) |

실제 Ubuntu 한글 입력기의 조합 과정, 다른 배포판/일반 사용자 전체 검사, 사람 대상 사용성 측정은 수행하지 않았다.
기능/코드/AI 기여는 [변경 기록](../../changes/2026-11-11-search-catalog-options.md), 발표 연결은 [근거 목록](../../presentation/README.md)에서 확인한다.
