/*
 * runner.h - 명령 실행 엔진 (pipe, fork, dup2, close, execvp, poll, waitpid)
 *
 * 단일 명령 또는 파이프 하나로 연결된 두 명령만 실행한다.
 * 셸(system, sh -c)을 쓰지 않고, 이미 나눈 단어 목록을 execvp에 직접 넘긴다.
 */
#ifndef ESR_RUNNER_H
#define ESR_RUNNER_H

#include <stddef.h>
#include <time.h>
#include <sys/types.h>
#include "common.h"

/* 실행 계획: parser가 "실행해도 된다"고 판정한 뒤에만 채운다.
 * 포인터 없이 고정 크기 배열만 써서 구조체를 복사해도 안전하다. */
typedef struct {
    int ncmds;                                   /* 1 또는 2 */
    int nwords[MAX_PIPELINE_CMDS];
    char words[MAX_PIPELINE_CMDS][MAX_WORDS_PER_CMD][MAX_WORD_BYTES];
    /* 리다이렉션 (빈 문자열이면 없음). 파일은 해당 자식이 fork 후 직접 연다. */
    char in_file[MAX_WORD_BYTES];   /* < : 첫 명령의 표준 입력 (없으면 /dev/null) */
    char out_file[MAX_WORD_BYTES];  /* > 또는 >> : 마지막 명령의 표준 출력 (없으면 결과 수집 통로) */
    /* Identity shown at analysis/confirmation; checked before truncating. */
    int guard_output, output_existed;
    dev_t output_dev;
    ino_t output_ino;
    off_t output_size;
    struct timespec output_ctime, output_mtime;
    int  out_append;                /* 1 = >> (끝에 덧붙임), 0 = > (내용을 지우고 덮어씀) */
} ExecPlan;

/* 한 출력 통로에서 읽은 내용 */
typedef struct {
    char  *data;        /* 보관한 내용 (최대 keep_max 바이트) */
    size_t len;         /* 보관한 바이트 수 */
    size_t total;       /* 실제로 읽은 전체 바이트 수 (버린 것 포함) */
    long   newlines;    /* 읽은 전체 내용의 줄바꿈 개수 */
    int    truncated;   /* 보관 한도를 넘어 일부를 버렸는가 */
} Capture;

/* exec가 성공했는지 부모가 확인한 결과 */
typedef enum {
    EXEC_NOT_TRIED,  /* fork 하지 못함 */
    EXEC_OK,         /* 보고 통로가 오류 없이 닫힘 -> dup2, exec 성공으로 판단 */
    EXEC_FAILED,     /* 자식이 보고 통로로 실패를 알려 옴 */
    EXEC_UNCONFIRMED /* 보고 통로를 읽다가 문제가 생겨 확인하지 못함 */
} ExecCheck;

/* 자식이 exec 전에 실패한 단계 */
typedef enum {
    STAGE_NONE = 0,
    STAGE_OPEN_DEVNULL,  /* /dev/null 열기 */
    STAGE_OPEN_INPUT,    /* < 입력 파일 열기 */
    STAGE_OPEN_OUTPUT,   /* > 또는 >> 출력 파일 열기 */
    STAGE_DUP2,          /* dup2 */
    STAGE_EXEC,          /* execvp */
    STAGE_PROCESS_GROUP  /* setpgid */
} FailStage;

typedef struct {
    pid_t pid;            /* fork() 반환값 (부모가 기록). -1이면 만들지 못함 */
    ExecCheck exec_check;
    FailStage fail_stage;
    int   fail_errno;     /* 자식이 보고한 errno */
    int   reaped;         /* waitpid로 회수했는가 */
    int   exited;         /* 정상 종료(exit) */
    int   exit_code;
    int   signaled;       /* 시그널로 종료 */
    int   signo;
    int   killed_by_esr;  /* ESR이 중지, 시간 초과, 정리를 위해 종료 신호를 보냈는가 */
    Capture err;          /* 이 명령의 표준 오류 */
    int   fd_err[2];      /* 기록용: 부모가 pipe() 직후 받은 오류 통로 fd 번호 */
    int   fd_report[2];   /* 기록용: exec 보고 통로 fd 번호 */
} ProcRecord;

typedef struct {
    int ncmds;
    ProcRecord proc[MAX_PIPELINE_CMDS];
    Capture out;          /* 마지막 명령의 표준 출력 */
    int fd_out[2];        /* 기록용: 결과 수집 통로 fd 번호 */
    int fd_link[2];       /* 기록용: 명령 연결 파이프 fd 번호 (파이프가 없으면 -1) */
    int timed_out;
    int cancelled;        /* 사용자가 실행을 중지했는가 */
    int timeout_sec;
    int setup_failed;     /* pipe/fork 등 부모 쪽 준비 과정 실패 */
    char setup_error[256];
    long long elapsed_ms;
} RunResult;

/* 실행한다. 반환값: 0 = 실행을 끝까지 진행함(자식의 성공/실패와 무관),
 *                   -1 = 준비 과정 실패 (res->setup_error 참고)
 * 어느 경우든 만든 자식은 모두 회수하고, 연 fd는 모두 닫은 뒤 돌아온다. */
int  runner_run(const ExecPlan *plan, int timeout_sec, RunResult *res);
/* 콜백은 실행 중 수집한 출력에 접근할 수 있다. 0이면 계속, 다른 값이면 중지한다.
 * 캡처 버퍼는 다음 콜백 전에 이동할 수 있으므로 포인터를 보관하지 않는다.
 * 중지 요청 이후에도 정리 중 화면 갱신을 위해 콜백을 호출할 수 있다.
 * 자식 자동 회수(SIG_IGN / SA_NOCLDWAIT)가 설정되면 준비 오류를 반환한다.
 * 실행 중 콜백이나 다른 코드가 자식을 회수하거나 SIGCHLD 설정을 바꾸면 안 된다. */
typedef int (*RunProgress)(const RunResult *res, void *context);
int runner_run_live(const ExecPlan *plan, int timeout_sec, RunResult *res,
                    RunProgress progress, void *context);
void runner_free(RunResult *res);

const char *fail_stage_name(FailStage st);
const char *signal_name_ko(int signo);

#endif
