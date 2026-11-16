# 2026-11-16 사용자 관점 추가 감사 근거

기준 커밋: `5e879a5fd0a76797b21fd8cf96dea5f747876df5`. Ubuntu 24.04.5 Docker + ncursesw + tmux, C.UTF-8. 수행자는 Codex(AI).
[발견 9건·개선 후보 3건과 범위](../../troubleshooting/2026-11-16-user-audit.md).

## 재실행 방법

저장소 루트의 Ubuntu 환경에서 아래를 순서대로 실행한다. 임시 연습 파일만 사용하며 UI 검사는 동시에 실행하지 않는다.

```bash
make
make test
make hardening-test
make tui-test
make mouse-test
make feature-test
python3 docs/evidence/2026-11-16-user-audit/probe-cli.py
python3 docs/evidence/2026-11-16-user-audit/probe-ui.py
python3 docs/evidence/2026-11-16-user-audit/matrix-ui.py
python3 docs/evidence/2026-11-16-user-audit/permissions.py
```

추가 스크립트의 /src는 이번 컨테이너 저장소 경로다. 다른 경로에서 재사용할 때 경로를 맞춰야 한다. permissions.py는 **일반 사용자 UID 1000**에서 실행했다. 나머지는 컨테이너 기본 사용자다.
추가 스크립트는 관찰값을 수집하며 발견된 결함 때문에 반드시 exit 1을 반환하는 회귀 테스트는 아니다. JSON의 observed와 보고서를 함께 읽어야 한다.

- audit16-build/cli/hardening/tui/mouse/feature.log: 기존 검사 이번 재실행 결과. build는 기존 빌드 최신 상태를 확인한 make 결과이며 새 전체 재빌드라고 주장하지 않는다.
- cli-results.json 및 cli-00~49.txt: CLI 50개 + raw 3개. allowed 필드는 문자열 탐색 보조값으로 실제 판정의 근거는 각 원본 로그다.
- ui-results.json / audit16-new-ui.log: 추가 사용자 흐름 9종. 각 .txt는 실제 tmux 셀 캡처이며 생성 이미지나 네이티브 데스크톱 사진이 아니다.
- matrix-results.json / audit16-matrix.log: 16개 명령의 설명·옵션·취소와 옵션 창 크기 변경, 실패 원리 표시/긴 미리 보기.
- permissions.json: 일반 사용자 권한 거부 4종.
- audit16-core.log: 기존 core-reproduce.c의 옵션 257조합/무작위 50,000개를 ASan+UBSan으로 재실행. GCC -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer; detect_leaks=1.
- source-hashes.json: 검사한 제품 소스 해시.

첫 flow-failure 검사는 PgDn으로 상태 줄을 지나쳐 관찰값 false였다. 뒤의 flow-failure-top.txt 및 matrix-results.json이 첫 페이지 재확인 근거다. 긴 미리 보기의 END_TARGET은 인자 편집줄에는 보여 접근 가능하며, 전체 미리 보기 줄만 잘린다.
검사 로그의 줄 끝 공백과 마지막 빈 줄만 정리했다. 실패·관찰값을 성공으로 바꾸지 않았다. 제품 수정/커밋/푸시는 이번 감사에 포함하지 않았다.
