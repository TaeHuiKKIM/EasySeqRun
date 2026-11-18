/*
 * runner.c - 명령 실행 엔진
 *
 * cat input.txt | wc -l 을 실행할 때 만드는 통로(파이프)는 모두 4종류다.
 *
 *   이름                 쓰는 쪽(자식의 fd)       읽는 쪽
 *   ------------------   ----------------------   ---------------------
 *   명령 연결 파이프     cat 의 표준 출력(1)      wc 의 표준 입력(0)
 *   결과 수집 통로       wc 의 표준 출력(1)       ESR(부모)
 *   오류 통로 x 2        각 명령의 표준 오류(2)   ESR(부모)
 *   exec 보고 통로 x 2   자식 (exec 실패 시에만)  ESR(부모)
 *
 * 첫 명령의 표준 입력은 /dev/null(항상 비어 있는 입력)에 연결한다.
 * 이 초안은 실행 중인 명령에 키보드 입력을 넘겨주지 않는다.
 *
 * 리다이렉션이 있으면 해당 자식이 fork 후 직접 파일을 열어(open) 연결한다.
 *   sort < numbers.txt | head -n 3 > top.txt
 *     자식 1(sort): open("numbers.txt", 읽기)          -> dup2 -> 표준 입력(0)
 *     자식 2(head): open("top.txt", 쓰기|만들기|비우기) -> dup2 -> 표준 출력(1)
 * 이때 결과 수집 통로는 그대로 만들지만, 마지막 명령의 표준 출력이 파일로
 * 가므로 부모는 그 통로에서 아무것도 받지 않고 바로 EOF를 받는다.
 *
 * 부모가 여러 통로를 동시에 읽어야 하므로 poll()을 쓴다. (아래 4단계 참고)
 */
#include "runner.h"
#include "util.h"

#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

/* 자식이 exec 전에 실패했을 때 부모에게 보내는 내용 */
typedef struct {
    int stage;   /* FailStage */
    int err;     /* errno */
} ExecReport;

/* 부모가 만든 파이프 fd를 한곳에 모아 둔다.
 * 자식은 dup2 후 이 표에 있는 fd를 "전부" 닫으면 되므로 실수가 줄어든다. */
typedef struct {
    int out[2];                       /* 결과 수집 통로 */
    int link[2];                      /* 명령 연결 파이프 */
    int err[MAX_PIPELINE_CMDS][2];    /* 명령별 오류 통로 */
} PipeSet;

/* 파이프 배열에서 [0]이 읽기 끝, [1]이 쓰기 끝이다. */
enum { READ_END = 0, WRITE_END = 1 };

static void close_fd(int *fd)
{
    if (*fd >= 0) {
        close(*fd);
        *fd = -1;
    }
}

static void pipeset_init(PipeSet *ps)
{
    ps->out[0] = ps->out[1] = -1;
    ps->link[0] = ps->link[1] = -1;
    for (int i = 0; i < MAX_PIPELINE_CMDS; i++)
        ps->err[i][0] = ps->err[i][1] = -1;
}

static void pipeset_close_all(PipeSet *ps)
{
    close_fd(&ps->out[0]);
    close_fd(&ps->out[1]);
    close_fd(&ps->link[0]);
    close_fd(&ps->link[1]);
    for (int i = 0; i < MAX_PIPELINE_CMDS; i++) {
        close_fd(&ps->err[i][0]);
        close_fd(&ps->err[i][1]);
    }
}

static void capture_append(Capture *c, const char *buf, size_t n, size_t keep_max)
{
    for (size_t i = 0; i < n; i++)
        if (buf[i] == '\n')
            c->newlines++;
    c->total += n;

    size_t room = (c->len < keep_max) ? keep_max - c->len : 0;
    size_t keep = (n < room) ? n : room;
    if (keep < n)
        c->truncated = 1;  /* 보관 한도를 넘은 부분은 읽기만 하고 버린다 */
    if (keep == 0)
        return;
    c->data = xrealloc(c->data, c->len + keep + 1);
    memcpy(c->data + c->len, buf, keep);
    c->len += keep;
    c->data[c->len] = '\0';
}

