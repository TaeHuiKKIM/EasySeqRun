# 실시간 검색과 연결 화면 검증

기준 `d6af336`. Ubuntu 24.04.5 LTS 컨테이너에서 GCC, ncursesw, C.UTF-8, tmux를 사용했다. 이전 버전에서 EOF 설명이 접혀 T10t가 실패했고, 새 검색 검사로 Enter 전 `ㅂ`에 후보가 없는 것도 재현했다. [트러블슈팅](../../troubleshooting/2026-11-18-live-workflow.md)

| 검사 | 확인 내용 |
| --- | --- |
| `make live-search-test` | 실제 tmux에 `ㅂ` 한 글자를 보내 Enter 전에 `복사`가 첫 줄이고 후보가 정확히 세 개인지 확인. 빈 입력 Enter, 파일 수정 후 상세를 거쳐 실행, 고정, 중지 후 재실행도 확인. |
| `make live-run-test` | 실제 프로세스 그룹, 출력·오류 수집, SIGTERM 무시 시 SIGKILL, 두 자식·fd 정리, 다음 실행, SIGCHLD 자동 회수 설정에서 안전한 준비 중단. |
| `make test` | CLI 214개, 예시 15개, 단위 10그룹. |
| `make tui-test` | 41개. 80×24 및 넓은 창 도식, 원본 수정 후에도 실제 결과 유지, 크기 복구, SIGTERM 후 터미널과 자식 정리. |
| `make mouse-test` | 마우스, GUI, 작은 창, 튜토리얼 34개. |
| `make feature-test` | 검색·고정·빌더 단위 10그룹, 키보드와 마우스 흐름 4그룹. |
| `make hardening-test` | 엔진 7개, UI 8개. |
| `make user-safety-test` | 기존 안전성 16개, 파일 교체 방어 5개. |
| `make design-test` | 크기 변경, 입력 초점, 80×24·100×30·140×40 여정 5개. |

[최종 집중 검사 원본](focused.log)과 [80×24 초성 입력 캡처](hangul-80x24.txt)를 보관한다. [실제 화면 사진 세 장](../../screenshots/2026-11-18/README.md)은 ttyd/xterm으로 같은 프로그램을 실행한 브라우저 캡처다. 테스트와 사진 모두 확정된 `ㅂ`을 입력했다. 실제 Windows/Ubuntu 한글 입력기의 조합 중 상태나 한/영 키 전환까지 확인한 범위는 아니다.

기록의 PID와 fd는 실행마다 달라진다. 도식은 실제 내부 파이프의 바이트를 따로 저장하지 않는다. 명령 중지는 이미 발생한 파일 변경을 되돌리지 않는다.
