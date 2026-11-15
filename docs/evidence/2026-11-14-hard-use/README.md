# 2026-11-14 강한 사용 감사 근거

- 대상 소스: `3e282e33ada44b344f49bd1b5728eb87cda21a08`. 제품 파일을 바꾸지 않은 상태로 검사했다.
- 실행자: Codex(AI), 실행/분석 모듈은 별도 AI 리뷰 및 격리 재현 병행. 실제 팀원/네이티브 Ubuntu IME 검증 아님.
- 환경: Windows Docker Desktop → Ubuntu 24.04.5, GCC 13.3, ncursesw, tmux 3.4, C.UTF-8.
- 검사 데이터는 sample 복사본/임시 디렉터리다. FIFO/파일 비우기/비정상 종료는 감사용 파일과 프로세스 그룹에만 발생시켰다.

## 감사와 통과 여부 구분

[발견 보고서](../../troubleshooting/2026-11-14-hard-use-audit.md)의 문제는 아직 수정하지 않았다.
기존 검사가 통과한 것은 새로 찾은 경로가 올바르다는 뜻이 아니다.

| 범위 | 실행 / 관찰 결과 | 근거 |
| --- | --- | --- |
| 빌드 및 기존 CLI | 실행 214, 고정 예시 15, 새 단위 8그룹 통과 | [build.log](build.log), [baseline-cli.log](baseline-cli.log) |
| 기존 키보드 | PASS 36/FAIL 0 | [baseline-tui.log](baseline-tui.log) |
| 기존 마우스·GUI·작은 창·튜토리얼 | 9/6/16/3 통과 | [baseline-mouse.log](baseline-mouse.log) |
| 신규 기능 기존 검사 | 단위 8 + 터미널 4그룹 통과 | [baseline-feature.log](baseline-feature.log) |
| 새 실제 화면 8시나리오 | 7개 문제/불편 관찰 + 7상태에서 크기 변경 56회 정상 복구 | [ui.log](ui.log), [구조화 결과](ui-results.json) |
| 모든 명령 16개 | 목록/설명/옵션(있는 경우)/분석 완료. 자동 실행 없음 확인. 영문/한글 입력 한계 안내 차이 관찰 | [all-command-results.json](all-command-results.json), [all-commands.log](all-commands.log) |
| 모든 등록 옵션 부분집합 | 257개 구성/해제/분석. 명령 자체 실행은 하지 않음 | [core.log](core.log) |
| 고정 시드 무작위 분석 | 50,000개 입력, 총 분석 50,257회. 실행 가능으로 분류한 무작위 입력 1,845개 중 빈 명령 실행 계획 194건 | [core.log](core.log) |
| ASan/UBSan | 위 core 분석 범위에서 오류 보고 없음. 의미 판정 오류 194건은 별도 검출 | [core.log](core.log) |
| 엔진 예외 8회 | FIFO hang, 리다이렉션 단독 입력, 빈 출력 명령의 파일 비우기+자식 SIGSEGV, EOF 이후 기한 누락, 잘못된 CLI 숫자 재현 | [engine.log](engine.log) |
| 데이터 5종 + 빈 데이터 TUI | 잘못된 UTF-8/중복 명령/필드 값은 거부, 빈 DB/키워드만 DB는 검사 성공, 빈 DB TUI SIGSEGV | [data.log](data.log) |

## 재현 스크립트

- [ui-reproduce.py](ui-reproduce.py): 실제 tmux/마우스/키보드 8시나리오. `/src/tests`의 Terminal 도우미 사용, `/src/tests/out/audit-2026-11-14`에 결과 작성.
- [all-command-reproduce.py](all-command-reproduce.py): 모든 명령 UI 흐름과 입력 한도 확인.
- [core-reproduce.c](core-reproduce.c): 선택 부분집합 + xorshift 시드 20261114의 50,000개 입력. 실행 허용 분석만 하고 실행 엔진 호출 없음.
- [data-reproduce.py](data-reproduce.py): 임시 데이터 5종과 빈 데이터 TUI.
- [engine-reproduce.py](engine-reproduce.py): FIFO/빈 명령/EOF/CLI 숫자. 당시 stdin으로 실행한 본문을 저장하고 출처 주석 두 줄만 추가한 사본이다. 저장한 파일 자체를 다시 실행한 결과라고 주장하지 않는다.