/* ------------------------------------------------------------------ */
/* 자식 프로세스 쪽                                                    */
/* ------------------------------------------------------------------ */

/* 리다이렉션 파일을 열지 못했을 때의 종료 코드 (bash도 1을 쓴다) */
#define EXIT_REDIR_FAILED 1
/* exec 등 그 밖의 준비 실패 종료 코드 (bash의 "명령 없음"과 같은 127) */
#define EXIT_EXEC_FAILED 127
/* > , >> 로 새 파일을 만들 때의 권한. 실제 권한은 umask가 빠진 값 (보통 rw-r--r--) */
#define NEW_FILE_MODE 0644

/* exec 전에 실패하면 이유를 보고 통로에 쓰고 끝낸다.
 * exit()가 아니라 _exit()를 쓰는 이유: 자식은 부모(ESR)의 메모리를 복사한
 * 상태라서 exit()를 부르면 부모의 stdio 버퍼나 ncurses 정리 함수가
 * 자식에서 한 번 더 실행될 수 있다. _exit()는 그런 정리 없이 바로 끝낸다. */
static void report_and_exit(int report_fd, FailStage stage, int exit_code)
{
    ExecReport rep;
    rep.stage = (int)stage;
    rep.err = errno;
    ssize_t w;
    do {
        w = write(report_fd, &rep, sizeof rep);
    } while (w < 0 && errno == EINTR);
    (void)w; /* 쓰기마저 실패하면 더 할 수 있는 일이 없다 */
    _exit(exit_code);
}

