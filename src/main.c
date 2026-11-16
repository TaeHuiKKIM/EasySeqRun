/*
 * main.c - 프로그램 시작: 옵션 읽기, 로케일 확인, 데이터 읽기, 화면/텍스트 모드 선택
 */
#include "cli.h"
#include "cmddb.h"
#include "common.h"
#include "policy.h"
#include "ui.h"
#include "util.h"

#include <fcntl.h>
#include <errno.h>
#include <getopt.h>
#include <langinfo.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef ESR_DATA_DIR
#define ESR_DATA_DIR "data"
#endif

static void usage(FILE *f)
{
    fprintf(f,
        "사용법:\n"
        "  esr [-d 데이터디렉터리] [-a 허용목록파일] [-t 초]      화면 모드\n"
        "\n"
        "텍스트 모드 (테스트용, 화면과 같은 문구를 출력):\n"
        "  esr --search 검색어          한글 키워드 검색\n"
        "  esr --show 명령              명령어 설명과 고정 예시\n"
        "  esr --explain \"명령 줄\"      구성 설명과 판정만\n"
        "  esr --run \"명령 줄\"          분석 후 실행 (실행 결과와 실행 기록 출력)\n"
        "        --yes                  확인이 필요한 명령도 실행\n"
        "        --raw                  실행한 명령의 표준 출력만 그대로 출력\n"
        "        --strict               명령 오류와 종료 상태 전달 (--raw와 함께 사용 가능)\n"
        "        --repeat N             N번 실행한 뒤 fd와 자식 정리 상태 확인\n"
        "  esr --flow \"명령 줄\"         연결 원리 화면 내용 (실행하지 않음)\n"
        "  esr --check                  데이터 파일 검사\n"
        "  esr --list-commands          등록된 명령어 목록\n"
        "  esr --example-cmd|--example-out|--example-file|--example-in 명령\n"
        "\n"
        "기본 데이터 디렉터리: %s\n", ESR_DATA_DIR);
}

/* 0, 1, 2번 fd가 닫힌 채로 시작하면, 나중에 만드는 파이프가 그 번호를 받아
 * 자식의 dup2/close 처리가 꼬일 수 있다. 비어 있으면 /dev/null로 채워 둔다. */
static void ensure_std_fds(void)
{
    for (int fd = 0; fd <= 2; fd++) {
        if (fcntl(fd, F_GETFD) == -1) {
            int n = open("/dev/null", fd == 0 ? O_RDONLY : O_WRONLY);
            if (n >= 0 && n != fd) {
                dup2(n, fd);
                close(n);
            }
        }
    }
}

/* 숫자 일부만 받아들이는 atoi 대신, 부호/공백 없는 십진수 전체를 검사한다. */
static int parse_positive_int(const char *text, int maximum, int *value)
{
    if (!text[0])
        return -1;
    for (const char *p = text; *p; p++)
        if (*p < '0' || *p > '9')
            return -1;
    errno = 0;
    char *end;
    long parsed = strtol(text, &end, 10);
    if (errno == ERANGE || *end || parsed < 1 || parsed > maximum)
        return -1;
    *value = (int)parsed;
    return 0;
}

