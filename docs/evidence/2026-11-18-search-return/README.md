# 검색과 화면 이동 검증

Ubuntu, ncursesw, C.UTF-8 및 tmux 환경에서 실행했다. [복 입력 직후](../../screenshots/2026-11-18-search-return/prefix.jpg)와 [복사 검색 완료](../../screenshots/2026-11-18-search-return/result.jpg)는 Chrome의 ttyd 실행 캡처다. 실시간 검사에서는 80×24 창에 ㅂ과 복을 보내 각각 복사가 첫 후보인지 확인한다. 결과 제목의 빈 줄, 결과에서 다시 한글 입력, 후보 열기·돌아오기, 지우기, 전체 목록에서의 복귀도 검사한다.

[검사 로그](checks.log). 실제 한글 입력기 조합과 팀원 사용자 평가는 별도다.

### 입력 한 번의 추천 계산 비용

현재 data/commands.txt를 한 번 읽고, Ubuntu 컨테이너의 C.UTF-8 환경에서 최적화(-O2)한 cmddb_suggest를 같은 입력으로 10,000회 호출했다. 각 묶음의 CLOCK_MONOTONIC 경과 시간을 호출 수로 나눴다. [측정값](search-timing.txt)은 복 약 2µs, ㅂ 약 7µs다. 화면 그리기·입력기·네트워크는 제외한 한 환경의 평균이다.

검증한 코드 커밋은 6e2c76f다. make test, tui-test, mouse-test, feature-test, design-test, live-search-test, hardening-test, user-safety-test, live-run-test를 순차 실행해 종료 코드 0을 확인했다. CLI 214개, 고정 예시 15개, 터미널 검사 42개가 통과했다.