/* fork() 후 자식에서만 실행되는 함수. 돌아오지 않는다. */
static void child_setup_and_exec(int idx, const ExecPlan *plan, PipeSet *ps,
                                 int report_wr, char *const argv[])
{
    /* 시그널 설정 되돌리기.
     * "무시(SIG_IGN)" 설정과 막아 둔 시그널 목록은 exec 후에도 이어진다.
     * SIGPIPE가 무시되면 yes | head -1 에서 yes가 끝나지 않을 수 있으므로
     * 기본 동작으로 확실히 되돌린다. */
    signal(SIGPIPE, SIG_DFL);
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, NULL);

    int ncmds = plan->ncmds;
    int is_last = (idx == ncmds - 1);
    int opened_in = -1, opened_out = -1;   /* 이 자식이 직접 연 fd (dup2 후 닫음) */

    /* (1) 표준 입력(0번)을 무엇에 연결할지 정한다.
     *     첫 명령 + "< 파일": 그 파일을 읽기 전용으로 연다
     *     첫 명령         : /dev/null (읽으면 바로 "입력 끝")
     *     둘째 명령       : 명령 연결 파이프의 읽기 끝 */
    int in_fd;
    if (idx == 0 && plan->in_file[0]) {
        in_fd = open(plan->in_file, O_RDONLY | O_NOCTTY);
        if (in_fd < 0)
            report_and_exit(report_wr, STAGE_OPEN_INPUT, EXIT_REDIR_FAILED);
        opened_in = in_fd;
    } else if (idx == 0) {
        in_fd = open("/dev/null", O_RDONLY);
        if (in_fd < 0)
            report_and_exit(report_wr, STAGE_OPEN_DEVNULL, EXIT_EXEC_FAILED);
        opened_in = in_fd;
    } else {
        in_fd = ps->link[READ_END];
    }

    /* (2) 표준 출력(1번)
     *     마지막 명령 + "> 파일" : 쓰기 | 없으면 만들기 | 있으면 내용 비우기(O_TRUNC)
     *     마지막 명령 + ">> 파일": 쓰기 | 없으면 만들기 | 항상 끝에 쓰기(O_APPEND)
     *     마지막 명령            : 결과 수집 통로 (ESR 화면)
     *     앞 명령                : 명령 연결 파이프의 쓰기 끝
     * O_NOFOLLOW: 마지막 이름이 심볼릭 링크이면 열지 않는다. 분석할 때 링크가
     * 아니었어도 그 사이에 바뀌었을 수 있어서, 여는 순간에 한 번 더 막는다. */
    int out_fd;
    if (is_last && plan->out_file[0]) {
        /* Never truncate until the opened object has passed validation. */
        int flags = O_WRONLY | O_NOCTTY | O_NOFOLLOW | O_NONBLOCK |
                    (plan->out_append ? O_APPEND : 0);
        if (!plan->guard_output) flags |= O_CREAT;
        else if (!plan->output_existed) flags |= O_CREAT | O_EXCL;
        out_fd = open(plan->out_file, flags, NEW_FILE_MODE);
        if (out_fd < 0)
            report_and_exit(report_wr, STAGE_OPEN_OUTPUT, EXIT_REDIR_FAILED);
        opened_out = out_fd;
        struct stat actual, other;
        if (fstat(out_fd, &actual) < 0)
            report_and_exit(report_wr, STAGE_OPEN_OUTPUT, EXIT_REDIR_FAILED);
        if (plan->guard_output && plan->output_existed &&
            (actual.st_dev != plan->output_dev || actual.st_ino != plan->output_ino ||
             actual.st_size != plan->output_size ||
             actual.st_ctim.tv_sec != plan->output_ctime.tv_sec || actual.st_ctim.tv_nsec != plan->output_ctime.tv_nsec ||
             actual.st_mtim.tv_sec != plan->output_mtime.tv_sec || actual.st_mtim.tv_nsec != plan->output_mtime.tv_nsec)) {
            errno = ESTALE;
            report_and_exit(report_wr, STAGE_OPEN_OUTPUT, EXIT_REDIR_FAILED);
        }
        int is_null = !strcmp(plan->out_file, "/dev/null");
        if (!S_ISREG(actual.st_mode) && !(is_null && S_ISCHR(actual.st_mode))) {
            errno = EINVAL;
            report_and_exit(report_wr, STAGE_OPEN_OUTPUT, EXIT_REDIR_FAILED);
        }
        int clash = !is_null && plan->in_file[0] && stat(plan->in_file, &other) == 0 &&
                    actual.st_dev == other.st_dev && actual.st_ino == other.st_ino;
        for (int s = 0; s < plan->ncmds && !clash && !is_null; s++) {
            if (!strcmp(plan->words[s][0], "echo")) continue;
            for (int w = 1; w < plan->nwords[s] && !clash; w++) {
                const char *word = plan->words[s][w];
                clash = word[0] != '-' && stat(word, &other) == 0 &&
                        actual.st_dev == other.st_dev && actual.st_ino == other.st_ino;
            }
        }
        if (clash) {
            errno = EINVAL;
            report_and_exit(report_wr, STAGE_OPEN_OUTPUT, EXIT_REDIR_FAILED);
        }
        if (S_ISREG(actual.st_mode) && !plan->out_append && ftruncate(out_fd, 0) < 0)
            report_and_exit(report_wr, STAGE_OPEN_OUTPUT, EXIT_REDIR_FAILED);
    } else {
        out_fd = is_last ? ps->out[WRITE_END] : ps->link[WRITE_END];
    }
    /* (3) 표준 오류(2번): 이 명령 전용 오류 통로 */
    int err_fd = ps->err[idx][WRITE_END];

    /* dup2(a, b): b번이 a번과 "같은 대상"을 가리키게 만든다.
     * 실행될 프로그램(cat, wc)은 0, 1, 2번만 쓰므로 여기에 연결해 둔다. */
    if (dup2(in_fd, STDIN_FILENO) < 0 ||
        dup2(out_fd, STDOUT_FILENO) < 0 ||
        dup2(err_fd, STDERR_FILENO) < 0)
        report_and_exit(report_wr, STAGE_DUP2, EXIT_EXEC_FAILED);

    /* 0, 1, 2번에 복사가 끝났으므로 원래 번호는 모두 닫는다.
     * 특히 파이프의 "쓰기 끝"이 남아 있으면 읽는 쪽이 입력 끝(EOF)을
     * 영원히 받지 못해 멈출 수 있다. 직접 연 파일도 0번, 1번으로 복사했으니
     * 원래 번호는 닫는다 (닫아도 0번, 1번이 같은 파일을 계속 가리킨다). */
    if (opened_in >= 0)
        close(opened_in);
    if (opened_out >= 0)
        close(opened_out);
    pipeset_close_all(ps);

    /* exec가 성공하면 이 프로세스는 다른 프로그램으로 바뀌므로
     * 다음 줄로 돌아오지 않는다. 돌아왔다면 실패한 것이다. */
    execvp(argv[0], argv);
    report_and_exit(report_wr, STAGE_EXEC, EXIT_EXEC_FAILED);
}

