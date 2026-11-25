/*
 * ui.c - ncursesw 화면과 키 처리
 *
 * 화면 구성: 제목(0), 클릭 탭(1), 사용 흐름(2), 입력(3), 상태(4),
 * 여백 있는 본문(5~), 클릭 동작 막대(끝-2), 메시지(끝-1), 키 안내(끝).
 * 마우스: 탭/버튼 클릭, 검색 결과 선택/더블클릭, 본문 휠 스크롤.
 * 키보드 입력과 분석/실행/확인 경로는 기존 동작을 함께 사용한다.
 *
 * 한글 처리: setlocale + ncursesw. 키 입력은 get_wch()로 와이드 문자 단위로 받고,
 * 글자가 차지하는 칸 수는 wcwidth()로 계산한다 (한글은 2칸).
 */
#include "ui.h"
#include "builder.h"
#include "common.h"
#include "doc.h"
#include "parser.h"
#include "pins.h"
#include "runner.h"
#include "util.h"
#include "view.h"

#include <curses.h>
#include <limits.h>
#include <errno.h>
#include <sys/stat.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>

#define KEY_PASTE_BEGIN 0x300
#define KEY_PASTE_END 0x301
#define KEY_ESC    27
#define KEY_CTRL_C 3
#define KEY_CTRL_U 21
#define INPUT_TIMEOUT_MS 250   /* 종료 시그널 확인 주기 */
#define CONTENT_TOP (app.screen == SCR_DETAIL ? 9 : app.screen == SCR_RUN ? 5 : LINES >= 28 ? 7 : 6)
#define FOOTER_ROWS 5
#define MIN_WRAP_TEXT 24       /* 접힌 줄에 남길 최소 글자 칸 */

typedef enum { SCR_SEARCH, SCR_DETAIL, SCR_RUN, SCR_FLOW, SCR_COUNT } Screen;

enum { HOME_EXAMPLE_COUNT = 3 };
static const char *const home_example_names[HOME_EXAMPLE_COUNT] = {"줄 수 세기", "파일 보기", "파일 복사"};
static const char *const home_example_queries[HOME_EXAMPLE_COUNT] = {"줄 수", "내용 보기", "복사"};

static const char *const SCREEN_NAMES[SCR_COUNT] = { "찾기", "설명", "구성/실행", "연결 원리" };
/* [시험 병합] 설명은 찾기 안의 팝업([설명 보기])으로 합쳐서 탭은 세 개다.
 * SCR_DETAIL의 Doc은 팝업 내용으로만 쓰고, 화면으로는 이동하지 않는다. */
enum { TAB_COUNT = 3 };
static const Screen TAB_SCREENS[TAB_COUNT] = { SCR_SEARCH, SCR_RUN, SCR_FLOW };

static int tab_index(Screen s)
{
    for (int i = 0; i < TAB_COUNT; i++)
        if (TAB_SCREENS[i] == s) return i;
    return 0;
}

/* 한 줄 입력창. 와이드 문자로 보관하고, 분석할 때 UTF-8로 바꾼다. */
typedef struct {
    wchar_t buf[MAX_INPUT_BYTES + 1];
    int len;
    int cur;
} LineEdit;

/* 접힌(화면 폭에 맞춰 나눈) 한 줄 */
typedef struct {
    int line;      /* Doc의 몇 번째 줄인가 */
    int start;     /* 그 줄의 몇 번째 바이트부터 */
    int nbytes;
    int indent;    /* 앞에 띄울 칸 수 */
} VisLine;

typedef struct {
    const CommandDB *db;
    const AllowList *al;
    int timeout_sec;
    char cwd[PATH_MAX];

    Screen screen;
    int editing[SCR_COUNT];
    int quit;
    int picker; /* 1 command catalog, 2 single-command option builder */
    int picker_selected, picker_scroll, picker_follow, picker_edit;
    int picker_left, picker_top, picker_width, picker_doc_top, picker_doc_height, picker_input_y;
    int picker_value_y[MAX_OPTIONS];
    Doc picker_doc;
    CommandBuilder builder;
    LineEdit picker_values[MAX_OPTIONS], picker_args;
    char picker_preview[MAX_INPUT_BYTES + 1], picker_error[256];

    /* 찾기 */
    LineEdit query;
    char query_utf8[MAX_INPUT_BYTES * 2];
    SearchOutput so;
    int searched;
    SearchItem items[MAX_SEARCH_ITEMS];
    int nitems;
    int selected;
    SearchSuggestion suggestions[MAX_SEARCH_SUGGESTIONS];
    int nsuggestions, suggestion_selected;
    LineEdit prior_query;
    int restore_query, prior_candidate;
    int return_catalog, catalog_index, catalog_scroll;
    Screen catalog_origin;
    int run_from_detail;
    int show_screens;
    CommandPins pins;
    int running;

    /* 설명 */
    int detail_index;
    char detail_cmdline[MAX_INPUT_BYTES + 1]; /* selected search example, if any */
    int detail_more;
    int guided_edit;
    const char *guided_prefix;
    LineEdit guided_file;
    int result_more;

    /* 구성/실행 */
    LineEdit cmdline;
    Analysis an;
    int analyzed;
    RunResult run;
    int has_run;
    char run_input[MAX_INPUT_BYTES + 1];

    /* 연결 원리 */
    int flow_detail;

    Doc docs[SCR_COUNT];
    int scroll[SCR_COUNT];
    Doc help;
    int help_scroll;
    int show_help;
    int show_detail;      /* [설명 보기] 팝업 (예전 2번 설명 화면의 내용) */
    int search_gen;       /* 검색할 때마다 1씩 늘린다 */
    int picked_gen, picked_row; /* 마지막으로 설명, 옵션, 고정의 대상으로 고른 결과 */
    int analyzed_gen, analyzed_row; /* 마지막 분석 때 고른 결과 (그 뒤에 고친 명령인지 판단) */
    int show_context_help;
    int overlay_scroll;
    int follow_selection; /* 키보드 선택 이동 때만 선택 항목을 자동으로 따라감 */
    const Doc *overlay;   /* 확인 창처럼 잠깐 내용을 덮어 보여 줄 Doc */

    char msg[400];
    int msg_style;
} App;

static App app;                         /* Analysis가 커서 스택 대신 정적 영역에 둔다 */
static volatile sig_atomic_t g_term_signal = 0;
static int g_curses_active = 0;
static int paste_active, paste_invalid, paste_length;
static wchar_t paste_text[MAX_INPUT_BYTES + 1];

/* The existing settings directory stores pinned commands. */
static char config_base[PATH_MAX], config_dir[PATH_MAX];

static void config_init(void)
{
    const char *base = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    if (base && base[0] == '/') {
        if (snprintf(config_base, sizeof config_base, "%s", base) >= (int)sizeof config_base) return;
    } else if (home && home[0] == '/') {
        if (snprintf(config_base, sizeof config_base, "%s/.config", home) >= (int)sizeof config_base) return;
    } else return;
    if (snprintf(config_dir, sizeof config_dir, "%s/easyseqrun", config_base) >= (int)sizeof config_dir)
        config_dir[0] = '\0';
}

/* ---------------- 기본 도우미 ---------------- */

static void on_term_signal(int signo)
{
    g_term_signal = signo; /* 시그널 처리 함수에서는 플래그만 바꾼다 */
}

static void ui_cleanup(void)
{
    if (g_curses_active) {
        printf("\033[?2004l"); fflush(stdout);
        endwin(); /* 터미널 설정(에코, 줄 단위 입력 등)을 원래대로 */
        g_curses_active = 0;
    }
}

