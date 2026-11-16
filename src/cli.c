/*
 * cli.c - 텍스트 모드
 */
#include "cli.h"
#include "common.h"
#include "doc.h"
#include "parser.h"
#include "runner.h"
#include "util.h"
#include "view.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static void print_doc(const Doc *d)
{
    for (int i = 0; i < d->n; i++)
        printf("%s\n", d->lines[i].text);
}

/* 이 프로세스에 회수하지 않은 자식이 남았는지 확인한다.
 * waitpid(-1, WNOHANG)가 ECHILD로 실패하면 자식이 하나도 없다는 뜻이다. */
static const char *leftover_children(void)
{
    int st;
    pid_t r = waitpid(-1, &st, WNOHANG);
    if (r < 0 && errno == ECHILD)
        return "없음";
    if (r == 0)
        return "있음 (아직 실행 중인 자식)";
    return "있음 (회수하지 않은 좀비가 있었음)";
}

static int find_cmd_or_fail(const CommandDB *db, const char *name)
{
    int i = cmddb_command_index(db, name);
    if (i < 0)
        fprintf(stderr, "esr: 등록되지 않은 명령: %s\n", name);
    return i;
}

static int do_run(const CommandDB *db, const AllowList *al, const CliOptions *opt)
{
    static Analysis a;   /* 크기가 커서 정적 영역에 둔다 */
    analyze_command(db, al, opt->arg, &a);

    Doc d;
    doc_init(&d);
    if (!opt->raw) {
        view_analysis(&d, &a);
        print_doc(&d);
    }
    if (!a.can_run) {
        if (opt->raw && opt->strict) {
            if (a.fatal) fprintf(stderr, "esr: %s\n", a.fatal_msg);
            for (int i = 0; i < a.nreasons; i++) fprintf(stderr, "esr: %s\n", a.reasons[i]);
        }
        doc_free(&d);
        return 2;
    }
    if (a.needs_confirm) {
        if (!opt->raw) {
            printf("\n");
            view_confirm(&d, &a);
            print_doc(&d);
        }
        if (!opt->yes) {
            printf("확인이 필요한 명령이라 실행하지 않았습니다. (텍스트 모드에서는 --yes 로 확인)\n");
            doc_free(&d);
            return 3;
        }
        if (!opt->raw)
            printf("(--yes 옵션으로 확인함)\n");
    }

    char cwd[PATH_MAX];
    if (!getcwd(cwd, sizeof cwd))
        copy_str(cwd, sizeof cwd, "(알 수 없음)");

    int repeat = opt->repeat > 0 ? opt->repeat : 1;
    int fds_before = count_open_fds();
    RunResult r;
    memset(&r, 0, sizeof r);
    int rc = 0;
    for (int k = 0; k < repeat; k++) {
        if (k > 0)
            runner_free(&r);
        if (k > 0) {
            analyze_command(db, al, opt->arg, &a);
            if (!a.can_run) { doc_free(&d); return 2; }
        }
        rc = runner_run(&a.plan, opt->timeout_sec, &r);
    }
    int fds_after = count_open_fds();

    if (opt->raw) {
        if (r.out.len > 0)
            fwrite(r.out.data, 1, r.out.len, stdout);
        if (r.out.truncated)
            fprintf(stderr, "esr: 출력이 보관 한도를 넘어 일부만 출력했습니다\n");
    } else {
        doc_clear(&d);
        view_result(&d, db, &a, &r, cwd);
        print_doc(&d);
        printf("\n");
        view_flow(&d, &a, &r, 0);
        print_doc(&d);
        printf("\n[정리 확인] 실행 %d회, ESR의 열린 fd: 실행 전 %d개, 실행 후 %d개, "
               "회수하지 않은 자식: %s\n",
               repeat, fds_before, fds_after, leftover_children());
    }
    int status = rc == 0 ? 0 : 4;
    if (opt->strict) {
        for (int i = 0; i < r.ncmds; i++) {
            const ProcRecord *p = &r.proc[i];
            if (opt->raw && p->err.len) fwrite(p->err.data, 1, p->err.len, stderr);
            if (opt->raw && p->exec_check == EXEC_FAILED)
                fprintf(stderr, "esr: %s: %s\n", fail_stage_name(p->fail_stage), strerror(p->fail_errno));
            if (p->exited && p->exit_code) status = p->exit_code;
            else if (p->signaled) status = 128 + p->signo;
        }
        if (r.timed_out) {
            status = 124;
            if (opt->raw) fprintf(stderr, "esr: 시간 제한으로 종료했습니다.\n");
        }
        if (r.setup_failed) { status = 4; if (opt->raw) fprintf(stderr, "esr: %s\n", r.setup_error); }
    }
    runner_free(&r);
    doc_free(&d);
    return status;
}

int cli_main(const CommandDB *db, const AllowList *al, const CliOptions *opt)
{
    Doc d;
    doc_init(&d);
    int rc = 0;
    int idx;

    switch (opt->action) {
    case CLI_SEARCH: {
        SearchOutput so;
        SearchItem items[MAX_SEARCH_ITEMS];
        cmddb_search(db, opt->arg, &so);
        int n = view_search(&d, db, &so, opt->arg, items, 0);
        print_doc(&d);
        rc = n > 0 ? 0 : 2;
        break;
    }
    case CLI_SHOW:
        if ((idx = find_cmd_or_fail(db, opt->arg)) < 0)
            return 1;
        view_command(&d, db, idx, al);
        print_doc(&d);
        break;
    case CLI_EXPLAIN: {
        static Analysis a;
        analyze_command(db, al, opt->arg, &a);
        view_analysis(&d, &a);
        print_doc(&d);
        rc = a.can_run ? 0 : 2;
        break;
    }
    case CLI_FLOW: {
        static Analysis a;
        analyze_command(db, al, opt->arg, &a);
        view_flow(&d, &a, NULL, 1);
        print_doc(&d);
        break;
    }
    case CLI_RUN:
        rc = do_run(db, al, opt);
        break;
    case CLI_CHECK:
        printf("명령어 %d개, 키워드 %d개, 실행 허용 %d개를 읽었습니다.\n",
               db->ncmds, db->nkws, al->n);
        if (al->ignored[0])
            printf("허용 목록에 있지만 코드에서 막아 무시한 명령: %s\n", al->ignored);
        break;
    case CLI_LIST:
        for (int i = 0; i < db->ncmds; i++)
            printf("%s\n", db->cmds[i].name);
        break;
    case CLI_EX_CMD:
    case CLI_EX_OUT:
    case CLI_EX_FILE:
    case CLI_EX_IN: {
        if ((idx = find_cmd_or_fail(db, opt->arg)) < 0)
            return 1;
        const ExampleInfo *x = &db->cmds[idx].ex;
        if (!db->cmds[idx].has_example)
            return 1;
        if (opt->action == CLI_EX_CMD)
            printf("%s\n", x->cmd);
        else if (opt->action == CLI_EX_FILE && x->file)
            printf("%s\n", x->file);
        else if (opt->action == CLI_EX_IN)
            for (int i = 0; i < x->nin; i++)
                printf("%s\n", x->in[i]);
        else if (opt->action == CLI_EX_OUT)
            for (int i = 0; i < x->nout; i++)
                printf("%s\n", x->out[i]);
        break;
    }
    case CLI_NONE:
        break;
    }
    doc_free(&d);
    return rc;
}