/* ------------------------------------------------------------------ */
/* 부모 프로세스(ESR) 쪽                                               */
/* ------------------------------------------------------------------ */

static int make_pipe(int fds[2], const char *what, RunResult *res)
{
    if (pipe(fds) < 0) {
        snprintf(res->setup_error, sizeof res->setup_error,
                 "pipe() 실패 (%s): %s", what, strerror(errno));
        res->setup_failed = 1;
        fds[0] = fds[1] = -1;
        return -1;
    }
    return 0;
}

/* 감시 중에는 WNOHANG, 강제 종료 후 마지막 정리에서만 0으로 기다린다. */
static void wait_child(ProcRecord *p, int flags)
{
    if (p->pid <= 0 || p->reaped)
        return;
    int status;
    for (;;) {
        pid_t w = waitpid(p->pid, &status, flags);
        if (w == p->pid)
            break;
        if (w < 0 && errno == EINTR)
            continue; /* 시그널 때문에 기다림이 중단됨. 다시 기다린다 */
        return;       /* 예상하지 못한 오류: 회수하지 못한 것으로 남긴다 */
    }
    p->reaped = 1;
    if (WIFEXITED(status)) {
        p->exited = 1;
        p->exit_code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        p->signaled = 1;
        p->signo = WTERMSIG(status);
    }
}

static void signal_live_children(RunResult *res, pid_t group, int signo)
{
    /* 리더의 PID는 마지막 정리까지 회수하지 않는다. 그래야 그룹이 빈 경우에도
     * 같은 숫자가 다른 실행의 프로세스 그룹으로 재사용되지 않는다. */
    int group_sent = group > 0 && kill(-group, signo) == 0;
    for (int i = 0; i < res->ncmds; i++) {
        ProcRecord *p = &res->proc[i];
        /* 아직 회수하지 않은 자식만. 회수 전이므로 PID가 재사용될 걱정이 없다. */
        if (p->pid > 0 && !p->reaped) {
            if (group_sent || kill(p->pid, signo) == 0)
                p->killed_by_esr = 1;
        }
    }
}

/* poll이 읽을 수 있다고 알린 exec 보고 통로에서만 호출한다.
 * 보고 통로의 쓰기 끝에는 FD_CLOEXEC(exec 하면 자동으로 닫힘)를 걸어 두었다.
 *   - exec 성공: 쓰기 끝이 자동으로 닫힘 -> read()가 0(EOF)을 돌려줌
 *   - exec 실패: 자식이 ExecReport를 씀  -> read()가 그 크기를 돌려줌
 * 그래서 "명령이 스스로 127로 끝난 경우"와 "exec 실패"를 구별할 수 있다. */
static void read_exec_report(int report_rd, ProcRecord *p)
{
    ExecReport rep;
    ssize_t n;
    do {
        n = read(report_rd, &rep, sizeof rep);
    } while (n < 0 && errno == EINTR);

    if (n == 0) {
        p->exec_check = p->killed_by_esr ? EXEC_UNCONFIRMED : EXEC_OK;
    } else if (n == (ssize_t)sizeof rep) {
        p->exec_check = EXEC_FAILED;
        p->fail_stage = (FailStage)rep.stage;
        p->fail_errno = rep.err;
    } else {
        p->exec_check = EXEC_UNCONFIRMED;
    }
}

