# 2026-11-16 사용자 감사 개선 검증

기준: 5e879a5 + 이 문서와 함께 커밋되는 수정 소스. 환경: Ubuntu 24.04.5 Docker, GCC/ncursesw/tmux, C.UTF-8. 실행·기록: Codex(AI). [수정/한계](../../troubleshooting/2026-11-16-user-fixes.md), [읽기 전용 독립 리뷰](review.md).

## 검증 구성

- `make user-safety-test`: UI 10종 + CLI 6종, 실제 열린 출력 대상 교체 5종. 느린 단일행 paste, 모달 paste Ctrl+C, 직접 편집 후 옵션 재열기 포함.
- `make test`: 기존 실행·예시·C 단위 검사.
- `make hardening-test`: 이전 14항목 엔진 7그룹/UI 8개.
- `make tui-test`, `make mouse-test`, `make feature-test`: 기존 화면·마우스·작은 창·튜토리얼·검색/옵션. UI 검사 타깃은 순차 실행.
- `strict-check.py`: 기존 기본 반환, strict 명령 실패/grep1/파이프/timeout124/파서거부/null/반복 출력 9종. 이 스크립트는 이번 컨테이너 경로 /src를 사용한다.
- ASan+UBSan: 기존 core-reproduce.c, 257 옵션 조합 + 50,000 무작위 분석. `-g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer`, ASAN_OPTIONS=detect_leaks=1.

## 실패도 함께 보관

- user-safety-red.log: 최초 14개 확인 항목 실패.
- user-safety-green.log: 첫 구현 14개 통과.
- user-fix-review-red.log: 직접 편집 문맥과 /dev/null 추가 회귀 실패.
- user-safety-final.log: UI/CLI 통과 후 C 도우미 로케일 누락으로 DB 로드 실패.
- user-safety-v2.log 및 user-fix-inode-red.log: inode 재사용 가능한 일반 파일 교체 검사 실패.
- user-fix-modal-red.log: 모달 paste Ctrl+C 종료 실패.
- user-fix-cli-ellipsis-failed.log: Unicode 말줄임표로 기존 B3 실패(213 PASS/1 FAIL). ASCII로 수정.
- user-safety-v3.log: ASCII 기호 변경 직전 추가 검사 통과. 최종 결과는 final-pass 로그.

원본 검사 결과는 바꾸지 않고 줄 끝 공백과 마지막 빈 줄만 정리한다. 빌드 v2/v3 로그도 중간 과정으로 보존한다.
실제 사용자 Ubuntu IME, 모든 터미널/파일시스템 경쟁, 팀원의 코드 이해 확인은 미검증. raw 기본 계약과 명령 데이터/허용 정책은 유지했다.

추가 중간 실패: user-fix-mouse-batched-enter-failed.log는 small_window 준비가 명령+Enter 두 번을 한 번에 보내 새 입력 보호에 차단된 기록이다. 분석 확인 후 명시적으로 실행하도록 fixture를 변경했고 작은 창 승인 차단 검증은 유지한다.
검사한 최종 소스 바이트는 [source-hashes.json](source-hashes.json)으로 연결한다.


## 최종 결과

| 검사 | 확인 결과 | 로그 |
| --- | --- | --- |
| 빌드 | 경고 없음 | [build](user-fix-build.log) |
| 새 사용자 안전 검사 | UI/CLI 16개 + 출력 교체 5종 통과 | [user-safety](user-safety-final-pass.log) |
| 기존 실행 | 214 PASS / 0 FAIL, 고정 예시 15개, C 단위 8그룹 | [CLI](user-fix-cli.log) |
| 이전 14항목 | 엔진 7그룹 + UI 8개 통과 | [hardening](user-fix-hardening.log) |
| 기존 화면 | 36 PASS / 0 FAIL | [TUI](user-fix-tui.log) |
| 마우스/GUI/작은 창/튜토리얼 | 9/6/16/3 통과 | [mouse](user-fix-mouse.log) |
| 검색/구성 기능 | C 8그룹 + 실제 조작 4그룹 | [feature](user-fix-feature.log) |
| strict 별도 검사 | 9종 통과 | [strict](user-fix-strict.log) |
| ASan/UBSan | 50,257회 분석, 빈 실행 계획 0건, 오류 보고 없음 | [core](user-fix-core.log) |

최종 제품 소스에서 위 검사를 실행했다. 마지막 실패 이후 변경은 small_window 검사 준비를 명시적 실행 조작으로 바꾼 것으로, 제품 소스는 그대로다. mouse와 feature를 이어서 재실행했다.
