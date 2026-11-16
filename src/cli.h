/*
 * cli.h - 텍스트 모드 (자동 테스트와 화면 없이 확인할 때 사용)
 *
 * 화면(ui.c)과 같은 view.c 함수로 만든 내용을 그대로 출력한다.
 */
#ifndef ESR_CLI_H
#define ESR_CLI_H

#include "cmddb.h"
#include "policy.h"

typedef enum {
    CLI_NONE,
    CLI_SEARCH, CLI_SHOW, CLI_EXPLAIN, CLI_RUN, CLI_FLOW,
    CLI_CHECK, CLI_LIST,
    CLI_EX_CMD, CLI_EX_OUT, CLI_EX_FILE, CLI_EX_IN
} CliAction;

typedef struct {
    CliAction action;
    const char *arg;
    int yes;          /* --yes: 확인이 필요한 명령도 실행 */
    int strict;       /* --strict: command failures and stderr for callers */
    int raw;          /* --raw: 실행한 명령의 표준 출력만 그대로 출력 */
    int repeat;       /* --repeat N: 같은 명령을 N번 실행하고 fd/자식 정리 확인 */
    int timeout_sec;
} CliOptions;

/* 반환값은 프로세스 종료 코드:
 * 0 정상, 1 사용법/데이터 오류, 2 실행 불가 판정, 3 확인 필요(실행 안 함), 4 실행 준비 실패 */
int cli_main(const CommandDB *db, const AllowList *al, const CliOptions *opt);

#endif
