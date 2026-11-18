/*
 * cmddb.h - 명령어 설명 데이터와 한글 키워드 검색
 *
 * data/commands.txt 를 읽어 메모리에 올리고,
 * 명령어 이름이나 한글 키워드로 찾아 주는 모듈이다.
 * 이 모듈은 "설명"만 다룬다. 실행 허용 여부는 policy 모듈이 따로 정한다.
 */
#ifndef ESR_CMDDB_H
#define ESR_CMDDB_H

#include <stddef.h>

#define MAX_COMMANDS       32
#define MAX_OPTIONS        16
#define MAX_DETAILS        8
#define MAX_EXITCODES      4
#define MAX_EXAMPLE_LINES  12
#define MAX_EXAMPLE_NOTES  4
#define MAX_KEYWORDS       64
#define MAX_ALIASES        4
#define MAX_RESULTS        6

typedef struct {
    char *name;        /* "-l" 또는 "--lines" */
    char *value_name;  /* 값을 받는 옵션이면 값의 이름("줄수"), 아니면 NULL */
    char *meaning;
} OptionInfo;

typedef struct {
    int code;
    char *meaning;
} ExitCodeInfo;

typedef struct {
    char *label;       /* "파일", "패턴", "대상" ... 설정하지 않으면 NULL */
    char *desc;
} ArgRole;

/* 고정 예시: 데이터 파일에 미리 적어 둔 명령, 입력 파일, 예상 출력.
 * 화면에 보여 줄 뿐 ESR이 실행한 결과가 아니다. */
typedef struct {
    char *cmd;
    char *file;                         /* 예시가 쓰는 입력 파일 이름 (없으면 NULL) */
    char *in[MAX_EXAMPLE_LINES];  int nin;   /* 파일 내용 (각 줄 끝에 줄바꿈) */
    char *out[MAX_EXAMPLE_LINES]; int nout;  /* 예상 표준 출력 */
    char *notes[MAX_EXAMPLE_NOTES]; int nnotes;
    int no_output;                      /* 출력이 없는 예시 (touch 등) */
} ExampleInfo;

typedef struct {
    char *name;
    char *summary;
    char *usage;
    char *details[MAX_DETAILS]; int ndetails;
    int reads_stdin;   /* 파일 인자가 없으면 표준 입력을 읽는 명령인가 */
    ArgRole arg_first; /* 첫 번째 일반 인자의 역할 (예: grep의 패턴) */
    ArgRole arg_last;  /* 마지막 일반 인자의 역할 (예: cp의 대상) */
    ArgRole arg_other; /* 나머지 일반 인자의 역할 */
    char *numeric_opt; /* -숫자 형식 옵션의 설명 (head -1 등). 없으면 NULL */
    int   has_max_args;  /* 일반 인자 수를 제한하는가 (uniq, pwd) */
    int   max_args;
    char *max_args_why;  /* 제한 이유 (실행 불가 이유로 보여 줌) */
    OptionInfo opts[MAX_OPTIONS]; int nopts;
    ExitCodeInfo exits[MAX_EXITCODES]; int nexits;
    ExampleInfo ex;
    int has_example;
} CommandInfo;

typedef enum {
    REL_DIRECT,      /* 직접 관련 */
    REL_CONFUSABLE,  /* 함께 알아볼 명령 (혼동하기 쉬움) */
    REL_EXAMPLE      /* 함께 쓰는 예 */
} Relation;

typedef struct {
    Relation rel;
    int cmd_index;     /* 설명할 명령 (CommandDB.cmds의 번호) */
    char *short_desc;
    char *cmdline;     /* 입력창에 가져올 명령 줄 */
} KeywordResult;

typedef struct {
    char *word;
    char *aliases[MAX_ALIASES]; int naliases;
    char *note;        /* 추가 안내 (없으면 NULL) */
    KeywordResult results[MAX_RESULTS]; int nresults;
} KeywordEntry;

typedef struct {
    CommandInfo cmds[MAX_COMMANDS]; int ncmds;
    KeywordEntry kws[MAX_KEYWORDS]; int nkws;
} CommandDB;

/* 성공 0, 실패 -1 (err에 "파일:줄: 이유") */
int  cmddb_load(CommandDB *db, const char *path, char *err, size_t errlen);
void cmddb_free(CommandDB *db);

const CommandInfo *cmddb_find_command(const CommandDB *db, const char *name);
int  cmddb_command_index(const CommandDB *db, const char *name);
/* 명령어와 옵션을 "함께" 조회한다. 같은 -n이라도 명령마다 뜻이 다르기 때문. */
const OptionInfo  *cmddb_find_option(const CommandInfo *cmd, const char *opt);
const char *cmddb_exit_meaning(const CommandInfo *cmd, int code);
const char *relation_label(Relation rel);

#define MAX_SEARCH_MATCHES (MAX_COMMANDS + MAX_KEYWORDS * MAX_RESULTS)
typedef struct {
    int cmd_index;
    const char *cmdline;
    const char *summary;
    Relation rel;
    int name_match;
} SearchMatch;
typedef struct {
    char query_norm[128];
    const KeywordEntry *keyword; /* exact match, retained for its note */
    const CommandInfo *command;  /* exact name match */
    SearchMatch matches[MAX_SEARCH_MATCHES];
    int nmatch;
} SearchOutput;

/* Exact names/keywords first, then partial names/keywords/aliases. No NLP. */
int cmddb_search(const CommandDB *db, const char *query, SearchOutput *out);


#define MAX_SEARCH_SUGGESTIONS 3
typedef struct {
    const char *query;  /* canonical keyword or command name; owned by db */
    int cmd_index;      /* representative command (or -1) */
} SearchSuggestion;

/* Ranked, distinct suggestions without executing or changing the search.
 * The returned count is 0..MAX_SEARCH_SUGGESTIONS. Empty input returns 0. */
int cmddb_suggest(const CommandDB *db, const char *query,
                  SearchSuggestion out[MAX_SEARCH_SUGGESTIONS]);

#endif
