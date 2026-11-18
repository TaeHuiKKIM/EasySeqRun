/* Exercises the real live engine without a terminal or shell. */
#include "runner.h"
#include "util.h"

#include <assert.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int cancel_after_output(const RunResult *res, void *context)
{
    int *seen = context;
    if (res->out.data && strstr(res->out.data, "stdout ready") &&
        res->proc[0].err.data && strstr(res->proc[0].err.data, "producer ready")) {
        assert(getpgid(res->proc[0].pid) == res->proc[0].pid);
        assert(getpgid(res->proc[1].pid) == res->proc[0].pid);
        assert(getpgrp() != res->proc[0].pid);
        *seen = 1;
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "producer") == 0) {
        signal(SIGTERM, SIG_IGN);
        fputs("producer ready\n", stderr);
        puts("pipe ready");
        fflush(stdout);
        for (;;) pause();
    }
    if (argc == 2 && strcmp(argv[1], "consumer") == 0) {
        signal(SIGTERM, SIG_IGN);
        char line[40];
        if (!fgets(line, sizeof line, stdin))
            return 1;
        puts("stdout ready");
        fflush(stdout);
        for (;;) pause();
    }

    ExecPlan plan = {0};
    plan.ncmds = 2;
    plan.nwords[0] = plan.nwords[1] = 2;
    strcpy(plan.words[0][0], "/proc/self/exe");
    strcpy(plan.words[1][0], "/proc/self/exe");
    strcpy(plan.words[0][1], "producer");
    strcpy(plan.words[1][1], "consumer");

    RunResult result;
    int seen = 0;
    int before = count_open_fds();
    assert(runner_run_live(&plan, 3, &result, cancel_after_output, &seen) == 0);
    assert(seen && result.cancelled && !result.timed_out && !result.setup_failed);
    assert(result.elapsed_ms < 2500);
    assert(result.out.data && strstr(result.out.data, "stdout ready"));
    for (int i = 0; i < 2; i++) {
        assert(result.proc[i].reaped);
        assert(result.proc[i].signaled && result.proc[i].signo == SIGKILL);
    }
    assert(waitpid(-1, NULL, WNOHANG) == -1 && errno == ECHILD);
    assert(before == count_open_fds());
    runner_free(&result);
    puts("PASS live stdout and stderr, group cancellation, escalation, fd and child cleanup");

    /* A new invocation must work normally after cancellation. The nonleader
     * can join even if the first command exits before it runs. */
    plan.nwords[0] = plan.nwords[1] = 1;
    strcpy(plan.words[0][0], "true");
    strcpy(plan.words[1][0], "cat");
    seen = 0;
    assert(runner_run_live(&plan, 3, &result, cancel_after_output, &seen) == 0);
    assert(!seen && !result.cancelled && !result.timed_out);
    for (int i = 0; i < 2; i++)
        assert(result.proc[i].reaped && result.proc[i].exited && result.proc[i].exit_code == 0);
    assert(waitpid(-1, NULL, WNOHANG) == -1 && errno == ECHILD);
    assert(before == count_open_fds());
    runner_free(&result);
    puts("PASS next pipeline runs normally after cancellation");

    /* An auto-reaped group leader can no longer reserve its PID. */
    struct sigaction original, automatic = {0};
    assert(sigaction(SIGCHLD, NULL, &original) == 0);
    assert(sigemptyset(&automatic.sa_mask) == 0);
    for (int mode = 0; mode < 2; mode++) {
        automatic.sa_handler = mode == 0 ? SIG_IGN : SIG_DFL;
        automatic.sa_flags = mode == 0 ? 0 : SA_NOCLDWAIT;
        assert(sigaction(SIGCHLD, &automatic, NULL) == 0);
        assert(runner_run_live(&plan, 3, &result, cancel_after_output, &seen) == -1);
        assert(result.setup_failed && strstr(result.setup_error, "SIGCHLD"));
        assert(result.proc[0].pid == -1 && result.proc[1].pid == -1);
        assert(count_open_fds() == before);
        runner_free(&result);
    }
    assert(sigaction(SIGCHLD, &original, NULL) == 0);
    puts("PASS live run rejects automatic SIGCHLD reaping before fork");
}
