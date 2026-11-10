/*
 * parser.h - 입력한 명령 분석 (구성 설명 + 설명 판정 + 실행 판정)
 *
 * 처리 순서
 *   1) 입력 전체 검사: 길이, UTF-8, 제어 문자, 빈 입력
 *   2) 조각 나누기: 단어와 기호(|, >, ; ...)로 나눈다.
 *      단어 안의 특수문자(따옴표, *, $ ...)도 여기서 모두 표시해 둔다.
 *   3) 구성 설명: 명령어, 옵션, 옵션 값, 인자, 파이프, 리다이렉션
 *   4) 실행 판정: 지원 구문인지, 허용 목록에 있는지, 옵션이 등록되었는지,
 *      리다이렉션의 위치와 대상 파일이 안전한지 ...
 *
 * 일부만 분석해서 실행하는 일이 없도록, 실행 판정은 입력 "전체"를 본 뒤에 내린다.
 */
#ifndef ESR_PARSER_H
#define ESR_PARSER_H

#include "common.h"
#include "cmddb.h"
#include "policy.h"
#include "runner.h"

#define MAX_PARTS    96
#define MAX_REASONS  16
#define MAX_NOTES    6
#define MAX_REDIRS   4

typedef enum {
    TK_WORD,
    TK_PIPE,         /* |  */
    TK_OR,           /* || */
    TK_AND,          /* && */
    TK_BG,           /* &  */
    TK_SEMI,         /* ;  */
    TK_LPAREN,       /* (  */
    TK_RPAREN,       /* )  */
    TK_REDIR_IN,     /* <  */
    TK_REDIR_OUT,    /* >  */
    TK_REDIR_APPEND, /* >> */
    TK_REDIR_OTHER,  /* 2>, &>, <<, >& ... (설명하지 않음) */
    TK_OP_OTHER,     /* |& 등 */
    TK_NONE
} TokKind;

/* 설명 상태 */
typedef enum {
    EX_OK,           /* 설명함 */
    EX_UNKNOWN,      /* 등록되지 않아 설명하지 않음 (추측하지 않음) */
    EX_UNSUPPORTED   /* 지원하지 않는 구문 */
} ExplainStatus;

typedef struct {
    char text[2 * MAX_WORD_BYTES + 2]; /* 화면에 보일 부분: "ls", "-i", "> out.txt" */
    char kind_label[64];             /* "명령어", "옵션", "인자(파일)" ... */
    ExplainStatus status;
    char meaning[640];
    int segment;                     /* 몇 번째 명령 구간인가 (0부터) */
} ExplainPart;

typedef struct {
    TokKind op;
    char target[MAX_WORD_BYTES];
} Redir;

/* 명령 구간: 파이프나 ; 같은 연산자로 나뉜 한 덩어리 */
typedef struct {
    char display[MAX_INPUT_BYTES + 1];  /* 단어를 이어 붙인 표시용 문자열 */
    char name[MAX_WORD_BYTES];          /* 명령어 이름 (첫 단어) */
    int  nwords;
    int  has_bad_chars;
    Redir redirs[MAX_REDIRS];
    int  nredirs;
    TokKind op_after;                   /* 이 구간 뒤의 연산자 (없으면 TK_NONE) */
} Segment;

typedef struct {
    char input[MAX_INPUT_BYTES + 1];
    int  input_bytes;

    /* 입력 자체가 분석할 수 없는 상태 (너무 김, 빈 입력, UTF-8 아님 ...) */
    int  fatal;
    char fatal_msg[256];

    ExplainPart parts[MAX_PARTS];
    int  nparts;
    int  parts_truncated;

    Segment segs[MAX_SEGMENTS];
    int  nsegs;
    int  npipes;
    int  has_redirect;                /* <, >, >> 가 하나라도 있음 */

    /* 실행할 리다이렉션 (위치 규칙을 통과한 것만) */
    int  has_in_redir;                /* 첫 명령의 < */
    char in_target[MAX_WORD_BYTES];
    int  has_out_redir;               /* 마지막 명령의 > 또는 >> */
    int  out_append;                  /* 1 = >> */
    char out_target[MAX_WORD_BYTES];

    /* 설명 판정 */
    int  n_unknown;
    int  n_unsupported;

    /* 실행 판정 (설명 판정과 따로 정한다) */
    int  can_run;
    int  needs_confirm;
    char reasons[MAX_REASONS][320];   /* 실행할 수 없는 이유 */
    int  nreasons;
    char notes[MAX_NOTES][320];       /* 실행과 관련한 참고 안내 */
    int  nnotes;
    int  redir_confirm;               /* > , >> 때문에 확인 필요 */
    int  confirm_seg[MAX_PIPELINE_CMDS];
    char confirm_note[MAX_PIPELINE_CMDS][256];
    int  nconfirm;

    ExecPlan plan;                    /* can_run 일 때만 유효 */
} Analysis;

void analyze_command(const CommandDB *db, const AllowList *al,
                     const char *input, Analysis *a);

#endif