int main(int argc, char **argv)
{
    ensure_std_fds();

    /* 한글 표시와 글자 폭 계산은 UTF-8 로케일이 있어야 한다 */
    setlocale(LC_ALL, "");
    const char *codeset = nl_langinfo(CODESET);
    if (strcmp(codeset, "UTF-8") != 0) {
        fprintf(stderr,
                "esr: UTF-8 로케일이 아닙니다 (현재 문자 집합: %s).\n"
                "     예: export LANG=C.UTF-8  또는  export LANG=ko_KR.UTF-8 후 다시 실행하세요.\n",
                codeset);
        return 1;
    }

    const char *data_dir = ESR_DATA_DIR;
    const char *allow_path = NULL;
    CliOptions opt;
    memset(&opt, 0, sizeof opt);
    opt.timeout_sec = DEFAULT_TIMEOUT_SEC;

    enum {
        O_SEARCH = 1000, O_SHOW, O_EXPLAIN, O_RUN, O_FLOW, O_CHECK, O_LIST,
        O_EXCMD, O_EXOUT, O_EXFILE, O_EXIN, O_YES, O_RAW, O_REPEAT, O_STRICT
    };
    static const struct option longopts[] = {
        { "search",        required_argument, NULL, O_SEARCH },
        { "show",          required_argument, NULL, O_SHOW },
        { "explain",       required_argument, NULL, O_EXPLAIN },
        { "run",           required_argument, NULL, O_RUN },
        { "flow",          required_argument, NULL, O_FLOW },
        { "check",         no_argument,       NULL, O_CHECK },
        { "list-commands", no_argument,       NULL, O_LIST },
        { "example-cmd",   required_argument, NULL, O_EXCMD },
        { "example-out",   required_argument, NULL, O_EXOUT },
        { "example-file",  required_argument, NULL, O_EXFILE },
        { "example-in",    required_argument, NULL, O_EXIN },
        { "yes",           no_argument,       NULL, O_YES },
        { "strict",        no_argument,       NULL, O_STRICT },
        { "raw",           no_argument,       NULL, O_RAW },
        { "repeat",        required_argument, NULL, O_REPEAT },
        { "help",          no_argument,       NULL, 'h' },
        { NULL, 0, NULL, 0 }
    };

    int c;
    while ((c = getopt_long(argc, argv, "d:a:t:h", longopts, NULL)) != -1) {
        switch (c) {
        case 'd': data_dir = optarg; break;
        case 'a': allow_path = optarg; break;
        case 't':
            if (parse_positive_int(optarg, 600, &opt.timeout_sec) < 0) {
                fprintf(stderr, "esr: -t 는 1~600초입니다\n");
                return 1;
            }
            break;
        case 'h': usage(stdout); return 0;
        case O_SEARCH:  opt.action = CLI_SEARCH;  opt.arg = optarg; break;
        case O_SHOW:    opt.action = CLI_SHOW;    opt.arg = optarg; break;
        case O_EXPLAIN: opt.action = CLI_EXPLAIN; opt.arg = optarg; break;
        case O_RUN:     opt.action = CLI_RUN;     opt.arg = optarg; break;
        case O_FLOW:    opt.action = CLI_FLOW;    opt.arg = optarg; break;
        case O_CHECK:   opt.action = CLI_CHECK;   break;
        case O_LIST:    opt.action = CLI_LIST;    break;
        case O_EXCMD:   opt.action = CLI_EX_CMD;  opt.arg = optarg; break;
        case O_EXOUT:   opt.action = CLI_EX_OUT;  opt.arg = optarg; break;
        case O_EXFILE:  opt.action = CLI_EX_FILE; opt.arg = optarg; break;
        case O_EXIN:    opt.action = CLI_EX_IN;   opt.arg = optarg; break;
        case O_YES:     opt.yes = 1; break;
        case O_STRICT:  opt.strict = 1; break;
        case O_RAW:     opt.raw = 1; break;
        case O_REPEAT:
            if (parse_positive_int(optarg, 10000, &opt.repeat) < 0) {
                fprintf(stderr, "esr: --repeat 는 1~10000 입니다\n");
                return 1;
            }
            break;
        default: usage(stderr); return 1;
        }
    }
    if (optind < argc) {
        fprintf(stderr, "esr: 알 수 없는 인자: %s\n", argv[optind]);
        usage(stderr);
        return 1;
    }

    char cmd_path[1024], allow_default[1024];
    snprintf(cmd_path, sizeof cmd_path, "%s/commands.txt", data_dir);
    snprintf(allow_default, sizeof allow_default, "%s/allow.txt", data_dir);
    if (!allow_path)
        allow_path = allow_default;

    static CommandDB db;   /* 크기가 커서 정적 영역에 둔다 */
    AllowList al;
    char err[512];
    if (cmddb_load(&db, cmd_path, err, sizeof err) != 0) {
        fprintf(stderr, "esr: 명령어 데이터 오류: %s\n", err);
        return 1;
    }
    if (policy_load(&al, allow_path, err, sizeof err) != 0) {
        fprintf(stderr, "esr: 실행 허용 목록 오류: %s\n", err);
        cmddb_free(&db);
        return 1;
    }

    int rc;
    if (opt.action != CLI_NONE) {
        rc = cli_main(&db, &al, &opt);
    } else {
        if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
            fprintf(stderr, "esr: 화면 모드는 터미널에서 실행해야 합니다. (텍스트 모드는 --help 참고)\n");
            cmddb_free(&db);
            return 1;
        }
        if (al.ignored[0])
            fprintf(stderr, "esr: 참고: 허용 목록의 %s 는 코드에서 막은 명령이라 무시합니다.\n",
                    al.ignored);
        rc = ui_main(&db, &al, opt.timeout_sec);
    }
    cmddb_free(&db);
    return rc;
}
