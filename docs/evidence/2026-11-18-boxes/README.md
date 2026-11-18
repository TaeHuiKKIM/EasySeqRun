# 조작 버튼과 화면 정렬 검증
2026-11-18 · Ubuntu 컨테이너, C.UTF-8, ncursesw, tmux · 0c859e2 이후 로컬 수정본

[검사 기록](checks.log)은 최종 소스가 일치하는 별도 빌드에서 수행한 mouse-test, design-test, live-search-test와 작업 폴더에서 재실행한 tui-test, feature-test, user-safety-test의 출력이다. 중간 실패와 검사 재실행 사유는 [트러블슈팅](../../troubleshooting/2026-11-18-boxes.md)에 있다.

- [80×24에서 파일 → cat → wc → 6줄](flow-80x24.txt). 화살표 양옆 여백과 파이프 이름을 포함한 실제 터미널 캡처.
- [원본의 들여쓰기 보존](output-80x24.txt). 샘플의 nested 앞 공백 네 칸이 first와의 열 차이 네 칸으로 유지된다.
- [실제 브라우저 실행 화면](../../screenshots/2026-11-18-boxes/README.md). 한글 조합기나 터미널별 글꼴 차이, 팀원 사용성 평가는 이 검사 범위에 포함되지 않는다.
