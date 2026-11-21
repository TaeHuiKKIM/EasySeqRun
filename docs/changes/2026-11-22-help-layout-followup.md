# 도움말 원문 복원과 하단 배치 조정

2026-11-22. `feat/contextual-help`의 `6619c35`에서 사용자의 후속 요청을 Codex가 구현하고 검증했다. 도움말 문구는 `origin/main`의 `d7b1c36`에 있는 `view_tui_help()` 원문을 기준으로 했다.

- `src/view.c`의 도움말 본문을 원문으로 복원했다. 마우스, 키보드, 등록 명령과 지원 범위는 공통 팝업에서 볼 수 있다.
- `src/ui.c`에서 도움말 버튼을 한 줄 올리고 오른쪽에 두 칸의 추가 여백을 두었다. 기존 회색 색상으로 버튼 배경을 채우고 긴 상태 메시지는 그 아래에서 보여 준다. 팝업 바깥의 키 안내는 제거했다.
- 안내 문장의 실제 표시 폭으로 `[숨김]` 위치를 계산한다. 문장과 버튼 사이에는 두 칸 간격과 버튼 안쪽 여백을 둔다. 화면별 안내 판정과 팝업 조작은 기존 구현을 사용한다.
- `tests/contextual_help_check.py`, `tests/design_check.py`, `tests/gui_check.py`, `tests/tui_check.sh`는 원문, 회색 배경, 새 위치, 안내 옆 간격과 클릭을 확인한다.

Debian 13과 C.UTF-8의 tmux에서 `make`, `make tui-test`, `make mouse-test`, `make design-test`, `git diff --check`가 통과했다. 80×24에서 한글 안내와 클릭 경계, 120×32로 크기를 바꾼 뒤 도움말 위치를 확인했다. 100×30과 140×40의 디자인 검사도 통과했다. 도움말을 닫으면 기존 화면으로 돌아가며 안내 전환과 숨김이 동작했다. `src/view.c`의 도움말 본문이 `origin/main`과 일치하는지 비교했다.
