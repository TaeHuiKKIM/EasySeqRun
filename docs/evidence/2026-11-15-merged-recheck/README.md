# 2026-11-15 병합본 재확인

- 검사 소스: `53f175d494bf92522576d6047850c8724d06e6f1` (원격 main, PR #1 병합 커밋).
- 비교 소스: `3e282e33ada44b344f49bd1b5728eb87cda21a08` (11월 14일 감사 기준).
- PR: [4단계 연결 원리 자세히 읽기 간소화](https://github.com/TaeHuiKKIM/EasySeqRun/pull/1), 병합 시각 2026-11-14 12:59:10 KST.
- 실행/판정/기록: Codex(AI). 실제 팀원/Ubuntu IME 검증이 아니다.
- 환경: 같은 Ubuntu 24.04.5 Docker, GCC, ncursesw, tmux, C.UTF-8.
- 원래 체크아웃의 미커밋 감사 문서는 그대로 두고, 정확한 SHA를 git archive로 추출해 컨테이너 `/tmp/esr-recheck-53f175d`에서 빌드했다. 소스 수정 없이 재현했다.

## 결과

[항목별 판단](../../troubleshooting/2026-11-15-merged-audit-recheck.md): 기존 F01–F14 중 해결되어 미해결 목록에서 뺄 항목은 0개다.
연결 원리 상세의 설명량·내부 통로 노출·o/d 전환은 별도로 개선 확인했다. 이는 기존 14항목의 결함 수정과 구분한다.

| 자료 | 확인한 것 |
| --- | --- |
| [metadata.json](metadata.json), [merged-source-diff.json](merged-source-diff.json) | 검사 커밋/격리 경로/기준과 변경. runner/parser/builder/cmddb/main/doc는 바이트 동일 확인 |
| [build.log](build.log) | 최신 소스 실제 빌드, 경고 없음 |
| [engine.log](engine.log) | F01/F02/F09/F10 재현. FIFO 2.514초 외부 중단, 명령 없는 출력 파일 0바이트+자식 SIGSEGV, 1초 제한 helper가 3.003초 후 성공, 숫자 오류 허용 |
| [data.log](data.log) | F08 빈 DB check 성공 뒤 화면 SIGSEGV(139). 잘못된 UTF-8/중복/필드 값은 거부 |
| [ui.log](ui.log), [ui-results.json](ui-results.json) | F03–F07/F11/F12 재현. 크기 변경 56회 정상 복구도 재확인 |
| [all-commands.log](all-commands.log), [all-command-results.json](all-command-results.json) | 16개 명령의 설명/옵션/분석 흐름, F13 영문/한글 한도 안내 차이 재현 |
| [merged-flow.log](merged-flow.log), [상세 셀](merged-flow-detail.txt), [전체 탐색](merged-flow-all.txt) | 새 상세 설명/내부 통로 숨김/o·d 전환 실제 통과 |
| [stale-flow.txt](stale-flow.txt), [confirm-after-pgdn.txt](confirm-after-pgdn.txt) | F07/F06은 새 화면에서도 남음 |

## 재현 방법과 범위

이전 [감사 스크립트](../2026-11-14-hard-use/README.md)의 engine/ui/data/all-command 재현을 재사용했다.
원문에서 `/src`만 정확한 최신 소스 경로 `/tmp/esr-recheck-53f175d`로 바꾸고 결과 폴더 날짜와 로그 경로를 바꿔 실행했다. 판단 조건과 임시 파일/프로세스 그룹 정리 로직은 동일하다.
새 설명 화면 성공 검사는 [merged-flow-reproduce.py](merged-flow-reproduce.py)에 보존한다.
엔진/데이터 검사 후 UI 검사들은 순차 실행했다. 실제 사용자 파일을 사용하지 않았다.
텍스트 로그/셀은 줄 끝 공백과 끝 빈 줄만 정리한다.

이번에는 이전의 전체 5만 무작위 검사와 모든 make 회귀 타깃을 다시 돌리지 않았다. 기존 14항목의 수정 여부 대조와 병합된 설명 화면 조작에 맞춰 검증했다.
실제 사용자 Ubuntu IME, 다른 OS/터미널/권한 조합 전체 검증이나 제품 수정·푸시는 하지 않았다.