/* 리더를 회수하지 않고 종료 여부만 확인한다. 다른 자식은 즉시 회수한다. */
static int child_still_running(ProcRecord *p, pid_t group)
{
    if (p->pid <= 0 || p->reaped)
        return 0;
    if (p->pid != group) {
        wait_child(p, WNOHANG);
        return !p->reaped;
    }
    siginfo_t status = {0};
    int rc;
    do {
        rc = waitid(P_PID, (id_t)p->pid, &status, WEXITED | WNOHANG | WNOWAIT);
    } while (rc < 0 && errno == EINTR);
    return rc < 0 ? errno != ECHILD : status.si_pid == 0;
}

int runner_run_live(const ExecPlan *plan, int timeout_sec, RunResult *res,
                    RunProgress progress, void *context)
{
    memset(res, 0, sizeof *res);
    res->timeout_sec = timeout_sec;
    res->fd_out[0] = res->fd_out[1] = -1;
    res->fd_link[0] = res->fd_link[1] = -1;
    for (int i = 0; i < MAX_PIPELINE_CMDS; i++) {
        res->proc[i].pid = -1;
        res->proc[i].exec_check = EXEC_NOT_TRIED;
        res->proc[i].fd_err[0] = res->proc[i].fd_err[1] = -1;
        res->proc[i].fd_report[0] = res->proc[i].fd_report[1] = -1;
    }
    long long start = now_ms();

    /* parser 밖에서 호출해도 빈 argv로 파일을 열거나 배열을 넘지 않는다. */
    int valid = plan && plan->ncmds >= 1 && plan->ncmds <= MAX_PIPELINE_CMDS && timeout_sec > 0;
    if (valid) {
        for (int i = 0; i < plan->ncmds; i++)
            if (plan->nwords[i] < 1 || plan->nwords[i] > MAX_WORDS_PER_CMD ||
                !plan->words[i][0][0])
                valid = 0;
    }
    if (!valid) {
        res->setup_failed = 1;
        snprintf(res->setup_error, sizeof res->setup_error, "실행 계획에 유효한 명령이 없습니다.");
        res->elapsed_ms = now_ms() - start;
        return -1;
    }
    if (progress) {
        /* 자동 회수되면 리더의 PID로 프로세스 그룹을 안전하게 식별할 수 없다.
         * 호출자가 정한 시그널 설정은 바꾸지 않고 실행 전에 검사한다. */
        struct sigaction child_action;
        if (sigaction(SIGCHLD, NULL, &child_action) < 0) {
            snprintf(res->setup_error, sizeof res->setup_error,
                     "SIGCHLD 설정 확인 실패: %s", strerror(errno));
        } else if (child_action.sa_handler == SIG_IGN ||
                   (child_action.sa_flags & SA_NOCLDWAIT)) {
            snprintf(res->setup_error, sizeof res->setup_error,
                     "SIGCHLD 자동 회수 설정에서는 실행 중지를 사용할 수 없습니다.");
        }
        if (res->setup_error[0]) {
            res->setup_failed = 1;
            res->elapsed_ms = now_ms() - start;
            return -1;
        }
    }
    res->ncmds = plan->ncmds;
    long long deadline = start + (long long)timeout_sec * 1000;
    int report_rd[MAX_PIPELINE_CMDS];
    for (int i = 0; i < MAX_PIPELINE_CMDS; i++)
        report_rd[i] = -1;

    /* execvp에 넘길 argv 배열 (마지막은 NULL) */
    char *argv[MAX_PIPELINE_CMDS][MAX_WORDS_PER_CMD + 1];
    for (int i = 0; i < plan->ncmds; i++) {
        for (int k = 0; k < plan->nwords[i]; k++)
            argv[i][k] = (char *)plan->words[i][k];
        argv[i][plan->nwords[i]] = NULL;
    }

    pid_t group = 0;
    PipeSet ps;
    pipeset_init(&ps);

    /* ---- 1단계: 통로 만들기 ---- */
    if (make_pipe(ps.out, "결과 수집 통로", res) < 0)
        goto cleanup;
    res->fd_out[0] = ps.out[0];
    res->fd_out[1] = ps.out[1];
    for (int i = 0; i < plan->ncmds; i++) {
        if (make_pipe(ps.err[i], "오류 통로", res) < 0)
            goto cleanup;
        res->proc[i].fd_err[0] = ps.err[i][0];
        res->proc[i].fd_err[1] = ps.err[i][1];
    }
    if (plan->ncmds == 2) {
        if (make_pipe(ps.link, "명령 연결 파이프", res) < 0)
            goto cleanup;
        res->fd_link[0] = ps.link[0];
        res->fd_link[1] = ps.link[1];
    }

    /* ---- 2단계: 명령마다 자식 만들기 ---- */
    for (int i = 0; i < plan->ncmds; i++) {
        ProcRecord *p = &res->proc[i];
        int report[2];
        if (make_pipe(report, "exec 보고 통로", res) < 0)
            break;
        /* 쓰기 끝: exec 성공 시 자동으로 닫히도록. 읽기 끝: 자식에게 필요 없음. */
        p->fd_report[0] = report[0];
        p->fd_report[1] = report[1];
        if (fcntl(report[WRITE_END], F_SETFD, FD_CLOEXEC) < 0 ||
            fcntl(report[READ_END], F_SETFD, FD_CLOEXEC) < 0) {
            snprintf(res->setup_error, sizeof res->setup_error,
                     "fcntl() 실패 (exec 보고 통로): %s", strerror(errno));
            res->setup_failed = 1;
            close(report[0]);
            close(report[1]);
            break;
        }

        pid_t pid = fork();
        if (pid < 0) {
            snprintf(res->setup_error, sizeof res->setup_error,
                     "fork() 실패 (%d번째 명령): %s", i + 1, strerror(errno));
            res->setup_failed = 1;
            close(report[0]);
            close(report[1]);
            break;
        }
        if (pid == 0) {
            /* ===== 여기부터는 자식 프로세스 ===== */
            close(report[READ_END]);
            for (int k = 0; k < i; k++)
                close_fd(&report_rd[k]);
            if (progress && setpgid(0, group) < 0)
                report_and_exit(report[WRITE_END], STAGE_PROCESS_GROUP, EXIT_EXEC_FAILED);
            child_setup_and_exec(i, plan, &ps, report[WRITE_END], argv[i]);
            /* 돌아오지 않음 */
        }
        /* ===== 여기부터는 부모 프로세스 (pid = 자식의 PID) ===== */
        p->pid = pid;
        /* 부모가 쓰기 끝을 닫아야, exec 후 자식 쪽 쓰기 끝이 닫혔을 때 EOF가 온다 */
        close(report[WRITE_END]);
        report_rd[i] = report[READ_END];
        p->exec_check = EXEC_UNCONFIRMED;
        /* 양쪽에서 그룹을 설정해 fork 이후 부모/자식 실행 순서에 의존하지 않는다.
         * EACCES이면 자식이 이미 exec를 성공했고 자식 쪽 설정이 완료된 상태다. */
        if (progress) {
            if (group == 0)
                group = pid;
            if (setpgid(pid, group) < 0 && errno != EACCES) {
                snprintf(res->setup_error, sizeof res->setup_error,
                         "setpgid() 실패: %s", strerror(errno));
                res->setup_failed = 1;
                /* 그룹에 가입하지 못한 이 자식도 반드시 정리한다. */
                if (kill(pid, SIGKILL) == 0)
                    p->killed_by_esr = 1;
                break;
            }
        }
        /* FIFO open도 막힐 수 있으므로 여기서는 보고를 기다리지 않는다.
         * 아래 poll에서 출력과 exec 보고, 자식 종료를 같은 기한으로 감시한다. */
        /* exec가 실패해도 다음 명령은 그대로 실행한다. bash도 파이프라인의
         * 각 명령을 따로 실행하므로, 실제 터미널과 같은 결과를 보여 주기 위해서다. */
    }

    if (res->setup_failed) {
        /* 일부 자식만 만들어졌다면 강제로 끝내고(아래 cleanup에서) 회수한다. */
        signal_live_children(res, group, SIGKILL);
        goto cleanup;
    }

    /* ---- 3단계: 부모는 자식에게 넘긴 끝을 닫는다 ----
     * 부모가 쓰기 끝을 계속 열어 두면, 자식이 모두 끝나도 읽기 쪽에
     * EOF가 오지 않아 아래 읽기 단계가 끝나지 않는다.
     * 명령 연결 파이프는 부모가 전혀 쓰지 않으므로 양쪽 끝을 모두 닫는다.
     * (부모가 읽기 끝을 들고 있으면 wc가 먼저 끝났을 때 cat이 SIGPIPE를
     *  받지 못하고, 쓰기 끝을 들고 있으면 wc가 입력 끝을 알지 못한다.) */
    close_fd(&ps.out[WRITE_END]);
    for (int i = 0; i < plan->ncmds; i++)
        close_fd(&ps.err[i][WRITE_END]);
    close_fd(&ps.link[READ_END]);
    close_fd(&ps.link[WRITE_END]);

    /* ---- 4단계: 출력/exec 보고/자식 종료를 같은 기한으로 감시 (poll) ----
     * 결과 수집 통로 하나와 오류/exec 보고 통로를 동시에 지켜본다.
     * 한 통로만 끝까지 read()로 기다리면, 그동안 다른 통로가 가득 차서
     * (파이프 버퍼는 보통 64KiB) 자식이 쓰기에서 멈추고, 부모는 자식을
     * 기다리는 교착 상태가 될 수 있다. poll은 "지금 읽을 수 있는 통로"를
     * 알려 주므로 준비된 통로부터 조금씩 읽어 모두 비울 수 있다. */
    struct pollfd pfd[1 + 2 * MAX_PIPELINE_CMDS];
    Capture *target[1 + 2 * MAX_PIPELINE_CMDS];
    size_t keep_max[1 + 2 * MAX_PIPELINE_CMDS];
    int *owner_fd[1 + 2 * MAX_PIPELINE_CMDS];
    ProcRecord *report_target[1 + 2 * MAX_PIPELINE_CMDS] = {0};
    int nfds = 0;

    pfd[nfds].fd = ps.out[READ_END];
    target[nfds] = &res->out;
    keep_max[nfds] = STDOUT_KEEP_MAX;
    owner_fd[nfds] = &ps.out[READ_END];
    nfds++;
    for (int i = 0; i < plan->ncmds; i++) {
        pfd[nfds].fd = ps.err[i][READ_END];
        target[nfds] = &res->proc[i].err;
        keep_max[nfds] = STDERR_KEEP_MAX;
        owner_fd[nfds] = &ps.err[i][READ_END];
        nfds++;
    }
    for (int i = 0; i < plan->ncmds; i++) {
        pfd[nfds].fd = report_rd[i];
        owner_fd[nfds] = &report_rd[i];
        report_target[nfds] = &res->proc[i];
        nfds++;
    }
    for (int k = 0; k < nfds; k++)
        pfd[k].events = POLLIN;

    int open_count = nfds;
    long long cancel_deadline = 0;
    long long next_progress = start;
    char buf[READ_CHUNK];

    for (;;) {
        int live_count = 0;
        for (int i = 0; i < res->ncmds; i++)
            live_count += child_still_running(&res->proc[i], group);
        if (open_count == 0 && live_count == 0 && !res->cancelled)
            break;

        long long now = now_ms();
        if (progress && now >= next_progress &&
            now < (res->cancelled ? cancel_deadline : deadline)) {
            res->elapsed_ms = now - start;
            int stop = progress(res, context);
            next_progress = now_ms() + 20;
            if (stop && !res->cancelled) {
                res->cancelled = 1;
                signal_live_children(res, group, SIGTERM);
                cancel_deadline = now_ms() + 150;
            }
        }
        long long remaining = (res->cancelled ? cancel_deadline : deadline) - now_ms();
        if (remaining <= 0) {
            /* 중지 유예를 넘기거나 실행 제한에 도달하면 남은 그룹을 정리한다. */
            res->timed_out = !res->cancelled;
            signal_live_children(res, group, SIGKILL);
            break;
        }
        /* 출력 EOF 뒤 살아 있는 자식도 살핀다. fd가 모두 닫혀도
         * blocking waitpid로 빠지지 않고, 최대 20ms마다 종료를 확인한다. */
        int wait_ms = remaining > 20 ? 20 : (int)remaining;
        int r = poll(pfd, (nfds_t)nfds, wait_ms);
        if (r < 0) {
            if (errno == EINTR)
                continue; /* 화면 크기 변경(SIGWINCH) 등 시그널로 중단됨 */
            snprintf(res->setup_error, sizeof res->setup_error,
                     "poll() 실패: %s", strerror(errno));
            res->setup_failed = 1;
            signal_live_children(res, group, SIGKILL);
            break;
        }
        for (int k = 0; k < nfds; k++) {
            if (pfd[k].fd < 0 || pfd[k].revents == 0)
                continue;
            if (report_target[k]) {
                read_exec_report(pfd[k].fd, report_target[k]);
                close_fd(owner_fd[k]);
                pfd[k].fd = -1;
                open_count--;
                continue;
            }
            /* POLLHUP(쓰는 쪽이 모두 닫힘)도 read()로 확인한다:
             * 남은 데이터가 있으면 읽히고, 없으면 0(EOF)이 나온다. */
            ssize_t n = read(pfd[k].fd, buf, sizeof buf);
            if (n > 0) {
                capture_append(target[k], buf, (size_t)n, keep_max[k]);
            } else if (n == 0 || (errno != EINTR && errno != EAGAIN)) {
                close_fd(owner_fd[k]);  /* EOF 또는 읽기 오류: 이 통로는 끝 */
                pfd[k].fd = -1;         /* poll은 음수 fd를 무시한다 */
                open_count--;
            }
        }
    }

cleanup:
    /* 아직 열려 있는 부모 쪽 fd를 모두 닫는다 (오류 경로 포함). */
    pipeset_close_all(&ps);
    for (int i = 0; i < MAX_PIPELINE_CMDS; i++)
        close_fd(&report_rd[i]);

    /* ---- 5단계: 만든 자식을 하나씩 모두 회수 ----
     * waitpid(pid, ...)는 "그 PID 하나"만 기다린다. 자식이 둘이면 두 번 불러야
     * 둘 다 회수되고, 회수하지 않은 자식은 좀비로 남는다. */
    for (int i = 0; i < res->ncmds; i++)
        wait_child(&res->proc[i], 0);

    res->elapsed_ms = now_ms() - start;
    return res->setup_failed ? -1 : 0;
}