static void set_msg(int style, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void set_msg(int style, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(app.msg, sizeof app.msg, fmt, ap);
    va_end(ap);
    app.msg_style = style;
}

enum { CP_TITLE = 1, CP_OK, CP_BAD, CP_WARN, CP_CODE, CP_STATIC, CP_REAL, CP_THEORY, CP_CHROME, CP_ACTIVE, CP_INPUT, CP_SELECTED, CP_MUTED };

static attr_t style_attr(int style)
{
    int color = has_colors();
    switch (style) {
    case ST_TITLE:  return A_BOLD;
    case ST_LABEL:  return A_BOLD;
    case ST_OK:     return color ? COLOR_PAIR(CP_OK) : 0;
    case ST_BAD:    return color ? COLOR_PAIR(CP_BAD) : A_BOLD;
    case ST_WARN:   return color ? COLOR_PAIR(CP_WARN) : 0;
    case ST_DIM:    return color ? COLOR_PAIR(CP_MUTED) : A_DIM;
    case ST_CODE:   return color ? COLOR_PAIR(CP_CODE) : 0;
    case ST_STATIC: return A_BOLD;
    case ST_REAL:   return A_BOLD | (color ? COLOR_PAIR(CP_REAL) : A_UNDERLINE);
    case ST_THEORY: return A_BOLD | (color ? COLOR_PAIR(CP_THEORY) : A_UNDERLINE);
    }
    return A_NORMAL;
}

/* UTF-8 문자열을 최대 maxw 칸까지만 그린다. 그린 칸 수를 돌려준다. */
static int put_clipped(int y, int x, const char *s, int maxw)
{
    mbstate_t st;
    memset(&st, 0, sizeof st);
    size_t len = strlen(s), i = 0;
    int used = 0;
    move(y, x);
    while (i < len) {
        wchar_t wc;
        size_t r = mbrtowc(&wc, s + i, len - i, &st);
        if (r == (size_t)-1 || r == (size_t)-2 || r == 0)
            break;
        int w = wcwidth(wc);
        if (w < 0)
            w = 1;
        if (used + w > maxw)
            break;
        addnstr(s + i, (int)r);
        used += w;
        i += r;
    }
    return used;
}

static void fill_row(int y, attr_t attr)
{
    attron(attr);
    move(y, 0);
    for (int x = 0; x < COLS; x++)
        addch(' ');
    attroff(attr);
}

static int run_matches_analysis(void);

static size_t wide_to_utf8(const wchar_t *w, int n, char *out, size_t outsize);

/* 그린 버튼 영역을 그대로 클릭 판정에 사용한다. */
typedef enum {
    ACT_TAB0, ACT_TAB1, ACT_TAB2, ACT_TAB3,
    ACT_SEARCH, ACT_OPEN, ACT_EXAMPLE, ACT_ANALYZE, ACT_RUN,
    ACT_EDIT, ACT_THEORY, ACT_HELP, ACT_CLOSE, ACT_QUIT, ACT_NEW_SEARCH,
    ACT_CONFIRM, ACT_CANCEL, ACT_MORE, ACT_BACK, ACT_CLEAR_QUERY, ACT_DISABLED, ACT_CONTEXT_TOGGLE, ACT_CONTEXT_HIDE, ACT_CATALOG, ACT_OPTIONS, ACT_PICK_APPLY, ACT_PICK_CANCEL, ACT_PICK_ARGS,
    ACT_SCREENS, ACT_FLOW, ACT_PIN, ACT_UNPIN, ACT_STOP, ACT_GUIDED_FILE, ACT_SYMBOLS,
    ACT_SUGGEST0, ACT_SUGGEST_LAST = ACT_SUGGEST0 + MAX_PINNED_COMMANDS + HOME_EXAMPLE_COUNT - 1
} Action;
typedef struct { int x, y, width, height; Action action; } Hit;
static Hit hits[16];
static int nhits;

static attr_t chrome_attr(void)
{
    return has_colors() ? COLOR_PAIR(CP_CHROME) : A_NORMAL;
}

/* A single coordinate system for drawing, wrapping, input and hit testing. */
static int split_search(void) { return app.screen == SCR_SEARCH && app.searched && app.nitems > 0 && COLS >= 120; }
static int frame_width(void)
{
    int available = COLS - (COLS >= 96 ? 8 : 4);
    return available < 128 ? available : 128;
}
static int frame_left(void) { return (COLS - frame_width()) / 2; }
enum { TEXT_INSET = 2, TOOL_WIDTH = 15 };
static int body_width(void) {
    return (split_search() ? frame_width() / 2 - 3 : frame_width()) - 2 * TEXT_INSET;
}

/* 실제 테두리와 여백을 가진 3줄 버튼. 그린 전체 영역이 클릭된다. */
static int draw_button(int y, int x, const char *label, Action action, int primary, int fixed_width)
{
    int width = display_width(label) + 2;

    if (fixed_width > width) width = fixed_width;
    if (x + width > COLS - 1 || nhits >= (int)(sizeof hits / sizeof hits[0]))
        return x;
    attr_t a = primary ? (A_BOLD | (has_colors() ? COLOR_PAIR(CP_ACTIVE) : A_REVERSE))
                       : (has_colors() ? COLOR_PAIR(CP_INPUT) : A_NORMAL);
    /* Explicitly paint every cell, then reset attributes before adjacent UI. */
    attrset(primary ? a : A_NORMAL);
    for (int row = 0; row < 3; row++) mvhline(y + row, x, ' ', width);
    attrset(action == ACT_DISABLED ? (style_attr(ST_DIM) | A_DIM) : primary ? a : chrome_attr());
    mvhline_set(y, x + 1, WACS_HLINE, width - 2);
    mvhline_set(y + 2, x + 1, WACS_HLINE, width - 2);
    mvadd_wch(y, x, WACS_ULCORNER); mvadd_wch(y, x + width - 1, WACS_URCORNER);
    mvadd_wch(y + 2, x, WACS_LLCORNER); mvadd_wch(y + 2, x + width - 1, WACS_LRCORNER);
    mvadd_wch(y + 1, x, WACS_VLINE); mvadd_wch(y + 1, x + width - 1, WACS_VLINE);
    attrset(action == ACT_DISABLED ? (style_attr(ST_DIM) | A_DIM) : a);
    mvhline(y + 1, x + 1, ' ', width - 2);
    put_clipped(y + 1, x + (width - display_width(label)) / 2, label, width - 2);
    attrset(A_NORMAL);
    if (action != ACT_DISABLED) hits[nhits++] = (Hit){x, y, width, 3, action};
    return x + width + 1;
}

/* Compact controls share their painted rectangle with mouse hit testing. */
static void draw_inline_control(int y, int x, int width, const char *text, Action action, attr_t attr)
{
    if (nhits >= (int)(sizeof hits / sizeof hits[0]))
        return;
    attrset(attr);
    mvhline(y, x, ' ', width);
    put_clipped(y, x + (width - display_width(text)) / 2, text, width);
    attrset(A_NORMAL);
    hits[nhits++] = (Hit){x, y, width, 1, action};
}

/* Five stable slots: main action / back or edit / details / help / quit. */
static void handle_key(int is_fn, wint_t ch);
static void do_search(void);
static void accept_search(void);
static void choose_suggestion(int index);

static int is_pinned(int command)
{
    for (int i = 0; i < app.pins.count; i++)
        if (app.pins.command[i] == command) return 1;
    return 0;
}

static int home_pin_count(void)
{
    return !app.query.len && !app.searched ? app.pins.count : 0;
}

static int current_suggestion(void)
{
    if (app.suggestion_selected >= 0) return app.suggestion_selected;
    return app.query.len ? -1 : home_pin_count();
}

static int selected_home_pin(void)
{
    int row = current_suggestion();
    return row >= 0 && row < home_pin_count() ? app.pins.command[row] : -1;
}

/* 찾기 화면에 고른 검색 결과가 있는가 */
static int search_has_selection(void)
{
    return app.screen == SCR_SEARCH && app.searched && app.nitems > 0 && !app.editing[SCR_SEARCH];
}

/* 고른 검색 결과를 설명, 옵션, 고정의 대상 명령으로 정한다.
 * 어느 검색의 몇 번째 결과인지 기록해 두면, 옵션 창은 같은 결과를 고른 뒤에
 * 고친 명령에서 이어서 편집할 수 있다(picker_open 참고). */
static void select_result_command(void)
{
    app.picked_gen = app.search_gen;
    app.picked_row = app.selected;
    app.detail_index = app.items[app.selected].cmd_index;
    const char *chosen = app.items[app.selected].cmdline;
    copy_str(app.detail_cmdline, sizeof app.detail_cmdline,
             strcmp(chosen, app.db->cmds[app.detail_index].name) ? chosen : "");
    app.guided_prefix = NULL;
}

static int ensure_pin_directory(void)
{
    return config_dir[0] &&
           (mkdir(config_base, 0700) == 0 || errno == EEXIST) &&
           (mkdir(config_dir, 0700) == 0 || errno == EEXIST);
}

static void toggle_pin(void)
{
    if (!ensure_pin_directory()) {
        set_msg(ST_BAD, "고정 목록을 저장할 수 없습니다.");
        return;
    }
    int replaced;
    int rc = pins_toggle_with_replacement(&app.pins, app.db, config_dir, app.detail_index, &replaced);
    if (rc < 0) set_msg(ST_BAD, "고정 목록을 저장할 수 없습니다.");
    else {
        if (!app.prior_query.len) app.prior_candidate = -1;
        if (replaced >= 0)
            set_msg(ST_OK, "%s 대신 %s을(를) 고정했습니다.",
                    app.db->cmds[replaced].name, app.db->cmds[app.detail_index].name);
        else set_msg(ST_OK, is_pinned(app.detail_index) ? "검색 첫 화면에 고정했습니다." : "고정을 풀었습니다.");
    }
}

static void unpin_home_selection(void)
{
    int command = selected_home_pin();
    if (command < 0) return;
    if (pins_remove(&app.pins, app.db, config_dir, command) < 0) {
        set_msg(ST_BAD, "고정 목록을 저장할 수 없습니다.");
        return;
    }
    app.suggestion_selected = -1;
    set_msg(ST_OK, "고정을 풀었습니다.");
}

static int analysis_matches_input(void)
{
    char now[MAX_INPUT_BYTES * 4];
    wide_to_utf8(app.cmdline.buf, app.cmdline.len, now, sizeof now);
    return app.analyzed && strcmp(now, app.an.input) == 0;
}

static Action run_action(void)
{
    if (app.running) return ACT_STOP;
    if (app.editing[SCR_RUN] || !analysis_matches_input()) return ACT_ANALYZE;
    if (run_matches_analysis())
        return view_run_ok(&app.an, &app.run) ? ACT_FLOW : ACT_EDIT;
    return app.an.can_run ? ACT_RUN : ACT_EDIT;
}

static void draw_actions(void)
{
    int y = LINES - 5;
    Action primary = ACT_SEARCH, secondary = ACT_BACK;
    const char *label = "명령어 찾기", *back = "검색으로";
    char chosen_label[96];
    if (app.running) {
        draw_button(y, frame_left() + frame_width() - 20, "중지", ACT_STOP, 1, 20);
        return;
    }
    switch (app.screen) {
    case SCR_SEARCH:
        /* 고른 결과에서 바로 실행 준비로 간다. 설명은 왼쪽 [설명 보기] 팝업. */
        if (search_has_selection()) { label = "실행 준비"; primary = ACT_EXAMPLE; }
        if (!app.searched && !app.query.len) {
            int pin_count = home_pin_count();
            int row = current_suggestion();
            const char *name = row < pin_count ? app.db->cmds[app.pins.command[row]].name
                                               : home_example_names[row - pin_count];
            snprintf(chosen_label, sizeof chosen_label, "%s 준비", name);
            label = display_width(chosen_label) <= 18 ? chosen_label : "실행 준비";
        } else if (!app.searched && app.suggestion_selected >= 0) label = "결과 보기";
        secondary = ACT_DISABLED;
        break;
    case SCR_DETAIL:
        label = "실행 준비"; secondary = ACT_DISABLED; primary = ACT_EXAMPLE;
        break;
    case SCR_RUN:
        primary = run_action();
        switch (primary) {
        case ACT_ANALYZE: label = "명령 확인"; break;
        case ACT_RUN: label = "실행하기"; break;
        case ACT_FLOW: label = "연결 원리"; break;
        default: label = run_matches_analysis() ? "명령 고치기" : "다시 입력"; break;
        }
        back = "수정";
        secondary = app.editing[SCR_RUN] || primary == ACT_EDIT ? ACT_DISABLED : ACT_EDIT;
        break;
    case SCR_FLOW:
        label = app.flow_detail ? "그림만 보기" : "프로세스 정보 보기"; primary = ACT_THEORY;
        secondary = ACT_DISABLED;
        break;
    default: break;
    }
    int left = frame_left(), right = left + frame_width();
    draw_button(y, right - 20, label, primary, primary != ACT_FLOW && primary != ACT_THEORY, 20);
    if (secondary != ACT_DISABLED)
        draw_button(y, left, back, secondary, 0, 14);
    if (app.screen == SCR_SEARCH && (!app.searched || !app.nitems)) {
        int next = draw_button(y, left, "전체 명령 보기", ACT_CATALOG, 0, 18);
        /* 쓸 수 없는 버튼은 그리지 않는다: 고정한 작업을 골랐을 때만 */
        if (!app.query.len && !app.searched && selected_home_pin() >= 0)
            draw_button(y, next, "고정 해제하기", ACT_UNPIN, 0, 18);
    }
    if (search_has_selection()) {
        int command = app.items[app.selected].cmd_index;
        int x = draw_button(y, left, "설명 보기", ACT_OPEN, 0, 14);
        if (app.db->cmds[command].nopts) x = draw_button(y, x, "옵션 선택", ACT_OPTIONS, 0, 14);
        draw_button(y, x, is_pinned(command) ? "고정 해제" : "고정", ACT_PIN, 0, 12);
    }


    if (app.screen == SCR_RUN && run_matches_analysis() && !app.editing[SCR_RUN]) {
        draw_button(y, left + 32, "다시 실행", ACT_RUN, 0, 14);
        if (primary != ACT_FLOW) draw_button(y, left, "연결 원리", ACT_FLOW, 0, 14);
    }
}

/* ---------------- 입력창 ---------------- */

static void edit_clear(LineEdit *e)
{
    e->len = e->cur = 0;
    e->buf[0] = L'\0';
}

static size_t wide_to_utf8(const wchar_t *w, int n, char *out, size_t outsize)
{
    mbstate_t st;
    memset(&st, 0, sizeof st);
    size_t used = 0;
    char mb[MB_LEN_MAX];
    for (int i = 0; i < n; i++) {
        size_t r = wcrtomb(mb, w[i], &st);
        if (r == (size_t)-1)
            continue;
        if (used + r + 1 > outsize)
            break;
        memcpy(out + used, mb, r);
        used += r;
    }
    out[used] = '\0';
    return used;
}

static size_t edit_bytes(const LineEdit *e)
{
    char tmp[MAX_INPUT_BYTES * 8];
    return wide_to_utf8(e->buf, e->len, tmp, sizeof tmp);
}

static void edit_set_utf8(LineEdit *e, const char *s)
{
    edit_clear(e);
    mbstate_t st;
    memset(&st, 0, sizeof st);
    size_t len = strlen(s), i = 0;
    while (i < len && e->len < MAX_INPUT_BYTES) {
        wchar_t wc;
        size_t r = mbrtowc(&wc, s + i, len - i, &st);
        if (r == (size_t)-1 || r == (size_t)-2 || r == 0)
            break;
        e->buf[e->len++] = wc;
        i += r;
    }
    e->buf[e->len] = L'\0';
    e->cur = e->len;
}

/* 편집 키를 처리했으면 1 */
static int edit_key(LineEdit *e, int is_fn, wint_t ch)
{
    if (is_fn) {
        switch (ch) {
        case KEY_LEFT:  if (e->cur > 0) e->cur--; return 1;
        case KEY_RIGHT: if (e->cur < e->len) e->cur++; return 1;
        case KEY_HOME:  e->cur = 0; return 1;
        case KEY_END:   e->cur = e->len; return 1;
        case KEY_BACKSPACE:
            if (e->cur > 0) {
                memmove(&e->buf[e->cur - 1], &e->buf[e->cur],
                        (size_t)(e->len - e->cur + 1) * sizeof(wchar_t));
                e->cur--;
                e->len--;
            }
            return 1;
        case KEY_DC:
            if (e->cur < e->len) {
                memmove(&e->buf[e->cur], &e->buf[e->cur + 1],
                        (size_t)(e->len - e->cur) * sizeof(wchar_t));
                e->len--;
            }
            return 1;
        }
        return 0;
    }
    if (ch == 127 || ch == 8)
        return edit_key(e, 1, KEY_BACKSPACE);
    if (ch == KEY_CTRL_U) {
        edit_clear(e);
        return 1;
    }
    if (iswprint(ch)) {
        if (e->len >= MAX_INPUT_BYTES) {
            set_msg(ST_WARN, "입력은 최대 %d바이트입니다. (한글은 한 글자에 3바이트)", MAX_INPUT_BYTES);
            return 1;
        }
        memmove(&e->buf[e->cur + 1], &e->buf[e->cur],
                (size_t)(e->len - e->cur + 1) * sizeof(wchar_t));
        e->buf[e->cur] = (wchar_t)ch;
        e->len++;
        e->cur++;
        if (edit_bytes(e) > MAX_INPUT_BYTES) {
            /* 바이트 제한을 넘는 글자는 넣지 않는다 */
            edit_key(e, 1, KEY_BACKSPACE);
            set_msg(ST_WARN, "입력은 최대 %d바이트입니다. (한글은 한 글자에 3바이트)", MAX_INPUT_BYTES);
        }
        return 1;
    }
    return 0;
}

static void draw_edit_region(int y, int left, int width, const char *prompt, const LineEdit *e, int active)
{
    attrset(has_colors() ? COLOR_PAIR(CP_INPUT) : A_UNDERLINE);
    mvhline(y, left, ' ', width);
    attron(has_colors() ? COLOR_PAIR(CP_INPUT) : A_UNDERLINE);
    attron(A_BOLD);
    int pw = put_clipped(y, left + 2, prompt, width - 4);
    attroff(A_BOLD);
    int avail = width - pw - 4;
    if (avail < 1)
        return;
    /* 커서가 보이도록 시작 위치를 정한다 */
    int start = 0;
    for (;;) {
        int w = 0;
        for (int i = start; i < e->cur; i++) {
            int cw = wcwidth(e->buf[i]);
            w += cw < 0 ? 1 : cw;
        }
        if (w < avail || start >= e->cur)
            break;
        start++;
    }
    int x = left + pw + 2, used = 0, cursor_x = left + pw + 2;
    for (int i = start; i < e->len; i++) {
        if (i == e->cur)
            cursor_x = x + used;
        int cw = wcwidth(e->buf[i]);
        if (cw < 0)
            cw = 1;
        if (used + cw > avail)
            break;
        mvaddnwstr(y, x + used, &e->buf[i], 1);
        used += cw;
    }
    if (e->cur == e->len)
        cursor_x = x + used;
    attroff(has_colors() ? COLOR_PAIR(CP_INPUT) : A_UNDERLINE);
    if (active)
        move(y, cursor_x);
}

static void draw_edit(int y, const char *prompt, const LineEdit *e, int active)
{
    draw_edit_region(y, frame_left(), frame_width() - (app.screen == SCR_SEARCH && e->len ? 8 : 0), prompt, e, active);
}

/* ---------------- 내용 (Doc) 그리기 ---------------- */

/* 긴 설명은 88칸 안에서 읽는다. 표시/클릭/앵커 모두 같은 폭 사용. */

/* Doc을 현재 폭에 맞게 접는다. 줄 단위 배열을 돌려준다. */
static VisLine *wrap_doc(const Doc *d, int width, int *count)
{
    int cap = d->n + 16, n = 0;
    VisLine *v = xmalloc((size_t)cap * sizeof *v);
    for (int li = 0; li < d->n; li++) {
        const char *s = d->lines[li].text;
        int len = (int)strlen(s);
        int indent_cont = d->lines[li].cont_indent;
        /* 접힌 줄은 표의 마지막 칸에 맞춰 들여쓰되, 적어도 MIN_WRAP_TEXT 칸은 남긴다 */
        if (indent_cont > width - MIN_WRAP_TEXT)
            indent_cont = width - MIN_WRAP_TEXT;
        int pos = 0, first = 1;
        do {
            int indent = first ? 0 : indent_cont;
            int avail = width - indent;
            /* 이어지는 줄은 앞 공백을 건너뛴다 */
            if (!first)
                while (pos < len && s[pos] == ' ')
                    pos++;
            mbstate_t st;
            memset(&st, 0, sizeof st);
            int w = 0, i = pos, last_space = -1;
            while (i < len) {
                wchar_t wc;
                size_t r = mbrtowc(&wc, s + i, (size_t)(len - i), &st);
                if (r == (size_t)-1 || r == (size_t)-2 || r == 0)
                    r = 1, wc = L'?';
                int cw = wcwidth(wc);
                if (cw < 0)
                    cw = 1;
                if (w + cw > avail)
                    break;
                if (wc == L' ' && i > pos)
                    last_space = i;
                w += cw;
                i += (int)r;
            }
            int end = i;
            if (i < len && last_space > pos)
                end = last_space; /* 가능하면 띄어쓰기 위치에서 접는다 */
            if (end == pos && i < len)
                end = i > pos ? i : pos + 1;
            if (n == cap) {
                cap *= 2;
                v = xrealloc(v, (size_t)cap * sizeof *v);
            }
            v[n].line = li;
            v[n].start = pos;
            v[n].nbytes = end - pos;
            v[n].indent = indent;
            n++;
            pos = end;
            first = 0;
        } while (pos < len);
    }
    *count = n;
    return v;
}

static int content_height(void) { return LINES - CONTENT_TOP - FOOTER_ROWS - app.show_context_help; }

/* 선택된 줄(select_id)의 접힌 줄 번호 */
static int vis_index_of_select(const Doc *d, const VisLine *v, int nv, int sel)
{
    for (int k = 0; k < nv; k++)
        if (d->lines[v[k].line].select_id == sel)
            return k;
    return -1;
}

static int vis_index_of_line(const VisLine *v, int nv, int line)
{
    for (int k = 0; k < nv; k++)
        if (v[k].line >= line)
            return k;
    return nv > 0 ? nv - 1 : 0;
}

/* 내용을 그리고, 스크롤 위치를 범위 안으로 맞춘다. 상태 줄에 쓸 정보를 돌려준다. */
static void draw_region(const Doc *d, int *scroll, int selected, int left, int top,
                        int width, int h, int *out_first, int *out_last, int *out_total)
{
    int nv;
    VisLine *v = wrap_doc(d, width, &nv);

    if (selected >= 0 && app.follow_selection) {
        int k = vis_index_of_select(d, v, nv, selected);
        if (k >= 0) {
            if (k < *scroll)
                *scroll = k;
            if (k >= *scroll + h)
                *scroll = k - h + 1;
        }
    }
    int max_scroll = nv > h ? nv - h : 0;
    if (*scroll > max_scroll)
        *scroll = max_scroll;
    if (*scroll < 0)
        *scroll = 0;

    for (int row = 0; row < h; row++) {
        int k = *scroll + row;
        if (k >= nv)
            break;
        const DocLine *dl = &d->lines[v[k].line];
        attr_t attr = style_attr(dl->style);
        if ((dl->style == ST_TITLE || dl->style == ST_LABEL || dl->style == ST_STATIC) &&
            (d == &app.help || d == &app.docs[SCR_DETAIL] ||
             (app.screen == SCR_DETAIL && !app.show_help && !app.overlay && !app.picker)))
            attr |= A_BOLD | A_UNDERLINE;
        int is_selected = selected >= 0 && dl->select_id == selected;
        if (is_selected)
            attr = has_colors() ? COLOR_PAIR(CP_SELECTED) : A_REVERSE;
        int y = top + row;
        if (is_selected) {
            attron(attr);
            mvhline(y, left, ' ', width);
            attroff(attr);
        }
        if (is_selected && (k == 0 || v[k - 1].line != v[k].line) &&
            (v[k].line == 0 || d->lines[v[k].line - 1].select_id != selected))
            mvaddch(y, left - 2, '>');
        attrset(attr);
        mvaddnstr(y, left + v[k].indent, dl->text + v[k].start, v[k].nbytes);
        attrset(A_NORMAL);
    }
    for (int row = 0; row < h; row++) {
        attron(A_DIM);
        if (nv > h) mvadd_wch(top + row, left + width, WACS_VLINE);
        attroff(A_DIM);
    }
    if (nv > h) {
        int thumb = (h - 1) * *scroll / max_scroll;
        mvadd_wch(top + thumb, left + width, WACS_BLOCK);
    }
    *out_first = nv ? *scroll + 1 : 0;
    *out_last = (*scroll + h < nv) ? *scroll + h : nv;
    *out_total = nv;
    free(v);
}

/* 실행 후 결과 위치로 스크롤 */
static void scroll_to_anchor(Screen s)
{
    const Doc *d = &app.docs[s];
    if (d->anchor < 0 || COLS < MIN_COLS)
        return;
    int nv;
    VisLine *v = wrap_doc(d, body_width(), &nv);
    app.scroll[s] = vis_index_of_line(v, nv, d->anchor);
    free(v);
}

/* ---------------- 화면 내용 다시 만들기 ---------------- */

static void space_paragraphs(Doc *d)
{
    Doc spaced;
    doc_init(&spaced);
    for (int i = 0; i < d->n; i++) {
        const DocLine *line = &d->lines[i];
        if (d->anchor == i) doc_set_anchor(&spaced);
        doc_add(&spaced, line->style, "%s", line->text);
        spaced.lines[spaced.n - 1].cont_indent = line->cont_indent;
        spaced.lines[spaced.n - 1].select_id = line->select_id;
        if (line->style == ST_NORMAL && line->text[0] && i + 1 < d->n && d->lines[i + 1].text[0])
            doc_blank(&spaced);
    }
    doc_free(d);
    *d = spaced;
}

static void refresh_suggestions(void)
{
    char query[MAX_INPUT_BYTES * 4 + 1];
    wide_to_utf8(app.query.buf, app.query.len, query, sizeof query);
    app.nsuggestions = cmddb_suggest(app.db, trim_in_place(query), app.suggestions);
    app.suggestion_selected = -1;
    app.searched = 0;
    app.nitems = 0;
    app.scroll[SCR_SEARCH] = 0;
}

static int suggestion_count(void)
{
    return app.query.len ? app.nsuggestions : home_pin_count() + HOME_EXAMPLE_COUNT;
}

static void draw_suggestions(void)
{
    if (app.screen != SCR_SEARCH || app.searched)
        return;
    int pin_count = home_pin_count();
    int left = frame_left(), width = frame_width();
    int count = suggestion_count();
    int label_cells = 16;
    for (int i = 0; app.query.len && i < count; i++) {
        int cells = display_width(app.suggestions[i].query);
        if (cells > label_cells) label_cells = cells;
    }
    if (label_cells > width - 22) label_cells = width - 22;
    if (!count && app.query.len) {
        attrset(style_attr(ST_DIM));
        put_clipped(CONTENT_TOP + 1, left + 2, "후보 없음. 다른 검색어를 입력해 보세요", width - 4);
        attrset(A_NORMAL);
        return;
    }
    attrset(style_attr(ST_DIM));
    put_clipped(CONTENT_TOP, left + 2, app.query.len ? "추천 검색어" :
                pin_count ? "고정한 작업" : "예시 작업", width - 4);
    int tight = pin_count && content_height() < 2 * (pin_count + HOME_EXAMPLE_COUNT) + 2;
    int suggestion_top = CONTENT_TOP + (pin_count ? 2 * pin_count + 1 - tight : 0);
    if (pin_count)
        put_clipped(suggestion_top, left + 2, "예시 작업", width - 4);
    int selected = current_suggestion();
    for (int i = 0; i < count; i++) {
        /* Both groups fit at 80×24, including the optional hint. */
        int y = i < pin_count ? CONTENT_TOP + 1 + 2 * i
                : suggestion_top + 2 - tight + (i - pin_count) * 2;
        int active = i == selected;
        attrset(active ? (has_colors() ? COLOR_PAIR(CP_SELECTED) : A_REVERSE) : A_NORMAL);
        mvhline(y, left, ' ', width);
        const char *label = app.query.len ? app.suggestions[i].query :
                            i < pin_count ? app.db->cmds[app.pins.command[i]].name :
                            home_example_names[i - pin_count];
        const char *name = app.query.len && app.suggestions[i].cmd_index >= 0
                         ? app.db->cmds[app.suggestions[i].cmd_index].name : "";
        put_clipped(y, left, active ? ">" : " ", 1);
        put_clipped(y, left + TEXT_INSET, label, name[0] ? label_cells : width - 7);
        if (name[0]) put_clipped(y, left + TEXT_INSET + label_cells + 3, name, width - label_cells - 10);
        hits[nhits++] = (Hit){left, y, width, 1, (Action)(ACT_SUGGEST0 + i)};
    }
    attrset(A_NORMAL);
}

static void rebuild_search(void)
{
    if (!app.searched) {
        doc_clear(&app.docs[SCR_SEARCH]);
    }
    else
        app.nitems = view_tui_search(&app.docs[SCR_SEARCH], app.db, &app.so, app.query_utf8,
                                 app.items, COLS >= 120 ? -1 : app.selected);
    /* Search items already own their spacing; do not insert extra rows. */
}

static int guided_command(char *command, size_t size)
{
    char file[MAX_INPUT_BYTES * 4 + 1];
    wide_to_utf8(app.guided_file.buf, app.guided_file.len, file, sizeof file);
    if (!file[0] || file[0] == '-' || strpbrk(file, " \t|<>;&*?[]\"'\\$")) {
        set_msg(ST_WARN, "공백이나 명령 기호가 없는 파일 이름을 입력하세요.");
        return 0;
    }
    int length = snprintf(command, size, "%s%s", app.guided_prefix, file);
    if (length < 0 || (size_t)length >= size) {
        set_msg(ST_WARN, "파일 이름이 너무 깁니다.");
        return 0;
    }
    return 1;
}

static void rebuild_detail(void)
{
    if (app.guided_prefix && !app.detail_more) {
        Doc *d = &app.docs[SCR_DETAIL];
        doc_clear(d);
        doc_add(d, ST_TITLE, "명령어 %s", app.db->cmds[app.detail_index].name);
        doc_blank(d);
        doc_blank(d);
        doc_blank(d);
        char file[MAX_INPUT_BYTES * 4 + 1];
        wide_to_utf8(app.guided_file.buf, app.guided_file.len, file, sizeof file);
        doc_add(d, ST_CODE, "%s%s", app.guided_prefix, file);
        return;
    }
    if (app.detail_more)
        view_command(&app.docs[SCR_DETAIL], app.db, app.detail_index, app.al);
    else
        view_tui_command(&app.docs[SCR_DETAIL], app.db, app.detail_index, app.al);
    if (!app.detail_more) space_paragraphs(&app.docs[SCR_DETAIL]);
}

static int run_matches_analysis(void)
{
    return app.has_run && app.analyzed && strcmp(app.run_input, app.an.input) == 0;
}

static void rebuild_run(void)
{
    Doc *d = &app.docs[SCR_RUN];
    if (app.running) {
        doc_clear(d);
        doc_add(d, ST_TITLE, app.run.cancelled ? "중지 중..." : "실행 중...");
        int stopped = 0;
        if (app.run.out.len)
            doc_add_block(d, ST_CODE, 2, app.run.out.data, app.run.out.len, 60, &stopped);
        for (int i = 0; i < app.run.ncmds; i++) {
            const Capture *err = &app.run.proc[i].err;
            if (err->len) doc_add_block(d, ST_BAD, 2, err->data, err->len, 12, &stopped);
        }
        return;
    }
    char now[MAX_INPUT_BYTES * 4];
    wide_to_utf8(app.cmdline.buf, app.cmdline.len, now, sizeof now);
    if (app.analyzed && strcmp(now, app.an.input)) {
        doc_clear(d);
        doc_add(d, ST_WARN, "입력이 바뀌었습니다. 명령 확인 후 새 결과를 볼 수 있습니다.");
        return;
    }
    if (!app.analyzed) {
        doc_clear(d);
        doc_add(d, ST_TITLE, "실행할 명령을 입력하세요.");
        doc_add(d, ST_DIM, "예: cat input.txt | wc -l");
        doc_blank(d);
        doc_add(d, ST_NORMAL, "| < > >> 기호가 처음이면 F5 또는 명령창 아래 오른쪽의 [기호 사용법]을 누르세요.");
        doc_add(d, ST_DIM, "예시를 고르면 이 명령창에 바로 들어갑니다.");
        return;
    }
    if (run_matches_analysis() && !app.result_more) {
        doc_clear(d);
        view_tui_result(d, app.db, &app.an, &app.run, app.cwd);
    } else {
        if (app.result_more) view_analysis(d, &app.an);
        else view_tui_analysis(d, &app.an);
        if (run_matches_analysis())
            view_result(d, app.db, &app.an, &app.run, app.cwd);
    }
}

static void rebuild_flow(void)
{
    char now[MAX_INPUT_BYTES * 4];
    wide_to_utf8(app.cmdline.buf, app.cmdline.len, now, sizeof now);
    if (app.analyzed && strcmp(now, app.an.input) != 0) {
        Doc *d = &app.docs[SCR_FLOW];
        doc_clear(d);
        doc_add(d, ST_TITLE, "연결 원리");
        doc_add(d, ST_WARN, "입력이 바뀌었습니다. [2 구성/실행]에서 명령을 확인하세요.");
        doc_add_ind(d, ST_CODE, 2, "%s", now);
        return;
    }
    const Analysis *analysis = app.analyzed ? &app.an : NULL;
    const RunResult *run = run_matches_analysis() ? &app.run : NULL;
    /* 연결 원리 화면은 나뉘지 않으므로 전체 본문 폭에 맞춰 그림 배치를 정한다. */
    if (app.flow_detail)
        view_tui_flow_detail(&app.docs[SCR_FLOW], analysis, run, body_width());
    else
        view_tui_flow(&app.docs[SCR_FLOW], analysis, run, body_width());
}

static void rebuild_all(void)
{
    rebuild_search();
    rebuild_detail();
    rebuild_run();
    rebuild_flow();
}

/* ---------------- 화면 그리기 ---------------- */

static void draw_too_small(void)
{
    erase();
    char buf[160];
    snprintf(buf, sizeof buf, "q: 종료 | 터미널이 작습니다: 현재 %dx%d", COLS, LINES);
    put_clipped(0, 0, buf, COLS);
    snprintf(buf, sizeof buf, "최소 %dx%d (가로x세로)가 필요합니다.", MIN_COLS, MIN_ROWS);
    if (LINES > 1)
        put_clipped(1, 0, buf, COLS);
    if (LINES > 2)
        put_clipped(2, 0, "창을 키우면 다시 그립니다. q: 종료", COLS);
}

static void current_cmdline_utf8(char *buf, size_t size)
{
    wide_to_utf8(app.cmdline.buf, app.cmdline.len, buf, size);
}

static void rebuild_picker(void);

/* Values are painted on their own document row, never in a distant shared editor. */
static void draw_picker_values(int active)
{
    if (app.picker != 2) return;
    for (int i = 0; i < app.builder.cmd->nopts; i++) {
        int y = app.picker_value_y[i];
        if (y < 0) continue;
        char prompt[96];
        snprintf(prompt, sizeof prompt, "값: ");
        draw_edit_region(y, app.picker_left + 5, app.picker_width - 10, prompt,
                         &app.picker_values[i], active && app.picker_edit == i);
        if (active && app.picker_edit == i) return;
    }
    if (!active || app.picker_edit == -1)
        draw_edit_region(app.picker_input_y, app.picker_left + 3, app.picker_width - 6,
                         "파일/인자> ", &app.picker_args, active && app.picker_edit == -1);
}

static int popup_height(void) { return LINES > 32 ? 28 : LINES - 4; }

/* Centered modal: only its close/commit controls remain clickable. */
static void draw_popup(void)
{
    if (app.picker) rebuild_picker();
    int width = COLS > 90 ? 76 : COLS - 8;
    int height = popup_height();
    if (app.picker == 2) {
        int lines;
        VisLine *wrapped = wrap_doc(&app.picker_doc, width - 6, &lines);
        free(wrapped);
        int needed = lines + 10;
        if (needed < 18) needed = 18;
        if (height > needed) height = needed;
    }
    int left = (COLS - width) / 2, top = (LINES - height) / 2;
    nhits = 0;
    attrset(A_NORMAL);
    /* Hide background controls while the dialog owns keyboard and mouse input. */
    for (int row = 0; row < LINES - 1; row++) mvhline(row, 0, ' ', COLS);
    mvhline_set(top, left + 1, WACS_HLINE, width - 2);
    mvhline_set(top + height - 1, left + 1, WACS_HLINE, width - 2);
    for (int row = 1; row < height - 1; row++) {
        mvadd_wch(top + row, left, WACS_VLINE);
        mvadd_wch(top + row, left + width - 1, WACS_VLINE);
    }
    mvadd_wch(top, left, WACS_ULCORNER); mvadd_wch(top, left + width - 1, WACS_URCORNER);
    mvadd_wch(top + height - 1, left, WACS_LLCORNER);
    mvadd_wch(top + height - 1, left + width - 1, WACS_LRCORNER);
    attrset(style_attr(ST_TITLE));
    put_clipped(top, left + 3, app.picker == 1 ? " 전체 명령 보기 " : app.picker == 2 ? " 옵션 선택 " :
                app.picker == 3 ? " 파이프와 리다이렉션 사용법 " :
                app.overlay ? " 파일 변경 확인 " : app.show_detail ? " 명령 설명 " : " 도움말 ", width - 10);
    /* Use the same Cancel path as Esc for the close box. */
    attrset(A_NORMAL);
    draw_button(top - 1, left + width - 7, "×", app.picker ? ACT_PICK_CANCEL :
                app.overlay ? ACT_CANCEL : ACT_CLOSE, 0, 5);
    int first, last, total;
    app.picker_left = left; app.picker_top = top; app.picker_width = width;
    app.picker_doc_top = top + 2;
    app.picker_doc_height = height - (app.picker == 2 ? 10 : 7);
    app.picker_input_y = top + height - 8;
    int follow = app.follow_selection;
    if (app.picker) app.follow_selection = app.picker_follow;
    draw_region(app.picker ? &app.picker_doc : app.overlay ? app.overlay :
                app.show_detail ? &app.docs[SCR_DETAIL] : &app.help,
                app.picker ? &app.picker_scroll : app.overlay ? &app.overlay_scroll :
                app.show_detail ? &app.scroll[SCR_DETAIL] : &app.help_scroll,
                app.picker ? (app.picker == 2 && app.picker_edit >= 0 ? MAX_OPTIONS + app.picker_edit : app.picker_selected) : -1,
                left + 3, top + 2, width - 6, app.picker_doc_height, &first, &last, &total);
    app.follow_selection = follow;
    if (app.picker == 2) {
        for (int i = 0; i < MAX_OPTIONS; i++) app.picker_value_y[i] = -1;
        int nv;
        VisLine *v = wrap_doc(&app.picker_doc, width - 6, &nv);
        for (int row = 0; row < app.picker_doc_height; row++) {
            int k = app.picker_scroll + row;
            if (k >= nv) break;
            int id = app.picker_doc.lines[v[k].line].select_id;
            if (id >= MAX_OPTIONS && id < 2 * MAX_OPTIONS && v[k].start == 0)
                app.picker_value_y[id - MAX_OPTIONS] = top + 2 + row;
        }
        free(v);
        draw_picker_values(0);
        attrset(style_attr(ST_CODE));
        int preview_long = display_width(app.picker_preview) > width - 6;
        put_clipped(top + height - 7, left + 3, app.picker_preview, width - (preview_long ? 10 : 6));
        if (preview_long) put_clipped(top + height - 7, left + width - 6, "...", 3);
        attrset(style_attr(ST_WARN));
        int field_error = 0;
        for (int i = 0; i < app.builder.cmd->nopts; i++)
            if (app.picker_value_y[i] >= 0 && app.picker_value_y[i] + 2 < app.picker_doc_top + app.picker_doc_height &&
                !strncmp(app.picker_error, app.builder.cmd->opts[i].name,
                         strlen(app.builder.cmd->opts[i].name))) field_error = 1;
        if (!field_error) put_clipped(top + height - 6, left + 3, app.picker_error, width - 6);
        attrset(A_NORMAL);
    }
    char position[80];
    if (total > app.picker_doc_height)
        snprintf(position, sizeof position, "%d-%d / %d줄  |  휠 또는 PgUp/PgDn", first, last, total);
    else copy_str(position, sizeof position, app.picker == 2 && app.picker_edit != -2 ? "Enter 입력 끝" :
                  app.picker == 3 ? "방향키: 예시 고르기 / Enter: 명령창에 넣기" : "");
    attrset(A_DIM);
    put_clipped(top + height - 5, left + 3, position, width - 6);
    attrset(A_NORMAL);
    int by = top + height - 4;
    if (app.picker) {
        draw_button(by, left + 3, app.picker == 3 ? "닫기" : "취소", ACT_PICK_CANCEL, 0, 14);
        draw_button(by, left + width - 23, app.picker == 2 ? "명령 확인" :
                    app.picker == 3 ? "명령창에 넣기" : "설명 보기", ACT_PICK_APPLY, 1, 20);
    } else if (app.show_detail && !app.overlay) {
        const CommandInfo *cmd = &app.db->cmds[app.detail_index];
        int x = draw_button(by, left + 3, app.detail_more ? "설명 접기" : "설명 펼치기", ACT_MORE, 0, 14);
        if (cmd->nopts) x = draw_button(by, x, "옵션 선택", ACT_OPTIONS, 0, 12);
        draw_button(by, x, is_pinned(app.detail_index) ? "고정 해제" : "고정", ACT_PIN, 0, 10);
        draw_button(by, left + width - 23, "실행 준비", ACT_EXAMPLE, 1, 20);
    } else if (app.overlay) {
        draw_button(by, left + 3, app.an.plan.out_file[0] ? (app.an.plan.out_append ? "파일에 덧붙이기" : "파일 쓰기") : "파일 변경 실행", ACT_CONFIRM, 0, 14);
        draw_button(by, left + width - 23, "취소", ACT_CANCEL, 1, 20);
    } else {
        draw_button(by, left + 3, app.show_context_help ? "화면별 안내 끄기" : "화면별 안내 켜기",
                    ACT_CONTEXT_TOGGLE, 0, 20);
        draw_button(by, left + width - 23, "닫기", ACT_CLOSE, 1, 20);
    }
    attrset(A_NORMAL);
}

static const char *context_hint(void)
{
    switch (app.screen) {
    case SCR_SEARCH:
        if (!app.query.len) return "검색어를 입력하거나 예시 작업을 선택하세요.";
        if (app.searched)
            return app.nitems ? "명령을 고르고 [실행 준비]를 누르세요. 설명은 [설명 보기]."
                              : "검색어를 바꾸거나 [전체 명령 보기]를 누르세요.";
        if (app.suggestion_selected >= 0) return "[결과 보기]를 눌러 검색 결과를 확인하세요.";
        if (app.nsuggestions) return "추천 검색어를 고르거나 [명령어 찾기]를 누르세요.";
        return "검색어를 확인하고 [명령어 찾기]를 누르세요.";
    case SCR_DETAIL:
        return app.guided_prefix && !app.detail_more ? "파일명을 확인하고 [실행 준비]를 누르세요."
                                                     : "명령 설명을 확인하고 [실행 준비]를 누르세요.";
    case SCR_RUN:
        switch (run_action()) {
        case ACT_STOP: return "출력을 확인하고 필요하면 [중지]를 누르세요.";
        case ACT_ANALYZE: return "명령을 입력하거나 수정한 뒤 [명령 확인]을 누르세요.";
        case ACT_RUN: return "명령을 확인하고 [실행하기]를 누르세요.";
        case ACT_FLOW: return "실행 결과를 확인한 뒤 [연결 원리]를 누르세요.";
        default:
            return run_matches_analysis() ? "실행 결과를 확인하고 [명령 고치기]를 누르세요."
                                          : "실행할 수 없는 이유를 확인하고 [다시 입력]을 누르세요.";
        }
    case SCR_FLOW:
        return analysis_matches_input() && app.an.can_run ? "박스를 따라 입력부터 출력까지 확인하세요."
                                                           : "[결과]로 돌아가 실행할 명령을 확인하세요.";
    default:
        return "";
    }
}

static void draw_context_hint(void)
{
    if (!app.show_context_help) return;
    const char *hide = "[숨김]";
    const int hide_width = display_width(hide) + 2, gap = 2;
    int y = LINES - 6;
    int x = frame_left() + TEXT_INSET;
    attr_t muted = style_attr(ST_DIM);
    attrset(muted);
    int used = put_clipped(y, x, context_hint(), frame_width() - hide_width - gap - 2 * TEXT_INSET);
    draw_inline_control(y, x + used + gap, hide_width, hide, ACT_CONTEXT_HIDE, muted);
}

static void draw_search_preview(void)
{
    if (!split_search()) return;
    int left = frame_left() + frame_width() / 2 + TEXT_INSET;
    int width = frame_width() - frame_width() / 2 - 2 * TEXT_INSET;
    attrset(style_attr(ST_DIM));
    for (int y = CONTENT_TOP; y < CONTENT_TOP + content_height(); y++)
        mvadd_wch(y, left - 3, WACS_VLINE);
    Doc preview;
    doc_init(&preview);
    const SearchItem *item = &app.items[app.selected];
    /* 넓은 창에서는 예전 2번 설명 화면의 내용을 그대로 옆에 보여 준다.
     * 가져갈 명령이 아래 고정 예시와 같으면 같은 줄을 두 번 쓰지 않는다. */
    const CommandInfo *cmd = &app.db->cmds[item->cmd_index];
    if (!cmd->has_example || strcmp(cmd->ex.cmd, item->cmdline)) {
        doc_add(&preview, ST_LABEL, "[실행 준비]로 가져갈 명령");
        doc_add(&preview, ST_CODE, "%s", item->cmdline);
        doc_blank(&preview);
    }
    Doc card;
    doc_init(&card);
    view_tui_command(&card, app.db, item->cmd_index, app.al);
    for (int i = 0; i < card.n; i++)
        doc_copy_line(&preview, &card.lines[i]);
    doc_free(&card);
    int scroll = 0, first, last, total;
    draw_region(&preview, &scroll, -1, left, CONTENT_TOP, width,
                content_height(), &first, &last, &total);
    doc_free(&preview);
}

static void render(void)
{
    nhits = 0;
    if (LINES < MIN_ROWS || COLS < MIN_COLS) {
        curs_set(0);
        draw_too_small();
        refresh();
        return;
    }
    attrset(A_NORMAL);
    bkgdset(' ');
    erase();
    /* Search content changes shape at the split-view breakpoint, including
     * resizes delivered while a paste or modal owns keyboard handling. */
    if (app.screen == SCR_SEARCH) rebuild_search();

    int left = frame_left(), width = frame_width();
    int result_screen = !app.running && (app.screen == SCR_RUN || app.screen == SCR_FLOW) && run_matches_analysis();
    int action_width = result_screen ? 12 : 10;
    int quit_x = left + width - action_width;
    int menu_x = quit_x - TOOL_WIDTH - 1;
    draw_button(0, quit_x, result_screen ? "다시 찾기" : "종료",
                result_screen ? ACT_NEW_SEARCH : ACT_QUIT, 0, action_width);
    if (app.show_screens) {
        int tab_width = (quit_x - left) / TAB_COUNT - 1;
        if (tab_width > 18) tab_width = 18;
        for (int i = 0; i < TAB_COUNT; i++) {
            char tab[64];
            snprintf(tab, sizeof tab, "%d %s", i + 1, SCREEN_NAMES[TAB_SCREENS[i]]);
            draw_button(0, left + i * (tab_width + 1), tab, (Action)(ACT_TAB0 + i),
                        TAB_SCREENS[i] == app.screen, tab_width);
        }
    } else {
        int title_x = left;
        if (app.screen != SCR_SEARCH)
            title_x = draw_button(0, left, app.screen == SCR_FLOW ? "결과" : "찾기로",
                                  ACT_BACK, 0, 10) + 1;
        attrset(style_attr(ST_TITLE));
        int title_end = menu_x - 2;
        int next = title_x + put_clipped(1, title_x, "EasySeqRun", title_end - title_x) + 2;
        attrset(A_BOLD);
        next += put_clipped(1, next, app.screen == SCR_SEARCH ? "명령 찾기" : SCREEN_NAMES[app.screen],
                            title_end - next) + 2;
        if (next < title_end) {
            attrset(A_DIM);
            put_clipped(1, next, app.cwd, title_end - next);
        }
        attrset(A_NORMAL);
        draw_button(0, menu_x, "화면 이동", ACT_SCREENS, 0, TOOL_WIDTH);
    }

    /* 2줄: 입력창 또는 부제목 */
    int editing = !app.running && app.editing[app.screen] && !app.overlay && !app.show_help && !app.picker &&
                  !app.show_detail;
    if (app.screen == SCR_SEARCH) {
        draw_edit(3, "검색어> ", &app.query, 0);
    } else if (app.screen == SCR_RUN) {
        draw_edit(3, "명령> ", &app.cmdline, 0);
    } else if (app.screen == SCR_DETAIL) {
        draw_edit(3, "검색어> ", &app.query, 0);
    } else {
        draw_edit(3, "명령> ", &app.cmdline, 0);
    }

    if (app.screen == SCR_SEARCH && app.query.len) {
        int clear_x = left + width - 8;
        attrset(chrome_attr());
        put_clipped(3, clear_x, "× 지우기", 8);
        attrset(A_NORMAL);
        hits[nhits++] = (Hit){clear_x, 3, 8, 1, ACT_CLEAR_QUERY};
    }

    /* Refresh only the presentation; analysis/execution remains explicit. */
    if (app.screen == SCR_DETAIL && app.guided_prefix && !app.detail_more) rebuild_detail();
    if (app.screen == SCR_RUN) rebuild_run();
    /* 창 크기가 바뀌면 연결 그림을 나란히/세로 배치로 다시 정한다. */
    if (app.screen == SCR_FLOW) rebuild_flow();
    /* 내용 */
    const Doc *doc;
    int *scroll;
    int selected = -1;
    doc = &app.docs[app.screen];
    scroll = &app.scroll[app.screen];
    if (app.screen == SCR_SEARCH && app.searched && app.nitems > 0) selected = app.selected;
    Doc body = *doc;
    if (app.screen == SCR_DETAIL && body.n) {
        const CommandInfo *cmd = &app.db->cmds[app.detail_index];
        int tools_width = (cmd->nopts ? 15 : 0) + 17 + 13;
        int title_width = width - tools_width - 2 * TEXT_INSET;
        attrset(A_BOLD | A_UNDERLINE);
        int used = put_clipped(6, left + TEXT_INSET, body.lines[0].text, title_width);
        attrset(A_NORMAL);
        int x = left + TEXT_INSET + used + 2;
        if (cmd->nopts) x = draw_button(5, x, "옵션 선택", ACT_OPTIONS, 0, 14);
        x = draw_button(5, x, app.detail_more ? "설명 접기" : "설명 펼치기", ACT_MORE, 0, 16);
        draw_button(5, x, is_pinned(app.detail_index) ? "고정 해제" : "고정", ACT_PIN, 0, 12);
        body.lines++;
        body.n--;
    }
    int first, last, total;
    draw_region(&body, scroll, selected, left + TEXT_INSET, CONTENT_TOP, body_width(), content_height(),
                &first, &last, &total);
    draw_search_preview();
    draw_suggestions();
    if (app.screen == SCR_DETAIL && app.guided_prefix && !app.detail_more) {
        draw_edit_region(CONTENT_TOP + 1, left, width, "파일> ", &app.guided_file, 0);
        hits[nhits++] = (Hit){left, CONTENT_TOP + 1, width, 1, ACT_GUIDED_FILE};
    }

    /* 3줄: 상태 (실행 판정 + 스크롤 위치) */
    move(4, 0);
    attron(A_DIM);
    mvhline_set(4, left, WACS_HLINE, width);
    attroff(A_DIM);
    char status[256];
    snprintf(status, sizeof status, " ");
    int st_style = ST_DIM;
    int show_record = 0;
    if (app.screen == SCR_RUN && !app.overlay && !app.show_help) {
        char now[MAX_INPUT_BYTES * 4];
        current_cmdline_utf8(now, sizeof now);
        if (!app.analyzed) {
            status[0] = 0;
        } else if (strcmp(now, app.an.input) != 0) {
            snprintf(status, sizeof status, " 입력이 바뀜: Enter로 다시 분석 ");
            st_style = ST_WARN;
        } else if (run_matches_analysis()) {
            show_record = !app.editing[SCR_RUN];
            int ok = view_run_ok(&app.an, &app.run);
            const char *state = app.run.cancelled ? "실행 중지" : app.run.timed_out ? "시간 초과" :
                                ok ? "실행 완료" : "실행 실패";
            snprintf(status, sizeof status, "%s", *scroll > 0 ? state : "");
            st_style = ok ? ST_OK : app.run.cancelled ? ST_WARN : ST_BAD;
        } else if (app.an.can_run) {
            snprintf(status, sizeof status, "%s", app.an.needs_confirm ? " 파일 변경 전 확인 " : "");
            st_style = app.an.needs_confirm ? ST_WARN : ST_OK;
        } else {
            snprintf(status, sizeof status, " 실행 판정: 불가 (아래 이유 참고) ");
            st_style = ST_BAD;
        }
    }
    attron(style_attr(st_style) | A_BOLD);
    int sw = put_clipped(4, left, status, width);
    attroff(style_attr(st_style) | A_BOLD);
    if (show_record) {
        draw_inline_control(4, left + sw + 1, 19, app.result_more ? "실행 기록 접기" : "실행 기록 펼치기",
                            ACT_MORE, has_colors() ? COLOR_PAIR(CP_SELECTED) : A_REVERSE);
        sw += 20;
    }
    /* 찾기, 구성/실행: 입력창 아래 구분선 안에 작게 파이프와 리다이렉션 사용법 (F5).
     * 밑줄 속성은 글자 아래에 그려져 선이 끊겨 보이므로 쓰지 않고, 라벨 오른쪽에도
     * 선을 두 칸 남겨 "---- 라벨 --" 처럼 한 줄로 이어 보이게 한다. */
    int right_edge = left + width;
    if ((app.screen == SCR_SEARCH || app.screen == SCR_RUN) && !app.running) {
        const char *sym = "| < > 기호 사용법 F5";
        int sym_w = display_width(sym) + 2;   /* 양옆 한 칸 공백 */
        if (width - sym_w - 2 > sw + 2) {
            right_edge -= sym_w + 2;
            draw_inline_control(4, right_edge, sym_w, sym, ACT_SYMBOLS, style_attr(ST_DIM));
            right_edge -= 1;
        }
    }
    char pos[96];
    if (total > content_height())
        snprintf(pos, sizeof pos, " %d-%d / %d줄%s ", first, last, total,
                 last < total ? " (아래에 더 있음: PgDn)" : "");
    else
        pos[0] = '\0';
    int pw = display_width(pos);
    if (pw > 0 && right_edge - left - pw > sw + 2)
        put_clipped(4, right_edge - pw, pos, pw);

    draw_actions();
    draw_context_hint();
    /* 긴 상태 메시지는 도움말 버튼과 겹치지 않도록 다음 줄에 둔다. */
    int msg_y = LINES - 2;
    /* 설명 팝업은 맨 아래 줄을 빼고 화면을 덮는다. 팝업 안 [옵션 선택], [고정]의
     * 결과 메시지가 보이도록 그동안은 맨 아래 줄에 쓴다. */
    if (app.show_detail && !app.picker) msg_y = LINES - 1;
    fill_row(LINES - 1, chrome_attr());
    if (!app.show_help && !app.overlay && !app.picker && !app.show_detail && !app.running) {
        const char *label = "[?] 도움말";
        int help_width = display_width(label) + 2;
        int help_x = left + width - help_width;
        draw_inline_control(LINES - 2, help_x, help_width, label, ACT_HELP,
                            has_colors() ? COLOR_PAIR(CP_SELECTED) : A_REVERSE);
        if (display_width(app.msg) > help_x - left - TEXT_INSET)
            msg_y++;
    }
    attron(style_attr(app.msg_style));
    put_clipped(msg_y, left, app.msg, width);
    attroff(style_attr(app.msg_style));

    if (app.overlay || app.show_help || app.picker || app.show_detail) draw_popup();

    /* 커서 */
    if (app.picker == 2 && app.picker_edit != -2) {
        int visible = app.picker_edit == -1 || app.picker_value_y[app.picker_edit] >= 0;
        curs_set(visible);
        if (visible) draw_picker_values(1);
    } else if (app.screen == SCR_DETAIL && app.guided_prefix && app.guided_edit &&
               !app.detail_more && !app.picker && !app.overlay && !app.show_help) {
        curs_set(1);
        draw_edit_region(CONTENT_TOP + 1, left, width, "파일> ", &app.guided_file, 1);
    } else if (editing) {
        curs_set(1);
        if (app.screen == SCR_SEARCH)
            draw_edit(3, "검색어> ", &app.query, 1);
        else
            draw_edit(3, "명령> ", &app.cmdline, 1);
    } else {
        curs_set(0);
    }
    if (app.screen == SCR_SEARCH && !app.query.len && !app.searched &&
        !app.overlay && !app.show_help && !app.picker && !app.show_detail) {
        int cursor_y, cursor_x;
        getyx(stdscr, cursor_y, cursor_x);
        attrset(style_attr(ST_DIM));
        put_clipped(3, left + 12, "예: 줄 수", width - 14);
        attrset(A_NORMAL);
        move(cursor_y, cursor_x);
    }
    refresh();
}

/* ---------------- 동작 ---------------- */

static void go_screen(Screen s)
{
    if (s == SCR_RUN && app.screen != SCR_FLOW && app.screen != SCR_RUN)
        app.run_from_detail = app.screen == SCR_DETAIL;
    if (s == SCR_SEARCH) app.return_catalog = 0;
    app.screen = s;
    app.show_screens = 0;
    app.guided_edit = 0;
    app.show_help = 0;
    app.show_detail = 0;
    if (s == SCR_SEARCH && app.restore_query) {
        app.query = app.prior_query;
        refresh_suggestions();
        app.suggestion_selected = app.prior_candidate < suggestion_count() ? app.prior_candidate : -1;
        app.editing[SCR_SEARCH] = 1;
        app.restore_query = 0;
    }
    if (s == SCR_FLOW) rebuild_flow();
}

static void do_search(void)
{
    wide_to_utf8(app.query.buf, app.query.len, app.query_utf8, sizeof app.query_utf8);
    char *q = trim_in_place(app.query_utf8);
    memmove(app.query_utf8, q, strlen(q) + 1);
    if (app.query_utf8[0] == '\0') {
        app.searched = 0;
        app.nitems = 0;
        app.selected = 0;
        app.scroll[SCR_SEARCH] = 0;
        app.editing[SCR_SEARCH] = 1;
        memset(&app.so, 0, sizeof app.so);
        rebuild_search();
        set_msg(ST_WARN, "검색어를 입력하세요. 예: 복사, 줄 수, 정렬");
        return;
    }
    cmddb_search(app.db, app.query_utf8, &app.so);
    app.search_gen++;
    app.searched = 1;
    app.selected = 0;
    app.follow_selection = 1;
    app.scroll[SCR_SEARCH] = 0;
    rebuild_search();
    if (app.nitems > 0) {
        app.editing[SCR_SEARCH] = 0;
        set_msg(ST_NORMAL, "%s", "");
    } else {
        set_msg(ST_NORMAL, "%s", "");
    }
}

static void load_into_run(const char *cmdline);

/* [시험 병합] 첫 화면의 고정 작업과 예시 작업은 설명 화면을 거치지 않고 바로
 * 구성/실행으로 가져가 분석한다(실행은 하지 않는다). 입력 중 고른 추천 검색어는
 * 검색 결과를 보여 준다. 어느 쪽도 명령을 실행하지 않는다. */
static void choose_suggestion(int index)
{
    int pin_count = home_pin_count();
    if (index < 0 || index >= suggestion_count())
        return;
    int from_home = !app.query.len;
    app.return_catalog = 0;
    app.guided_prefix = NULL;
    if (from_home) {
        /* 찾기로 돌아오면 첫 화면과 고른 항목을 그대로 보여 준다 */
        app.prior_query = app.query;
        app.prior_candidate = index;
        app.restore_query = 1;
    }
    if (index < pin_count) {
        const CommandInfo *c = &app.db->cmds[app.pins.command[index]];
        app.detail_index = app.pins.command[index];
        app.detail_cmdline[0] = '\0';
        app.picked_gen = -1; /* 검색 결과가 아닌 고정 작업에서 고름 */
        load_into_run(c->has_example ? c->ex.cmd : c->name);
        return;
    }
    const char *label = app.query.len ? app.suggestions[index].query : home_example_queries[index - pin_count];
    edit_set_utf8(&app.query, label);
    do_search();
    if (from_home && app.nitems > 0) {
        app.selected = 0;
        select_result_command();
        load_into_run(app.items[0].cmdline);
    }
}

static void accept_search(void)
{
    if (!app.query.len)
        choose_suggestion(current_suggestion());
    else if (!app.searched && app.suggestion_selected >= 0)
        choose_suggestion(app.suggestion_selected);
    else {
        do_search();
        if (!app.nitems && app.nsuggestions > 0)
            choose_suggestion(0);
    }
}

static void do_analyze(void)
{
    char buf[MAX_INPUT_BYTES * 4];
    current_cmdline_utf8(buf, sizeof buf);
    analyze_command(app.db, app.al, buf, &app.an);
    app.analyzed = 1;
    app.detail_cmdline[0] = '\0'; /* analysis now owns the latest edit */
    app.analyzed_gen = app.picked_gen; /* 이 분석은 그때 고른 결과 다음에 일어났다 */
    app.analyzed_row = app.picked_row;
    flushinp(); /* buffered newlines must not become an Execute action */
    app.result_more = 0;
    app.editing[SCR_RUN] = 0;
    app.scroll[SCR_RUN] = 0;
    app.scroll[SCR_FLOW] = 0;   /* 새 명령의 연결 그림은 맨 위부터 보여 준다 */
    rebuild_run();
    rebuild_flow();
    if (app.an.can_run)
        set_msg(ST_NORMAL, "%s", "");
    else
        set_msg(ST_BAD, "명령을 실행할 수 없습니다.");
}

static void load_into_run(const char *cmdline)
{
    edit_set_utf8(&app.cmdline, cmdline);
    go_screen(SCR_RUN);
    do_analyze();
}

static int scroll_key(int *scroll, int is_fn, wint_t ch);

static int handle_paste_key(int is_fn, wint_t ch);

/* A quit request owns input until explicitly confirmed. Enter resumes the current screen. */
static void draw_quit_prompt(void)
{
    render();
    curs_set(0);
    nhits = 0;
    int compact = COLS < 44 || LINES < 9;
    int y = compact ? 0 : (LINES - 7) / 2;
    int x = compact ? 0 : (COLS - 42) / 2;
    attrset(A_NORMAL);
    if (compact) {
        erase();
        put_clipped(0, 0, "종료? y: 종료 / Enter: 계속", COLS);
    } else {
        for (int i = 0; i < 7; i++) mvhline(y + i, x, ' ', 42);
        mvhline_set(y, x, WACS_HLINE, 42);
        mvhline_set(y + 6, x, WACS_HLINE, 42);
        attrset(A_BOLD);
        put_clipped(y + 1, x + 3, "프로그램을 종료할까요?", 36);
        attrset(A_NORMAL);
        draw_button(y + 3, x + 3, "계속 사용", ACT_CANCEL, 1, 16);
        draw_button(y + 3, x + 22, "종료 (y)", ACT_CONFIRM, 0, 16);
    }
    refresh();
}

static void request_quit(void)
{
    int pasted = 0;
    draw_quit_prompt();
    while (!g_term_signal) {
        wint_t key;
        int kind = get_wch(&key);
        if (kind == KEY_CODE_YES && key == KEY_RESIZE) {
            draw_quit_prompt();
            continue;
        }
        if (kind == KEY_CODE_YES && key == KEY_PASTE_BEGIN) pasted = 1;
        if (kind == KEY_CODE_YES && key == KEY_PASTE_END) pasted = 0;
        if (pasted) continue;
        if (kind == OK) {
            if (key == 'y' || key == 'Y') { app.quit = 1; return; }
            if (key == '\r' || key == '\n' || key == KEY_ESC || key == 'n' || key == 'N') return;
        }
        if (kind == KEY_CODE_YES && key == KEY_ENTER) return;
        if (kind == KEY_CODE_YES && key == KEY_MOUSE) {
            MEVENT ev;
            if (getmouse(&ev) != OK || !(ev.bstate & BUTTON1_CLICKED)) continue;
            for (int i = 0; i < nhits; i++) {
                Hit h = hits[i];
                if (ev.x >= h.x && ev.x < h.x + h.width && ev.y >= h.y && ev.y < h.y + h.height) {
                    app.quit = h.action == ACT_CONFIRM;
                    return;
                }
            }
        }
    }
}

static int confirm_dialog(void)
{
    Doc d;
    doc_init(&d);
    view_confirm(&d, &app.an);
    app.overlay = &d;
    flushinp(); /* require a new confirmation, not queued input */
    app.overlay_scroll = 0;
    int answer = 0;
    for (;;) {
        render();
        wint_t ch;
        int r = get_wch(&ch);
        if (g_term_signal || app.quit) {
            app.quit = 1;
            break;
        }
        if (r != ERR && handle_paste_key(r == KEY_CODE_YES, ch)) {
            if (app.quit) break;
            continue;
        }
        if (r == ERR || (r == KEY_CODE_YES && ch == KEY_RESIZE))
            continue;
        /* The small-screen notice is the only visible UI: never accept a hidden
         * destructive confirmation, and make its advertised quit keys global. */
        if (LINES < MIN_ROWS || COLS < MIN_COLS) {
            if (r == OK && (ch == 'q' || ch == 'Q' || ch == KEY_CTRL_C)) {
                request_quit();
                if (app.quit) break;
                continue;
            }
            if (r == OK && (ch == 'n' || ch == 'N' || ch == KEY_ESC))
                break;
            if (r == KEY_CODE_YES && ch == KEY_MOUSE) {
                MEVENT ignored;
                getmouse(&ignored);
            }
            continue;
        }
        if (r == KEY_CODE_YES && ch == KEY_MOUSE) {
            MEVENT ev;
            if (getmouse(&ev) != OK || LINES < MIN_ROWS || COLS < MIN_COLS)
                continue;
            if (ev.bstate & BUTTON4_PRESSED) app.overlay_scroll -= 3;
#ifdef BUTTON5_PRESSED
            if (ev.bstate & BUTTON5_PRESSED) app.overlay_scroll += 3;
#endif
            if (ev.bstate & (BUTTON1_CLICKED | BUTTON1_DOUBLE_CLICKED)) {
                for (int i = 0; i < nhits; i++) {
                    Hit *h = &hits[i];
                    if ((h->action == ACT_CONFIRM || h->action == ACT_CANCEL) &&
                        ev.y >= h->y && ev.y < h->y + h->height && ev.x >= h->x && ev.x < h->x + h->width) {
                        answer = h->action == ACT_CONFIRM;
                        goto done;
                    }
                }
            }
            continue;
        }
        if (scroll_key(&app.overlay_scroll, r == KEY_CODE_YES, ch))
            continue;
        if (r == OK && (ch == 'y' || ch == 'Y')) {
            answer = 1;
            break;
        }
        if (r == OK && (ch == 'n' || ch == 'N' || ch == KEY_ESC || ch == 'q'))
            break;
        if (r == OK && ch == KEY_CTRL_C) {
            request_quit();
            if (app.quit) break;
        }
    }
done:
    app.overlay = NULL;
    doc_free(&d);
    return answer;
}

static int live_run_progress(const RunResult *result, void *context)
{
    long long *last_render = context;
    long long tick = now_ms();
    int repaint = tick - *last_render >= 80;
    int cancel = g_term_signal != 0 || app.quit;
    int resized = 0;

    /* Drain bounded input; pasted text must never activate Stop. */
    for (int i = 0; i < 16 && !cancel; i++) {
        wint_t key;
        int kind = get_wch(&key);
        if (kind == ERR) break;
        int special = kind == KEY_CODE_YES;
        if (handle_paste_key(special, key)) {
            if (app.quit) cancel = 1;
            if (special && key == KEY_RESIZE) resized = repaint = 1;
            continue;
        }
        if (!special && (key == KEY_ESC || key == KEY_CTRL_C)) cancel = 1;
        if (special && key == KEY_RESIZE) resized = repaint = 1;
        if (special && key == KEY_MOUSE) {
            MEVENT event;
            if (getmouse(&event) != OK || resized || LINES < MIN_ROWS || COLS < MIN_COLS ||
                !(event.bstate & (BUTTON1_CLICKED | BUTTON1_DOUBLE_CLICKED))) continue;
            for (int h = 0; h < nhits; h++) {
                Hit b = hits[h];
                if (event.x < b.x || event.x >= b.x + b.width ||
                    event.y < b.y || event.y >= b.y + b.height) continue;
                if (b.action == ACT_STOP) cancel = 1;
                else if (b.action == ACT_CONTEXT_HIDE) {
                    app.show_context_help = 0;
                    repaint = 1;
                }
            }
        }
    }
    if (repaint && !g_term_signal) {
        render();
        *last_render = tick;
    }
    return cancel && !result->cancelled;
}

static void do_run(void)
{
    char now[MAX_INPUT_BYTES * 4];
    current_cmdline_utf8(now, sizeof now);
    if (!app.analyzed || strcmp(now, app.an.input) != 0) {
        do_analyze(); /* 입력이 바뀌었으면 먼저 다시 분석해서 보여 준다 */
        return;
    }
    if (!app.an.can_run) {
        set_msg(ST_BAD, "실행할 수 없는 명령입니다. 이유를 확인하고 e로 고치세요.");
        return;
    }
    /* 분석한 뒤에 파일 상태가 바뀌었을 수 있으므로 (예: 직전 실행이 > 로 파일을 만듦)
     * 실행 직전에 같은 입력을 다시 분석해 판정을 새로 정한다. */
    analyze_command(app.db, app.al, now, &app.an);
    if (!app.an.can_run) {
        app.scroll[SCR_RUN] = 0;
        rebuild_run();
        rebuild_flow();
        set_msg(ST_BAD, "파일 상태가 바뀌어 지금은 실행할 수 없습니다. 아래 이유를 확인하세요.");
        return;
    }
    if (app.an.needs_confirm && !confirm_dialog()) {
        set_msg(ST_NORMAL, "실행을 취소했습니다. 아무것도 실행하지 않았습니다.");
        return;
    }
    if (app.quit || g_term_signal)
        return;

    if (app.has_run) runner_free(&app.run);
    app.running = 1;
    app.has_run = 0;
    app.scroll[SCR_RUN] = 0;
    set_msg(ST_NORMAL, "%s", "");
    render();

    long long last_render = now_ms();
    timeout(0);
    runner_run_live(&app.an.plan, app.timeout_sec, &app.run, live_run_progress, &last_render);
    timeout(INPUT_TIMEOUT_MS);
    /* Discard keys queued during the run, including incomplete framed pastes. */
    flushinp();
    paste_active = paste_invalid = paste_length = 0;
    app.running = 0;
    app.has_run = 1;
    copy_str(app.run_input, sizeof app.run_input, app.an.input);
    rebuild_run();
    rebuild_flow();
    scroll_to_anchor(SCR_RUN);
    if (app.run.setup_failed)
        set_msg(ST_BAD, "실행 준비 중 오류가 있었습니다: %s", app.run.setup_error);
    else if (app.run.cancelled)
        set_msg(ST_WARN, "실행을 중지했습니다.");
    else if (app.run.timed_out)
        set_msg(ST_WARN, "시간 제한으로 강제 종료했습니다. 결과와 안내를 확인하세요.");
    else
        set_msg(ST_OK, "실행을 마쳤습니다 (%.2f초).",
                (double)app.run.elapsed_ms / 1000.0);
}

/* 스크롤 키 처리. 처리했으면 1 */
static int scroll_key(int *scroll, int is_fn, wint_t ch)
{
    int page = (app.show_help || app.overlay || app.show_detail) ? popup_height() - 8 : content_height() - 1;
    if (page < 1)
        page = 1;
    if (!is_fn)
        return 0;
    switch (ch) {
    case KEY_UP:    (*scroll)--; return 1;
    case KEY_DOWN:  (*scroll)++; return 1;
    case KEY_PPAGE: *scroll -= page; return 1;
    case KEY_NPAGE: *scroll += page; return 1;
    case KEY_HOME:  *scroll = 0; return 1;
    case KEY_END:   *scroll = INT_MAX / 2; return 1;
    }
    return 0;
}

static void handle_key(int is_fn, wint_t ch);

static void rebuild_picker(void)
{
    Doc *d = &app.picker_doc;
    doc_clear(d);
    if (app.picker == 1) {
        for (int i = 0; i < app.db->ncmds; i++) {
            doc_add(d, ST_CODE, "%s  | %s", app.db->cmds[i].name, app.db->cmds[i].summary);
            doc_mark_last_selectable(d, i);
        }
        return;
    }
    if (app.picker == 3) {
        view_tui_symbols(d);
        return;
    }
    const CommandInfo *c = app.builder.cmd;
    wide_to_utf8(app.picker_args.buf, app.picker_args.len, app.builder.args, sizeof app.builder.args);
    for (int i = 0; i < c->nopts; i++)
        wide_to_utf8(app.picker_values[i].buf, app.picker_values[i].len,
                     app.builder.values[i], sizeof app.builder.values[i]);
    builder_build(&app.builder, app.picker_preview, sizeof app.picker_preview,
                  app.picker_error, sizeof app.picker_error);
    for (int i = 0; i < c->nopts; i++) {
        doc_add(d, ST_NORMAL, "[%c] %s%s%s", app.builder.on[i] ? 'x' : ' ', c->opts[i].name,
                c->opts[i].value_name ? "  " : "", c->opts[i].value_name ? c->opts[i].value_name : "");
        doc_mark_last_selectable(d, i);
        if (c->opts[i].value_name && app.builder.on[i]) {
            doc_add_ind(d, ST_CODE, 2, "값: "); /* editor paints its bounded row */
            doc_mark_last_selectable(d, MAX_OPTIONS + i);
            if (!strncmp(app.picker_error, c->opts[i].name, strlen(c->opts[i].name)))
                doc_add_ind(d, ST_BAD, 2, "%s", app.picker_error);
        }
        if (i == app.picker_selected) {
            doc_add_ind(d, ST_DIM, 2, "%s", c->opts[i].meaning);
        }
        doc_blank(d);
    }
}

static void picker_open(int kind)
{
    app.picker = kind; app.show_help = 0;
    app.picker_scroll = 0; app.picker_selected = kind == 1 ? app.detail_index : 0;
    app.picker_follow = 1; app.picker_edit = -2;
    if (kind == 2) {
        const CommandInfo *c = &app.db->cmds[app.detail_index];
        char now[MAX_INPUT_BYTES * 4], guided[MAX_INPUT_BYTES + 1];
        current_cmdline_utf8(now, sizeof now);
        const char *base = app.detail_cmdline[0] ? app.detail_cmdline : c->has_example ? c->ex.cmd : c->name;
        /* 같은 검색 결과를 고른 뒤에 고친(분석한) 같은 명령이 있으면 그 명령에서 이어 편집한다.
         * 새 검색이나 다른 결과를 골랐다면 그 결과의 예시가 우선이다(hardening F05). */
        int edited_after_pick = app.picked_gen >= 0 && app.analyzed_gen == app.picked_gen &&
                                app.analyzed_row == app.picked_row;
        if ((!app.detail_cmdline[0] || edited_after_pick) && app.analyzed && !strcmp(now, app.an.input) &&
            app.an.nsegs == 1 && !strcmp(app.an.segs[0].name, c->name)) base = now;
        if (app.guided_prefix) {
            if (!guided_command(guided, sizeof guided)) { app.picker = 0; return; }
            base = guided;
        }
        if (strpbrk(base, "|<>;&") || builder_init(&app.builder, c, base) < 0) {
            app.picker = 0;
            set_msg(ST_WARN, "이 명령은 옵션 창으로 가져올 수 없습니다. [2 구성/실행]에서 직접 수정하세요.");
            return;
        }
        edit_set_utf8(&app.picker_args, app.builder.args);
        for (int i = 0; i < c->nopts; i++) edit_set_utf8(&app.picker_values[i], app.builder.values[i]);
    }
    rebuild_picker();
}

/* ---- [설명 보기] 팝업: 예전 2번 설명 화면의 내용과 버튼 ---- */
static void open_detail(void)
{
    app.detail_more = 0;
    app.scroll[SCR_DETAIL] = 0;
    app.guided_prefix = NULL;
    rebuild_detail();
    app.show_help = 0;
    app.show_detail = 1;
}

static void toggle_detail_more(void)
{
    app.detail_more = !app.detail_more;
    app.scroll[SCR_DETAIL] = 0;
    rebuild_detail();
}

/* 전체 명령 보기에서 열었으면 닫을 때 그 목록으로 돌아간다. */
static void close_detail(void)
{
    app.show_detail = 0;
    if (app.return_catalog) {
        app.return_catalog = 0;
        picker_open(1);
        app.picker_selected = app.catalog_index;
        app.picker_scroll = app.catalog_scroll;
        app.picker_follow = 0;
        rebuild_picker();
    }
}

/* 설명 팝업의 [실행 준비]: 검색에서 고른 예시, 없으면 고정 예시, 없으면 명령 이름 */
static void prepare_run_from_detail(void)
{
    const CommandInfo *c = &app.db->cmds[app.detail_index];
    app.show_detail = 0;
    app.return_catalog = 0;
    load_into_run(app.detail_cmdline[0] ? app.detail_cmdline : c->has_example ? c->ex.cmd : c->name);
}

/* 검색 결과의 [실행 준비]: 고른 결과의 예시 명령을 가져가 분석만 한다. */
static void prepare_run_from_result(void)
{
    select_result_command();
    app.return_catalog = 0;
    load_into_run(app.items[app.selected].cmdline);
}

static void back_from_screen(void)
{
    go_screen(app.screen == SCR_FLOW ? SCR_RUN : SCR_SEARCH);
}

static void picker_apply(void)
{
    if (app.picker == 3) {
        /* 고른 예시를 명령창에 넣고 분석만 한다. 실행은 [실행하기]로. */
        const char *example = view_symbol_example(app.picker_selected);
        app.picker = 0;
        app.show_detail = 0;
        app.return_catalog = 0;
        if (example) {
            load_into_run(example);
            if (app.an.can_run) /* 실행할 수 없으면 분석이 남긴 이유 메시지를 그대로 둔다 */
                set_msg(ST_NORMAL, "예시를 명령창에 넣었습니다. 설명을 확인하고 [실행하기]를 누르세요.");
        }
        return;
    }
    if (app.picker == 1) {
        app.catalog_origin = app.screen;
        app.catalog_index = app.picker_selected;
        app.catalog_scroll = app.picker_scroll;
        app.return_catalog = 1;
        app.detail_index = app.picker_selected;
        app.detail_cmdline[0] = '\0';
        app.picked_gen = -1; /* 검색 결과가 아닌 전체 명령 목록에서 고름 */
        app.picker = 0;
        open_detail();
    } else {
        rebuild_picker();
        if (builder_build(&app.builder, app.picker_preview, sizeof app.picker_preview,
                          app.picker_error, sizeof app.picker_error) != 0) return;
        char command[MAX_INPUT_BYTES + 1];
        copy_str(command, sizeof command, app.picker_preview);
        app.picker = 0;
        app.show_detail = 0;
        app.return_catalog = 0;
        app.guided_prefix = NULL;
        app.detail_cmdline[0] = '\0'; /* this edit now supersedes its search seed */
        load_into_run(command); /* analysis only; never execute from the builder */
    }
}

static void picker_toggle(int index, int edit_value)
{
    if (index < 0 || index >= app.builder.cmd->nopts) return;
    app.picker_selected = index; app.picker_follow = 1;
    builder_select(&app.builder, index, edit_value ? 1 : !app.builder.on[index]);
    app.picker_edit = (app.builder.on[index] && app.builder.cmd->opts[index].value_name) ? index : -2;
}

static void picker_mouse(const MEVENT *ev)
{
    if (ev->bstate & BUTTON4_PRESSED) { app.picker_scroll -= 3; app.picker_follow = 0; return; }
#ifdef BUTTON5_PRESSED
    if (ev->bstate & BUTTON5_PRESSED) { app.picker_scroll += 3; app.picker_follow = 0; return; }
#endif
    if (!(ev->bstate & (BUTTON1_CLICKED | BUTTON1_DOUBLE_CLICKED))) return;
    for (int i = 0; i < nhits; i++) {
        Hit h = hits[i];
        if (ev->y < h.y || ev->y >= h.y + h.height || ev->x < h.x || ev->x >= h.x + h.width) continue;
        if (h.action == ACT_PICK_CANCEL) app.picker = 0;
        else if (h.action == ACT_PICK_APPLY) picker_apply();
        else if (h.action == ACT_PICK_ARGS) app.picker_edit = -1;
        return;
    }
    if (app.picker == 2 && ev->y == app.picker_input_y &&
        ev->x > app.picker_left && ev->x < app.picker_left + app.picker_width - 1) {
        app.picker_edit = -1;
        return;
    }
    if (ev->y < app.picker_doc_top || ev->y >= app.picker_doc_top + app.picker_doc_height ||
        ev->x < app.picker_left + 2 || ev->x >= app.picker_left + app.picker_width - 2) return;
    int nv;
    VisLine *v = wrap_doc(&app.picker_doc, app.picker_width - 6, &nv);
    int k = app.picker_scroll + ev->y - app.picker_doc_top;
    int id = k >= 0 && k < nv ? app.picker_doc.lines[v[k].line].select_id : -1;
    free(v);
    if (id < 0) return;
    if (app.picker == 1) {
        app.picker_selected = id; app.picker_follow = 1;
        picker_apply();
    } else if (app.picker == 3) {
        /* 한 번 클릭은 고르기, 더블클릭은 명령창에 넣기 */
        app.picker_selected = id; app.picker_follow = 1;
        if (ev->bstate & BUTTON1_DOUBLE_CLICKED) picker_apply();
    } else picker_toggle(id >= MAX_OPTIONS ? id - MAX_OPTIONS : id, id >= MAX_OPTIONS);
}

static void picker_key(int is_fn, wint_t ch)
{
    int enter = (!is_fn && (ch == '\n' || ch == '\r')) || (is_fn && ch == KEY_ENTER);
    if (!is_fn && (ch == KEY_ESC || (app.picker_edit == -2 && (ch == 'q' || ch == 'Q')))) {
        app.picker = 0; return;
    }
    if (app.picker == 2 && is_fn && ch == KEY_F(10)) { picker_apply(); return; }
    if (app.picker == 2 && !is_fn && ch == '\t') {
        app.picker_edit = app.picker_edit == -1 ? -2 : -1; return;
    }
    if (app.picker == 2 && app.picker_edit != -2) {
        if (enter) { app.picker_edit = -2; return; }
        app.picker_follow = 1;
        edit_key(app.picker_edit >= 0 ? &app.picker_values[app.picker_edit] : &app.picker_args, is_fn, ch);
        return;
    }
    int count = app.picker == 1 ? app.db->ncmds : app.picker == 3 ? view_symbol_example_count()
                                                                  : app.builder.cmd->nopts;
    if (is_fn) {
        if (ch == KEY_UP && app.picker_selected > 0) app.picker_selected--;
        else if (ch == KEY_DOWN && app.picker_selected + 1 < count) app.picker_selected++;
        else if (ch == KEY_HOME) app.picker_selected = 0;
        else if (ch == KEY_END) app.picker_selected = count > 0 ? count - 1 : 0;
        else if (ch == KEY_PPAGE || ch == KEY_NPAGE) {
            app.picker_scroll += (ch == KEY_NPAGE ? 1 : -1) * (app.picker_doc_height - 1);
            app.picker_follow = 0; return;
        }
        app.picker_follow = 1;
    }
    if ((app.picker == 1 || app.picker == 3) && enter) picker_apply();
    else if (app.picker == 2 && (enter || (!is_fn && ch == ' '))) picker_toggle(app.picker_selected, 0);
    else if (app.picker == 2 && !is_fn && ch == 'v') picker_toggle(app.picker_selected, 1);
    else if (app.picker == 2 && !is_fn && ch == 'a') picker_apply();
}

static void open_help(void)
{
    app.show_help = 1;
    app.help_scroll = 0;
}

static void toggle_context_help(void)
{
    app.show_context_help = !app.show_context_help;
    app.show_help = 0;
}

static void handle_mouse(void)
{
    MEVENT ev;
    if (getmouse(&ev) != OK || LINES < MIN_ROWS || COLS < MIN_COLS)
        return;
    if (app.picker) { picker_mouse(&ev); return; }
    int delta = 0;
    if (ev.bstate & BUTTON4_PRESSED) delta = -3;
#ifdef BUTTON5_PRESSED
    if (ev.bstate & BUTTON5_PRESSED) delta = 3;
#endif
    if (delta) {
        if (app.show_help) app.help_scroll += delta;
        else if (app.show_detail) app.scroll[SCR_DETAIL] += delta;
        else if (ev.y >= CONTENT_TOP && ev.y < CONTENT_TOP + content_height()) {
            app.scroll[app.screen] += delta;
            app.follow_selection = 0;
        }
        return;
    }
    if (!(ev.bstate & (BUTTON1_CLICKED | BUTTON1_DOUBLE_CLICKED)))
        return;
    for (int i = 0; i < nhits; i++) {
        Hit h = hits[i];
        if (ev.y < h.y || ev.y >= h.y + h.height || ev.x < h.x || ev.x >= h.x + h.width)
            continue;
        if (app.show_help) {
            if (h.action == ACT_CLOSE) app.show_help = 0;
            else if (h.action == ACT_CONTEXT_TOGGLE) toggle_context_help();
            return;
        }
        if (app.show_detail) {
            switch (h.action) {
            case ACT_CLOSE: close_detail(); break;
            case ACT_MORE: toggle_detail_more(); break;
            case ACT_OPTIONS: picker_open(2); break;
            case ACT_PIN: toggle_pin(); break;
            case ACT_EXAMPLE: prepare_run_from_detail(); break;
            default: break;
            }
            return;
        }
        if (h.action >= ACT_TAB0 && h.action <= ACT_TAB3) {
            int tab = h.action - ACT_TAB0;
            if (tab < TAB_COUNT) go_screen(TAB_SCREENS[tab]);
            return;
        }
        if (h.action >= ACT_SUGGEST0 && h.action <= ACT_SUGGEST_LAST) {
            int row = h.action - ACT_SUGGEST0;
            if (home_pin_count() && !(ev.bstate & BUTTON1_DOUBLE_CLICKED))
                app.suggestion_selected = row;
            else
                choose_suggestion(row);
            return;
        }
        switch (h.action) {
        case ACT_CATALOG: picker_open(1); break;
        case ACT_SYMBOLS: picker_open(3); break;
        case ACT_OPTIONS:
            if (search_has_selection()) select_result_command();
            picker_open(2);
            break;
        case ACT_CONTEXT_HIDE: app.show_context_help = 0; break;
        case ACT_SEARCH: accept_search(); break;
        case ACT_SCREENS: app.show_screens = !app.show_screens; break;
        case ACT_FLOW: go_screen(SCR_FLOW); break;
        case ACT_PIN:
            if (search_has_selection()) select_result_command();
            toggle_pin();
            break;
        case ACT_GUIDED_FILE: app.guided_edit = 1; break;
        case ACT_UNPIN: unpin_home_selection(); break;
        case ACT_ANALYZE: do_analyze(); break;
        case ACT_RUN: do_run(); break;
        case ACT_EDIT: go_screen(SCR_RUN); app.editing[SCR_RUN] = 1; break;
        case ACT_BACK: back_from_screen(); break;
        case ACT_CLEAR_QUERY:
            edit_clear(&app.query); refresh_suggestions(); app.editing[SCR_SEARCH] = 1;
            set_msg(ST_NORMAL, "%s", ""); break;
        case ACT_OPEN:
            if (search_has_selection()) { select_result_command(); open_detail(); }
            break;
        case ACT_EXAMPLE:
            if (search_has_selection()) prepare_run_from_result();
            break;
        case ACT_THEORY: handle_key(0, 'd'); break;
        case ACT_MORE:
            if (app.screen == SCR_DETAIL) {
                app.guided_edit = 0;
                app.detail_more = !app.detail_more;
                app.scroll[SCR_DETAIL] = 0;
                rebuild_detail();
            } else if (app.screen == SCR_RUN) {
                app.result_more = !app.result_more;
                rebuild_run();
                scroll_to_anchor(SCR_RUN);
            }
            break;
        case ACT_HELP: open_help(); break;
        case ACT_NEW_SEARCH:
            go_screen(SCR_SEARCH);
            edit_clear(&app.query);
            refresh_suggestions();
            app.editing[SCR_SEARCH] = 1;
            set_msg(ST_NORMAL, "%s", "");
            break;
        case ACT_QUIT: request_quit(); break;
        default: break;
        }
        return;
    }
    if (app.show_help || app.show_detail) return;
    if (ev.y == 3 && ev.x >= frame_left() && ev.x < frame_left() + frame_width()) {
        if (app.screen == SCR_DETAIL) go_screen(SCR_SEARCH);
        if (app.screen == SCR_FLOW) go_screen(SCR_RUN);
        app.editing[app.screen] = 1;
        return;
    }
    if (app.screen == SCR_SEARCH && ev.x >= frame_left() && ev.x < frame_left() + TEXT_INSET + body_width() &&
        ev.y >= CONTENT_TOP && ev.y < CONTENT_TOP + content_height()) {
        int nv;
        const Doc *d = &app.docs[SCR_SEARCH];
        VisLine *v = wrap_doc(d, body_width(), &nv);
        int k = app.scroll[SCR_SEARCH] + ev.y - CONTENT_TOP;
        int selected = (k >= 0 && k < nv) ? d->lines[v[k].line].select_id : -1;
        free(v);
        if (selected >= 0 && selected < app.nitems) {
            app.selected = selected;
            app.editing[SCR_SEARCH] = 0;
            app.follow_selection = 0;
            rebuild_search();
            if (ev.bstate & BUTTON1_DOUBLE_CLICKED)
                handle_key(0, '\n');
        }
    }
}

/* Framed paste is collected across input timeouts and terminal resizes. */
static int handle_paste_key(int is_fn, wint_t ch)
{
    if (is_fn && ch == KEY_PASTE_BEGIN) {
        if (paste_active) paste_invalid = 1;
        else { paste_active = 1; paste_invalid = 0; paste_length = 0; }
        return 1;
    }
    if (!paste_active) return is_fn && ch == KEY_PASTE_END;
    if (!is_fn && ch == KEY_CTRL_C) { paste_active = 0; return 0; }
    if (is_fn && ch == KEY_RESIZE) return 1;
    if (!(is_fn && ch == KEY_PASTE_END)) {
        if (is_fn || !iswprint(ch) || paste_length >= MAX_INPUT_BYTES) paste_invalid = 1;
        else paste_text[paste_length++] = (wchar_t)ch;
        return 1;
    }
    paste_active = 0;
    if (paste_invalid) { set_msg(ST_WARN, "붙여넣기는 한 줄, 최대 256바이트만 가능합니다."); return 1; }
    LineEdit *e = NULL;
    if (app.picker == 2 && app.picker_edit != -2)
        e = app.picker_edit >= 0 ? &app.picker_values[app.picker_edit] : &app.picker_args;
    else if (!app.running && !app.picker && !app.show_help && !app.show_detail && !app.overlay &&
             app.editing[app.screen])
        e = app.screen == SCR_RUN ? &app.cmdline : app.screen == SCR_SEARCH ? &app.query : NULL;
    if (!e && !app.running && !app.picker && !app.overlay && !app.show_help &&
        app.screen == SCR_DETAIL && !app.detail_more && app.guided_prefix && app.guided_edit)
        e = &app.guided_file;
    if (e) {
        if (app.picker == 2) app.picker_follow = 1;
        char bytes[MAX_INPUT_BYTES * 4 + 1];
        if (edit_bytes(e) + wide_to_utf8(paste_text, paste_length, bytes, sizeof bytes) > MAX_INPUT_BYTES) {
            set_msg(ST_WARN, "붙여넣기는 최대 256바이트입니다. 입력을 줄여 주세요."); return 1;
        }
        if (e == &app.cmdline && app.msg_style == ST_OK) set_msg(ST_NORMAL, "%s", "");
        for (int i = 0; i < paste_length; i++) edit_key(e, 0, (wint_t)paste_text[i]);
        if (e == &app.query) refresh_suggestions();
    }
    return 1;
}

static void handle_key(int is_fn, wint_t ch)
{
    if (handle_paste_key(is_fn, ch)) return;
    if (!is_fn && ch == KEY_CTRL_C) {
        request_quit();
        return;
    }
    if (is_fn && ch == KEY_MOUSE) {
        handle_mouse();
        return;
    }
    if (is_fn && ch == KEY_RESIZE)
        return; /* 다음 render()에서 새 크기로 그린다 */
    if (LINES < MIN_ROWS || COLS < MIN_COLS) {
        if (!is_fn && (ch == 'q' || ch == 'Q'))
            request_quit();
        return;
    }

    if (app.picker) { picker_key(is_fn, ch); return; }

    if (app.show_help) {
        if (!is_fn && (ch == 'g' || ch == 'G'))
            toggle_context_help();
        else if (!is_fn && (ch == '?' || ch == KEY_ESC || ch == 'q' || ch == 'Q'))
            app.show_help = 0;
        else
            scroll_key(&app.help_scroll, is_fn, ch);
        return;
    }

    int enter = (!is_fn && (ch == '\n' || ch == '\r')) || (is_fn && ch == KEY_ENTER);

    /* [설명 보기] 팝업이 키를 먼저 받는다. */
    if (app.show_detail) {
        if (!is_fn && (ch == KEY_ESC || ch == 'q' || ch == 'Q')) close_detail();
        else if (enter || (!is_fn && (ch == 'r' || ch == 'R'))) prepare_run_from_detail();
        else if (!is_fn && (ch == 'o' || ch == 'O')) toggle_detail_more();
        else if (is_fn && ch == KEY_F(3) && app.db->cmds[app.detail_index].nopts > 0) picker_open(2);
        else if (is_fn && ch == KEY_F(6)) toggle_pin();
        else scroll_key(&app.scroll[SCR_DETAIL], is_fn, ch);
        return;
    }

    if (is_fn && ch == KEY_F(2)) { picker_open(1); return; }
    if (is_fn && ch == KEY_F(5) && !app.running) { picker_open(3); return; }
    if (is_fn && ch == KEY_F(6) && search_has_selection()) { select_result_command(); toggle_pin(); return; }
    if (is_fn && ch == KEY_F(4)) { app.show_screens = !app.show_screens; return; }
    if (is_fn && ch == KEY_F(3) && search_has_selection() &&
        app.db->cmds[app.items[app.selected].cmd_index].nopts > 0) {
        select_result_command();
        picker_open(2);
        return;
    }
    /* 화면 이동: Tab / Shift+Tab 은 입력 중에도 동작 (탭 세 개 사이) */
    if (!is_fn && ch == '\t') {
        go_screen(TAB_SCREENS[(tab_index(app.screen) + 1) % TAB_COUNT]);
        return;
    }
    if (is_fn && ch == KEY_BTAB) {
        go_screen(TAB_SCREENS[(tab_index(app.screen) + TAB_COUNT - 1) % TAB_COUNT]);
        return;
    }

    if (app.screen == SCR_DETAIL && app.guided_prefix && app.guided_edit && !app.detail_more) {
        if (enter || (!is_fn && ch == KEY_ESC)) app.guided_edit = 0;
        else edit_key(&app.guided_file, is_fn, ch);
        return;
    }

    if (app.screen == SCR_SEARCH && !app.searched && is_fn &&
        (ch == KEY_UP || ch == KEY_DOWN)) {
        int next = current_suggestion() + (ch == KEY_DOWN ? 1 : -1);
        if (next >= (app.query.len ? -1 : 0) && next < suggestion_count())
            app.suggestion_selected = next;
        return;
    }

    /* ---- 입력 중 ---- */
    if (app.editing[app.screen]) {
        if (!is_fn && ch == KEY_ESC) {
            app.editing[app.screen] = 0;
            set_msg(ST_NORMAL, "%s", "");
            return;
        }
        if (app.screen == SCR_SEARCH) {
            if (enter) {
                accept_search();
                return;
            }
            if (is_fn && (ch == KEY_UP || ch == KEY_DOWN) && app.searched && app.nitems > 0) {
                app.editing[SCR_SEARCH] = 0;
                return;
            }
            int previous_len = app.query.len;
            edit_key(&app.query, is_fn, ch);
            if (app.query.len != previous_len) refresh_suggestions();
            return;
        }
        if (app.screen == SCR_RUN) {
            if (enter) {
                do_analyze();
                return;
            }
            if (is_fn && (ch == KEY_UP || ch == KEY_DOWN || ch == KEY_PPAGE || ch == KEY_NPAGE)) {
                scroll_key(&app.scroll[SCR_RUN], is_fn, ch);
                return;
            }
            if (app.msg_style == ST_OK) set_msg(ST_NORMAL, "%s", "");
            edit_key(&app.cmdline, is_fn, ch);
            return;
        }
    }

    /* ---- 입력 중이 아닐 때: 공통 단축키 ---- */
    if (!is_fn) {
        switch (ch) {
        case 'q': case 'Q': request_quit(); return;
        case '1': go_screen(SCR_SEARCH); return;
        case '2': go_screen(SCR_RUN); return;
        case '3': case '4': go_screen(SCR_FLOW); return; /* 4: 예전 번호로 눌러도 연결 원리 */
        case '?': open_help(); return;
        case 'o': case 'O':
            if (search_has_selection()) {
                select_result_command();
                open_detail();
            } else if (app.screen == SCR_DETAIL) {
                app.detail_more = !app.detail_more;
                app.scroll[SCR_DETAIL] = 0;
                rebuild_detail();
            } else if (app.screen == SCR_RUN && run_matches_analysis()) {
                app.result_more = !app.result_more;
                rebuild_run();
                scroll_to_anchor(SCR_RUN);
            } else if (app.screen == SCR_FLOW) {
                app.flow_detail = !app.flow_detail;
                app.scroll[SCR_FLOW] = 0;
                rebuild_flow();
            }
            return;
        case '/': case 'e': case 'E':
            if (ch != '/' && app.screen == SCR_DETAIL && app.guided_prefix && !app.detail_more) {
                app.guided_edit = 1;
                return;
            }
            if (app.screen == SCR_SEARCH || app.screen == SCR_RUN) {
                app.editing[app.screen] = 1;
                set_msg(ST_NORMAL, "%s", "");
            } else if (app.screen == SCR_DETAIL || app.screen == SCR_FLOW) {
                go_screen(app.screen == SCR_DETAIL ? SCR_SEARCH : SCR_RUN);
                app.editing[app.screen] = 1;
            }
            return;
        case KEY_ESC:
            if (app.show_screens) { app.show_screens = 0; return; }
            if (app.screen != SCR_SEARCH)
                back_from_screen();
            return;
        }
    }

    /* ---- 화면별 ---- */
    switch (app.screen) {
    case SCR_SEARCH:
        if (enter && !app.searched) { accept_search(); return; }
        if (app.searched && app.nitems > 0) {
            if (is_fn && ch == KEY_UP && app.selected > 0) {
                app.follow_selection = 1;
                app.selected--;
                rebuild_search();
                return;
            }
            if (is_fn && ch == KEY_DOWN && app.selected < app.nitems - 1) {
                app.follow_selection = 1;
                app.selected++;
                rebuild_search();
                return;
            }
            /* Enter, r, 더블클릭: 설명 화면을 거치지 않고 바로 실행 준비(분석만) */
            if (enter || (!is_fn && (ch == 'r' || ch == 'R'))) {
                set_msg(ST_NORMAL, "%s", "");
                prepare_run_from_result();
                return;
            }
        }
        if (enter) {
            app.editing[SCR_SEARCH] = 1;
            return;
        }
        if (!is_fn && iswprint(ch) && !iswspace(ch)) {
            edit_clear(&app.query);
            app.editing[SCR_SEARCH] = 1;
            edit_key(&app.query, 0, ch);
            refresh_suggestions();
            return;
        }
        if (is_fn && (ch == KEY_PPAGE || ch == KEY_NPAGE || ch == KEY_HOME || ch == KEY_END)) {
            app.follow_selection = 0;
            scroll_key(&app.scroll[SCR_SEARCH], is_fn, ch);
        }
        return;

    case SCR_DETAIL: {
        int n = app.db->ncmds;
        if ((!is_fn && ch == 'n') || (is_fn && ch == KEY_RIGHT)) {
            app.guided_prefix = NULL;
            app.detail_index = (app.detail_index + 1) % n;
            app.detail_cmdline[0] = '\0';
            app.scroll[SCR_DETAIL] = 0;
            rebuild_detail();
            return;
        }
        if ((!is_fn && ch == 'p') || (is_fn && ch == KEY_LEFT)) {
            app.guided_prefix = NULL;
            app.detail_index = (app.detail_index + n - 1) % n;
            app.detail_cmdline[0] = '\0';
            app.scroll[SCR_DETAIL] = 0;
            rebuild_detail();
            return;
        }
        if ((!is_fn && (ch == 'r' || ch == 'R')) || enter) {
            const CommandInfo *c = &app.db->cmds[app.detail_index];
            if (app.guided_prefix) {
                char command[MAX_INPUT_BYTES + 1];
                if (guided_command(command, sizeof command)) load_into_run(command);
                return;
            }
            load_into_run(app.detail_cmdline[0] ? app.detail_cmdline : c->has_example ? c->ex.cmd : c->name);
            return;
        }
        scroll_key(&app.scroll[SCR_DETAIL], is_fn, ch);
        return;
    }

    case SCR_RUN:
        if (enter && app.analyzed) {
            char now[MAX_INPUT_BYTES * 4];
            current_cmdline_utf8(now, sizeof now);
            if (!strcmp(now, app.an.input) && !app.an.can_run) {
                app.editing[SCR_RUN] = 1;
                return;
            }
            if (!strcmp(now, app.an.input) && run_matches_analysis()) {
                if (view_run_ok(&app.an, &app.run)) go_screen(SCR_FLOW);
                else app.editing[SCR_RUN] = 1;
                return;
            }
        }
        if (enter || (!is_fn && (ch == 'x' || ch == 'X'))) {
            if (!app.analyzed && app.cmdline.len == 0) {
                app.editing[SCR_RUN] = 1;
                return;
            }
            do_run();
            return;
        }
        scroll_key(&app.scroll[SCR_RUN], is_fn, ch);
        return;

    case SCR_FLOW:
        if (enter || (!is_fn && (ch == 'd' || ch == 'D'))) {
            app.flow_detail = !app.flow_detail;
            app.scroll[SCR_FLOW] = 0;
            rebuild_flow();
            return;
        }
        scroll_key(&app.scroll[SCR_FLOW], is_fn, ch);
        return;

    default:
        return;
    }
}

int ui_main(const CommandDB *db, const AllowList *al, int timeout_sec)
{
    memset(&app, 0, sizeof app);
    app.db = db;
    config_init();
    if (config_dir[0]) pins_load(&app.pins, db, config_dir);
    app.al = al;
    app.timeout_sec = timeout_sec;
    if (!getcwd(app.cwd, sizeof app.cwd))
        copy_str(app.cwd, sizeof app.cwd, "(알 수 없음)");
    for (int s = 0; s < SCR_COUNT; s++)
        doc_init(&app.docs[s]);
    doc_init(&app.picker_doc);
    doc_init(&app.help);
    view_tui_help(&app.help, db);
    app.follow_selection = 1;
    app.screen = SCR_SEARCH;
    app.suggestion_selected = -1;
    app.editing[SCR_SEARCH] = 1;
    app.editing[SCR_RUN] = 1;
    rebuild_all();
    set_msg(ST_NORMAL, "%s", "");

    if (!initscr()) {
        fprintf(stderr, "esr: 화면을 초기화하지 못했습니다\n");
        return 1;
    }
    g_curses_active = 1;
    util_set_fatal_cleanup(ui_cleanup);
    atexit(ui_cleanup);

    /* raw: Ctrl+C, Ctrl+Z가 시그널이 아니라 키로 들어온다.
     *      실행 중에 ESR만 멈추거나 끝나서 터미널이 망가지는 일을 줄인다. */
    raw();
    noecho();
    keypad(stdscr, TRUE);
    define_key("\033[200~", KEY_PASTE_BEGIN);
    define_key("\033[201~", KEY_PASTE_END);
    printf("\033[?2004h"); fflush(stdout);
    mouseinterval(180);
    mousemask(BUTTON1_CLICKED | BUTTON1_DOUBLE_CLICKED | BUTTON4_PRESSED
#ifdef BUTTON5_PRESSED
              | BUTTON5_PRESSED
#endif
              , NULL);
    set_escdelay(50);
    timeout(INPUT_TIMEOUT_MS);
    if (has_colors()) {
        start_color();
        use_default_colors();
        init_pair(CP_TITLE, COLORS >= 256 ? 209 : COLOR_YELLOW, -1);
        init_pair(CP_OK, COLORS >= 256 ? 114 : COLOR_GREEN, -1);
        init_pair(CP_BAD, COLORS >= 256 ? 203 : COLOR_RED, -1);
        init_pair(CP_WARN, COLORS >= 256 ? 221 : COLOR_YELLOW, -1);
        init_pair(CP_CODE, COLORS >= 256 ? 117 : COLOR_CYAN, -1);
        init_pair(CP_STATIC, COLOR_MAGENTA, -1);
        init_pair(CP_REAL, COLOR_GREEN, -1);
        init_pair(CP_THEORY, COLOR_BLUE, -1);
        init_pair(CP_CHROME, COLOR_WHITE, -1);
        init_pair(CP_ACTIVE, COLOR_BLACK, COLORS >= 256 ? 209 : COLOR_YELLOW);
        init_pair(CP_INPUT, COLOR_WHITE, COLORS >= 256 ? 235 : -1);
        init_pair(CP_SELECTED, COLOR_WHITE, COLORS >= 256 ? 238 : COLOR_BLUE);
        init_pair(CP_MUTED, COLORS >= 256 ? 248 : COLOR_WHITE, -1);
    }

    /* 종료 시그널을 받으면 플래그만 세우고, 아래 반복문에서 정상 종료 경로로 나간다.
     * (시그널 처리 함수 안에서 endwin을 부르는 것은 안전하지 않다) */
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_term_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);

    while (!app.quit && !g_term_signal) {
        render();
        wint_t ch;
        int r = get_wch(&ch);
        if (r == ERR)
            continue; /* 시간 초과(시그널 확인용) */
        handle_key(r == KEY_CODE_YES, ch);
    }

    ui_cleanup();
    if (app.has_run)
        runner_free(&app.run);
    for (int s = 0; s < SCR_COUNT; s++)
        doc_free(&app.docs[s]);
    doc_free(&app.picker_doc);
    doc_free(&app.help);
    return 0;
}
