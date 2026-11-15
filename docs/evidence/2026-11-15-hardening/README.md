# 2026-11-15 14항목 수정 검증

- 기준 main: `53f175d494bf92522576d6047850c8724d06e6f1` + 이 증거를 함께 커밋한 수정 소스.
- 실행자/기록: Codex(AI). 엔진 구현과 별도 엔진/전체 소스 리뷰를 구분해 기록했다. 실제 팀원 이해 확인/네이티브 Ubuntu IME 검증은 아니다.
- 환경: Ubuntu 24.04.5 Docker, GCC 13.3, ncursesw, tmux 3.4, C.UTF-8. 테스트는 임시 파일/허용 목록/프로세스 그룹만 사용했다.
- [소스 SHA-256](source-hashes.json)과 [14항목 해결 표](../../troubleshooting/2026-11-15-hardening-fixes.md)를 함께 확인한다.

## 최종 검사

| 실행 | 결과 | 로그 |
| --- | --- | --- |
| `make` | 경고 없음 | [build](build.log) |
| `make test` | 실행 PASS 214/FAIL 0/SKIP 0, 예시 PASS 15/FAIL 0(pwd 예시 없음), 기존 단위 8그룹 통과 | [cli](cli.log) |
| `make tui-test` | PASS 36/FAIL 0 | [tui](tui.log) |
| `make mouse-test` | 마우스 9/GUI 6/작은 창 16/튜토리얼 3 통과 | [mouse](mouse.log) |
| `make feature-test` | 기존 C 8그룹 + 실제 터미널 4그룹 통과 | [feature](feature.log) |
| `make hardening-test` | 엔진 7그룹 + UI 8개 통과. 직접 runner 잘못된 계획 9종 포함 | [hardening](hardening.log) |
| ASan/UBSan core 분석 | 옵션 257조합 + 무작위 50,000개 = 50,257회. 빈 명령 계획 **0건**, 메모리 오류 보고 없음 | [core](core-sanitizers.log) |

원본 자동 검사는 원래 소스 상태에서 먼저 통과시켰고, UI 문맥 리뷰 수정 후 해당 UI/마우스/feature/hardening 검사를 순차 재실행했다.
CLI 실행/파서/엔진 코드는 첫 전체 CLI 검사 이후 바뀌지 않았다. 이후 수정은 UI의 검색 문맥 조건과 튜토리얼 검사 fixture다.

## RED → GREEN 및 중간 실패

- [엔진 RED](engine-red.log): 6그룹 중 결함 관련 28개 subtest 실패, 기존 호환 그룹 통과. [초기 GREEN](engine-initial-green.log): 6그룹 통과. 리뷰 후 [runner 직접 계획 검사](runner-guard.log)를 추가해 9종 계획을 확인했으며 최종 hardening은 총 7그룹이다.
- [UI RED](ui-red.log): 8개 모두 실패. [초기 GREEN](ui-initial-green.log): 8개 통과.
- [리뷰 문맥 RED](context-red.log): 이전 같은 이름 명령이 선택 예시를 덮음. [GREEN](context-green.log): 명시적 검색 예시를 우선해 해결. 최종 UI 검사에도 포함했다.
- [튜토리얼 fixture 실패](mouse-tutorial-fixture-failed.log): 검색 명령 보존 후 wc가 input.txt를 읽는데 테스트는 fruits.txt만 만들고 있었다. 실제 sample에는 두 파일이 모두 있다. 테스트에 input.txt와 선택 명령 검증을 추가한 뒤 최종 mouse.log의 튜토리얼 3개 통과. 제품의 검색 선택을 예전 동작으로 되돌리지 않았다.
- 최신 main을 적용하며 문서 목록 2개에서 충돌이 났다. 병합된 연결 원리 기록과 기존 감사 기록의 항목을 모두 보존했다. PowerShell의 stash 이름은 문자열로 인용해 복원했다.

## 독립 리뷰

- [엔진 구현 보고](engine-fixes-report.md): 변경 범위/검증/한계.
- [엔진 리뷰](engine-review-report.md): 차단 문제 없음. 직접 runner 계획 검사 누락은 이후 runner-guard.log와 최종 7그룹으로 보완했다. OS pipe/fork/fcntl 오류 주입 전체를 새로 동적 검증했다는 주장은 하지 않는다.
- [전체 소스 리뷰와 종료 확인](hardening-review-report.md): 검색 문맥 P2를 찾아 RED/GREEN 후 종료. 리뷰어는 소스 검토를 수행했으며 실행은 위 테스트 담당 결과와 구분한다.

## 실제 화면

README의 [검색](../../screenshots/search.jpg)·[옵션](../../screenshots/options.jpg)·[실행](../../screenshots/run.jpg)은 최종 소스 C 프로그램을 Ubuntu에서 실제 실행해 캡처했다.
[촬영 정보](../../screenshots/README.md)에 표준 브라우저 터미널과 원본 JPEG 해시를 명시했다. 예전 ANSI 재렌더 검토용 이미지와 구분한다.
촬영 준비 중 브라우저 viewport override가 화면 비율을 깨뜨려 초기 캡처는 채택하지 않았다. 기본 viewport로 복구하고 터미널 클라이언트 글꼴을 키운 뒤 실제 출력이 보이는 세 화면을 채택했다. 캡처 도구 설정이며 제품 코드는 바꾸지 않았다.

로그/셀 파일에는 줄 끝 공백과 마지막 빈 줄 정리만 적용한다. 성공 로그로 실패를 덮어쓰지 않는다.
전체 OS/권한/파일시스템 조합, 실제 Ubuntu 입력기 조합, 사람 대상 사용성 수치는 미검증이다.
