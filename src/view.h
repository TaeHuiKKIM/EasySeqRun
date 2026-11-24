/*
 * view.h - 화면에 보일 내용(Doc)을 만드는 함수들
 *
 * 여기서는 "무엇을 보여 줄지"만 정하고, "어떻게 그릴지"는 ui.c가 정한다.
 * 같은 함수를 cli.c(텍스트 모드)도 사용하므로 자동 테스트로 문구를 확인할 수 있다.
 */
#ifndef ESR_VIEW_H
#define ESR_VIEW_H

#include "cmddb.h"
#include "doc.h"
#include "parser.h"
#include "policy.h"
#include "runner.h"

/* 검색 결과 한 줄 = 선택할 수 있는 항목 */
typedef struct {
    int cmd_index;          /* 설명 화면에서 보여 줄 명령 */
    const char *cmdline;    /* 입력창으로 가져갈 명령 줄 */
} SearchItem;

#define MAX_SEARCH_ITEMS MAX_SEARCH_MATCHES

/* 화면 모드: 표 대신 짧은 블록과 일관된 들여쓰기로 읽기 쉽게 표시한다. */
void view_tui_home(Doc *d);
/* 연결 원리: width는 본문 폭(칸). 넓으면 두 명령을 나란히, 좁으면 세로로 그린다.
 * r은 같은 명령의 실행 기록만 넘긴다 (없으면 NULL). */
int view_run_ok(const Analysis *a, const RunResult *r);
void view_tui_flow(Doc *d, const Analysis *a, const RunResult *r, int width);
void view_tui_flow_detail(Doc *d, const Analysis *a, const RunResult *r, int width);
void view_tui_help(Doc *d, const CommandDB *db);
/* 파이프와 리다이렉션 사용법 팝업. 예시 줄은 0부터 고를 수 있다(select_id). */
void view_tui_symbols(Doc *d);
int view_symbol_example_count(void);
const char *view_symbol_example(int index); /* 범위 밖이면 NULL */
int view_tui_search(Doc *d, const CommandDB *db, const SearchOutput *so,
                    const char *query, SearchItem *items, int selected);
void view_tui_command(Doc *d, const CommandDB *db, int cmd_index, const AllowList *al);
void view_tui_analysis(Doc *d, const Analysis *a);
void view_tui_result(Doc *d, const CommandDB *db, const Analysis *a,
                     const RunResult *r, const char *cwd);

void view_search_home(Doc *d, const CommandDB *db);
/* 선택 가능한 항목 수를 돌려준다. selected 항목의 미리 보기를 아래에 붙인다. */
int  view_search(Doc *d, const CommandDB *db, const SearchOutput *so, const char *query,
                 SearchItem *items, int selected);
void view_command(Doc *d, const CommandDB *db, int cmd_index, const AllowList *al);
void view_analysis(Doc *d, const Analysis *a);
void view_confirm(Doc *d, const Analysis *a);
void view_result(Doc *d, const CommandDB *db, const Analysis *a, const RunResult *r,
                 const char *cwd);
/* r 이 NULL이면 실행 기록 없이 그린다. detail이면 일반 원리 상세를 붙인다. */
void view_flow(Doc *d, const Analysis *a, const RunResult *r, int detail);

#endif