int runner_run(const ExecPlan *plan, int timeout_sec, RunResult *res)
{
    return runner_run_live(plan, timeout_sec, res, NULL, NULL);
}

void runner_free(RunResult *res)
{
    free(res->out.data);
    for (int i = 0; i < MAX_PIPELINE_CMDS; i++)
        free(res->proc[i].err.data);
    memset(res, 0, sizeof *res);
}

const char *fail_stage_name(FailStage st)
{
    switch (st) {
    case STAGE_OPEN_DEVNULL: return "/dev/null 열기";
    case STAGE_OPEN_INPUT:   return "입력 파일 열기(< 의 open)";
    case STAGE_OPEN_OUTPUT:  return "출력 파일 열기(> 또는 >> 의 open)";
    case STAGE_DUP2:         return "dup2";
    case STAGE_EXEC:         return "execvp";
    case STAGE_PROCESS_GROUP: return "프로세스 그룹 지정(setpgid)";
    case STAGE_NONE:         break;
    }
    return "?";
}

const char *signal_name_ko(int signo)
{
    switch (signo) {
    case SIGPIPE: return "SIGPIPE";
    case SIGKILL: return "SIGKILL";
    case SIGTERM: return "SIGTERM";
    case SIGINT:  return "SIGINT";
    case SIGSEGV: return "SIGSEGV";
    case SIGABRT: return "SIGABRT";
    case SIGQUIT: return "SIGQUIT";
    case SIGHUP:  return "SIGHUP";
    }
    return "기타 시그널";
}