이 스크립트는 기존 감사 컨테이너의 `/src`에 이 저장소를 마운트한 조건의 원문이다. 사용자 홈·임의 시스템 경로에서 파괴적 명령을 실행하는 시연으로 사용하지 않는다.
실행 예시(컨테이너 안 `/src`):

```bash
python3 docs/evidence/2026-11-14-hard-use/ui-reproduce.py
python3 docs/evidence/2026-11-14-hard-use/all-command-reproduce.py
python3 docs/evidence/2026-11-14-hard-use/data-reproduce.py
python3 docs/evidence/2026-11-14-hard-use/engine-reproduce.py

gcc -std=c11 -D_DEFAULT_SOURCE -D_XOPEN_SOURCE=600 -g -O1 \
  -fsanitize=address,undefined -fno-omit-frame-pointer -Isrc \
  -o /tmp/esr-audit-core docs/evidence/2026-11-14-hard-use/core-reproduce.c \
  src/cmddb.c src/builder.c src/parser.c src/policy.c src/util.c
ASAN_OPTIONS=detect_leaks=1 /tmp/esr-audit-core
```

UI 검사는 기존 SIGTERM 대상 조회 간섭 때문에 한 번에 하나씩 실행한다. 새 기록은 기존 증거를 덮어쓰지 않고 tests/out에 생성한다.

## 실제 셀 캡처와 이미지

텍스트/ANSI는 실제 tmux 셀이다. 줄 끝 공백과 파일 끝 빈 줄만 정리했다.
PNG는 같은 ANSI를 Windows 글꼴로 옮긴 검토용 이미지다. 실제 사용자 터미널 폰트/IME 검증이 아니다.

- 검색 목적 손실: [검색](keyword-search.txt), [가져오기](keyword-import.txt).
- 숫자 옵션 손실: [창](head-numeric-import.txt), [적용 후](head-numeric-applied.txt), [PNG](head-numeric-import.png).
- 확인 창: [이전](confirm-before.txt), [PgDn](confirm-after-pgdn.txt), [휠](confirm-after-wheel.txt), [PNG](confirm-before.png).
- 과거 분석 잔존: [셀](stale-flow.txt), [PNG](stale-flow.png).
- 긴 출력: [간단 결과 전체 페이지](long-output-simple-all.txt), [자세한 결과 전체 페이지](long-output-detail-all.txt).
- 빈 검색/옵션: [빈 검색](empty-search-old-results.txt), [pwd F3](pwd-empty-options.txt).
- 작은 창 복구: [검색](resize-search.txt), [옵션 편집 값 보존](resize-options.txt), 56회 행렬은 [ui-results.json](ui-results.json).
- 입력 한도: [영문](ascii-limit.txt), [한글](hangul-limit.txt).

## 감사 도구에서 있었던 문제

Docker 엔진이 처음 꺼져 있어 실행이 안 됐고, 엔진 준비 후 실제 검사를 수행했다. 제품 오류로 세지 않았다.
core 감사 초안이 `ExecPlan`에 없는 `argv` 필드를 참조해 컴파일에 실패했다. 실제 `nwords/words` 필드로 감사 코드만 고치고 `_XOPEN_SOURCE`를 지정한 뒤 실행했다. 실패는 도구 출력에서 확인했으며 원본 실패 로그를 소급 생성하지 않았다.
코드 리뷰 중 값 받는 긴 옵션 후보는 cmddb의 명시적 거부 조건을 확인해 기각했다. 결함 목록에 포함하지 않았다.

원격 GitHub나 제품 코드를 변경하지 않은 감사다. 실제 IME, 모든 OS/권한/파일시스템/장시간 조합을 전부 검증했다는 주장은 하지 않는다.
