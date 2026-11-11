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
#include "common.h"
#include "doc.h"
#include "parser.h"
#include "runner.h"
#include "util.h"
#include "view.h"

#include <curses.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>

#define KEY_ESC    27
#define KEY_CTRL_C 3
#define KEY_CTRL_U 21
#define INPUT_TIMEOUT_MS 250   /* 종료 시그널 확인 주기 */
#define CONTENT_TOP 5
#define FOOTER_ROWS 5
#define MIN_WRAP_TEXT 24       /* 접힌 줄에 남길 최소 글자 칸 */

typedef enum { SCR_SEARCH, SCR_DETAIL, SCR_RUN, SCR_FLOW, SCR_COUNT } Screen;

static const char *const SCREEN_NAMES[SCR_COUNT] = { "찾기", "설명", "구성/실행", "연결 원리" };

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

    /* 찾기 */
    LineEdit query;
    char query_utf8[MAX_INPUT_BYTES * 2];
    SearchOutput so;
    int searched;
    SearchItem items[MAX_SEARCH_ITEMS];
    int nitems;
    int selected;

    /* 설명 */
    int detail_index;
    int detail_more;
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
    int overlay_scroll;
    int follow_selection; /* 키보드 선택 이동 때만 선택 항목을 자동으로 따라감 */
    const Doc *overlay;   /* 확인 창처럼 잠깐 내용을 덮어 보여 줄 Doc */

    char msg[400];
    int msg_style;
} App;

static App app;                         /* Analysis가 커서 스택 대신 정적 영역에 둔다 */
static volatile sig_atomic_t g_term_signal = 0;
static int g_curses_active = 0;

/* ---------------- 기본 도우미 ---------------- */

static void on_term_signal(int signo)
{
    g_term_signal = signo; /* 시그널 처리 함수에서는 플래그만 바꾼다 */
}

static void ui_cleanup(void)
{
    if (g_curses_active) {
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

enum { CP_TITLE = 1, CP_OK, CP_BAD, CP_WARN, CP_CODE, CP_STATIC, CP_REAL, CP_THEORY, CP_CHROME, CP_ACTIVE, CP_INPUT };

static attr_t style_attr(int style)
{
    int color = has_colors();
    switch (style) {
    case ST_TITLE:  return A_BOLD | (color ? COLOR_PAIR(CP_TITLE) : 0);
    case ST_LABEL:  return A_BOLD;
    case ST_OK:     return color ? COLOR_PAIR(CP_OK) : 0;
    case ST_BAD:    return color ? COLOR_PAIR(CP_BAD) : A_BOLD;
    case ST_WARN:   return color ? COLOR_PAIR(CP_WARN) : 0;
    case ST_DIM:    return A_DIM;
    case ST_CODE:   return color ? COLOR_PAIR(CP_CODE) : 0;
    case ST_STATIC: return A_BOLD | (color ? COLOR_PAIR(CP_STATIC) : A_UNDERLINE);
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
    ACT_EDIT, ACT_THEORY, ACT_HELP, ACT_CLOSE, ACT_QUIT,
    ACT_CONFIRM, ACT_CANCEL, ACT_MORE, ACT_BACK, ACT_DISABLED, ACT_QUERY
} Action;
typedef struct { int x, y, width, height; Action action; } Hit;
static Hit hits[16];
static int nhits;

static attr_t chrome_attr(void)
{
    return has_colors() ? COLOR_PAIR(CP_CHROME) : A_NORMAL;
}

/* 실제 테두리와 여백을 가진 3줄 버튼. 그린 전체 영역이 클릭된다. */
static int draw_button(int y, int x, const char *label, Action action, int primary, int fixed_width)
{
    char text[96];
    size_t len = strlen(label);
    if (len >= 4 && label[0] == '[') {
        snprintf(text, sizeof text, "%.*s", (int)len - 4, label + 2);
    } else {
        copy_str(text, sizeof text, label);
    }
    int width = display_width(text) + 4;
    if (width < 10) width = 10;
    if (fixed_width > width) width = fixed_width;
    if (x + width > COLS - 1 || nhits >= (int)(sizeof hits / sizeof hits[0]))
        return x;
    attr_t a = primary ? (A_BOLD | (has_colors() ? COLOR_PAIR(CP_ACTIVE) : A_REVERSE))
                       : chrome_attr();
    /* No persistent colored blanks: border stays neutral, only inner row is filled. */
    attrset(A_NORMAL);
    for (int row = 0; row < 3; row++) mvhline(y + row, x, ' ', width);
    attrset(action == ACT_DISABLED ? A_DIM : chrome_attr());
    mvhline_set(y, x + 1, WACS_HLINE, width - 2);
    mvhline_set(y + 2, x + 1, WACS_HLINE, width - 2);
    mvadd_wch(y, x, WACS_ULCORNER); mvadd_wch(y, x + width - 1, WACS_URCORNER);
    mvadd_wch(y + 2, x, WACS_LLCORNER); mvadd_wch(y + 2, x + width - 1, WACS_LRCORNER);
    mvadd_wch(y + 1, x, WACS_VLINE); mvadd_wch(y + 1, x + width - 1, WACS_VLINE);
    attrset(action == ACT_DISABLED ? A_DIM : a);
    mvhline(y + 1, x + 1, ' ', width - 2);
    put_clipped(y + 1, x + (width - display_width(text)) / 2, text, width - 2);
    attrset(A_NORMAL);
    if (action != ACT_DISABLED) hits[nhits++] = (Hit){x, y, width, 3, action};
    return x + width + 1;
}

static int draw_tab(int x, const char *text, Action action, int active)
{
    const int width = 16;
    attrset(active ? style_attr(ST_TITLE) : chrome_attr());
    mvhline(1, x, ' ', width);
    mvaddch(1, x, active ? '>' : ' ');
    put_clipped(1, x + 2, text, width - 4);
    attrset(A_NORMAL);
    hits[nhits++] = (Hit){x, 1, width, 1, action};
    return x + width + 2;
}

/* Five stable slots: main action / back or edit / details / help / quit. */
static void draw_actions(void)
{
    int y = LINES - 5;
    Action primary = ACT_SEARCH, secondary = ACT_BACK, more = ACT_DISABLED;
    const char *label = "[ 검색 ]", *back = "[ 검색으로 ]", *details = "[ 자세히 읽기 ]";
    switch (app.screen) {
    case SCR_SEARCH:
        if (app.searched && app.nitems > 0 && !app.editing[SCR_SEARCH]) { label = "[ 설명 읽기 ]"; primary = ACT_OPEN; }
        secondary = ACT_QUERY; back = "[ 다시 입력 ]";
        break;
    case SCR_DETAIL:
        label = "[ 이 명령 가져오기 ]"; primary = ACT_EXAMPLE; more = ACT_MORE;
        if (app.detail_more) details = "[ 간단히 보기 ]";
        break;
    case SCR_RUN: {
        char now[MAX_INPUT_BYTES * 4];
        wide_to_utf8(app.cmdline.buf, app.cmdline.len, now, sizeof now);
        int analyze = app.editing[SCR_RUN] || !app.analyzed || strcmp(now, app.an.input) != 0;
        if (analyze) { label = "[ 명령 확인 ]"; primary = ACT_ANALYZE; }
        else if (app.an.can_run) {
            label = run_matches_analysis() ? "[ 다시 실행 ]" : "[ 실행하기 ]";
            primary = ACT_RUN;
        } else { label = "[ 다시 입력 ]"; primary = ACT_EDIT; }
        back = "[ 수정 ]"; secondary = ACT_EDIT;
        if (run_matches_analysis()) more = ACT_MORE;
        if (app.result_more) details = "[ 간단히 보기 ]";
        break;
    }
    case SCR_FLOW:
        label = "[ 실행 화면 ]"; primary = ACT_EDIT;
        more = ACT_THEORY;
        if (app.flow_detail) details = "[ 간단히 보기 ]";
        break;
    default: break;
    }
    draw_button(y, 2, label, primary, 1, 20);
    draw_button(y, 23, back, secondary, 0, 14);
    draw_button(y, 38, details, more, 0, 16);
    draw_button(y, 55, "[ 도움말 ]", ACT_HELP, 0, 10);
    draw_button(y, 66, "[ 종료 ]", ACT_QUIT, 0, 10);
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
        if (e->len >= MAX_INPUT_BYTES)
            return 1;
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

static void draw_edit(int y, const char *prompt, const LineEdit *e, int active)
{
    fill_row(y, has_colors() ? COLOR_PAIR(CP_INPUT) : A_UNDERLINE);
    attron(has_colors() ? COLOR_PAIR(CP_INPUT) : A_UNDERLINE);
    attron(A_BOLD);
    int pw = put_clipped(y, 2, prompt, COLS - 4);
    attroff(A_BOLD);
    int avail = COLS - pw - 4;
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
    int x = pw + 2, used = 0, cursor_x = pw + 2;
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

/* ---------------- 내용 (Doc) 그리기 ---------------- */

/* 긴 설명은 88칸 안에서 읽는다. 표시/클릭/앵커 모두 같은 폭 사용. */
static int body_width(void) { return COLS - 4 < 88 ? COLS - 4 : 88; }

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

static int content_height(void) { return LINES - CONTENT_TOP - FOOTER_ROWS; }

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
        int is_selected = selected >= 0 && dl->select_id == selected;
        if (is_selected)
            attr = style_attr(ST_TITLE) | A_BOLD;
        int y = top + row;
        if (dl->style == ST_TITLE || dl->style == ST_LABEL || is_selected) {
            attron(attr);
            mvhline(y, left, ' ', width);
            attroff(attr);
        }
        if (is_selected) mvaddch(y, left - 2, '>');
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

static void rebuild_search(void)
{
    if (!app.searched)
        view_tui_home(&app.docs[SCR_SEARCH]);
    else
        app.nitems = view_tui_search(&app.docs[SCR_SEARCH], app.db, &app.so, app.query_utf8,
                                 app.items, app.selected);
    space_paragraphs(&app.docs[SCR_SEARCH]);
}

static void rebuild_detail(void)
{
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
    if (!app.analyzed) {
        doc_clear(d);
        doc_add(d, ST_TITLE, "명령을 확인한 뒤 실행하세요");
        doc_blank(d);
        doc_add(d, ST_LABEL, "1. 위 입력창에 명령 입력");
        doc_add_ind(d, ST_CODE, 2, "cat input.txt | wc -l");
        doc_blank(d);
        doc_add(d, ST_LABEL, "2. [명령 확인] 클릭");
        doc_add_ind(d, ST_NORMAL, 2, "명령의 뜻과 실행 가능 여부를 먼저 보여 줍니다.");
        doc_blank(d);
        doc_add(d, ST_LABEL, "3. 내용을 확인하고 [실행하기] 클릭");
        doc_add_ind(d, ST_NORMAL, 2, "파일을 바꾸는 명령은 한 번 더 확인합니다.");
        doc_blank(d);
        doc_add(d, ST_DIM, "명령 하나 또는 파이프 1개를 지원합니다. 자세한 범위는 [도움말]을 보세요.");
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
    if (app.flow_detail)
        view_flow(&app.docs[SCR_FLOW], app.analyzed ? &app.an : NULL,
                  run_matches_analysis() ? &app.run : NULL, 1);
    else
        view_tui_flow(&app.docs[SCR_FLOW], app.analyzed ? &app.an : NULL);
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
    snprintf(buf, sizeof buf, "터미널이 작습니다: 현재 %dx%d", COLS, LINES);
    put_clipped(0, 0, buf, COLS);
    snprintf(buf, sizeof buf, "최소 %dx%d (가로x세로)가 필요합니다.", MIN_COLS, MIN_ROWS);
    if (LINES > 1)
        put_clipped(1, 0, buf, COLS);
    if (LINES > 2)
        put_clipped(2, 0, "창을 키우면 다시 그립니다. q: 종료", COLS);
}

static const char *key_help(void)
{
    if (app.overlay)
        return "[y] 실행   [n/Esc] 취소";
    if (app.show_help)
        return "휠/방향키 스크롤   ? 또는 Esc: 도움말 닫기";
    int ed = app.editing[app.screen];
    switch (app.screen) {
    case SCR_SEARCH:
        return ed ? "[입력 중] Enter 검색  Esc 입력 끝  Tab 화면 이동  Ctrl+C 종료"
                  : "클릭 선택 / 더블클릭 설명  |  휠 스크롤  |  Enter 설명  r 가져오기  / 검색";
    case SCR_DETAIL:
        return "휠 스크롤  |  Enter 가져오기  o 자세히  n/p 다른 명령  Esc 찾기로";
    case SCR_RUN:
        if (ed)
            return "[입력 중] Enter 분석  Esc 입력 끝  Ctrl+U 지우기  Tab 화면 이동";
        return (app.analyzed && app.an.can_run)
                   ? "Enter 실행  e 고치기  4 연결 원리  위/아래 스크롤  ? 도움말  q 종료"
                   : "e 고치기  위/아래 스크롤  Esc 찾기로  ? 도움말  q 종료";
    case SCR_FLOW:
        return "d 상세 보기  3 실행 결과로  위/아래 스크롤  Esc 찾기로  ? 도움말  q 종료";
    default:
        break;
    }
    return "";
}

static void current_cmdline_utf8(char *buf, size_t size)
{
    wide_to_utf8(app.cmdline.buf, app.cmdline.len, buf, size);
}

static int popup_height(void) { return LINES > 32 ? 28 : LINES - 4; }

/* Centered modal: only its close/commit controls remain clickable. */
static void draw_popup(void)
{
    int width = COLS > 90 ? 76 : COLS - 8;
    int height = popup_height();
    int left = (COLS - width) / 2, top = (LINES - height) / 2;
    nhits = 0;
    for (int row = 0; row < LINES; row++) mvchgat(row, 0, COLS, A_DIM, 0, NULL);
    attrset(A_NORMAL);
    for (int row = 0; row < height; row++) mvhline(top + row, left, ' ', width);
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
    put_clipped(top, left + 3, app.overlay ? " 파일 변경 확인 " : " 도움말 ", width - 10);
    /* Use the same Cancel path as Esc for the close box. */
    attrset(A_NORMAL);
    put_clipped(top, left + width - 5, "[x]", 3);
    hits[nhits++] = (Hit){left + width - 5, top, 3, 1, app.overlay ? ACT_CANCEL : ACT_CLOSE};
    int first, last, total;
    draw_region(app.overlay ? app.overlay : &app.help,
                app.overlay ? &app.overlay_scroll : &app.help_scroll, -1,
                left + 3, top + 2, width - 6, height - 7, &first, &last, &total);
    char position[80];
    snprintf(position, sizeof position, "%d-%d / %d줄  |  휠 또는 PgUp/PgDn", first, last, total);
    attrset(A_DIM);
    put_clipped(top + height - 5, left + 3, position, width - 6);
    attrset(A_NORMAL);
    int by = top + height - 4;
    if (app.overlay) {
        draw_button(by, left + width - 31, "[ 실행하기 ]", ACT_CONFIRM, 0, 15);
        draw_button(by, left + width - 15, "[ 취소 ]", ACT_CANCEL, 1, 12);
    } else draw_button(by, left + width - 17, "[ 닫기 ]", ACT_CLOSE, 1, 14);
    attrset(A_NORMAL);
}

static void render(void)
{
    if (LINES < MIN_ROWS || COLS < MIN_COLS) {
        curs_set(0);
        draw_too_small();
        refresh();
        return;
    }
    attrset(A_NORMAL);
    bkgdset(' ');
    erase();
    nhits = 0;

    /* 0줄: 제목 */
    attron(style_attr(ST_TITLE));
    int x = put_clipped(0, 2, "EasySeqRun | ESR " ESR_VERSION, COLS - 4);
    attroff(style_attr(ST_TITLE));
    attron(A_DIM);
    char right[PATH_MAX + 32];
    snprintf(right, sizeof right, "  현재 디렉터리: %s", app.cwd);
    put_clipped(0, x + 2, right, COLS - x - 3);
    attroff(A_DIM);

    /* 1줄: 탭 */

    int tx = 2;
    for (int tab_index = 0; tab_index < SCR_COUNT; tab_index++) {
        char tab[64];
        snprintf(tab, sizeof tab, "%d %s", tab_index + 1, SCREEN_NAMES[tab_index]);
        tx = draw_tab(tx, tab, (Action)(ACT_TAB0 + tab_index), tab_index == (int)app.screen);
    }
    attron(A_DIM);
    put_clipped(2, 2, "한글 명령어 안내 / 실행 도우미", COLS - 4);
    attroff(A_DIM);

    /* 2줄: 입력창 또는 부제목 */
    int editing = app.editing[app.screen] && !app.overlay && !app.show_help;
    if (app.screen == SCR_SEARCH) {
        draw_edit(3, "검색어> ", &app.query, 0);
    } else if (app.screen == SCR_RUN) {
        draw_edit(3, "명령> ", &app.cmdline, 0);
    } else if (app.screen == SCR_DETAIL) {
        draw_edit(3, "검색어> ", &app.query, 0);
    } else {
        draw_edit(3, "명령> ", &app.cmdline, 0);
    }

    /* 내용 */
    const Doc *doc;
    int *scroll;
    int selected = -1;
    doc = &app.docs[app.screen];
    scroll = &app.scroll[app.screen];
    if (app.screen == SCR_SEARCH && app.searched && app.nitems > 0) selected = app.selected;
    int first, last, total;
    draw_region(doc, scroll, selected, 2, CONTENT_TOP, body_width(), content_height(),
                &first, &last, &total);

    /* 3줄: 상태 (실행 판정 + 스크롤 위치) */
    move(4, 0);
    attron(A_DIM);
    mvhline_set(4, 2, WACS_HLINE, COLS - 4);
    attroff(A_DIM);
    char status[256];
    snprintf(status, sizeof status, " %s ", app.show_help ? "도움말 | 휠로 스크롤하세요" :
             app.overlay ? "파일 변경 확인 | 취소하거나 실행을 선택하세요" :
             app.screen == SCR_SEARCH ? "검색하기 | 클릭으로 선택, 더블클릭으로 설명" :
             app.screen == SCR_DETAIL ? "설명 읽기 | 명령을 가져와 내 파일에 적용해 보세요" :
             app.screen == SCR_FLOW ? "연결 원리 | 데이터가 이동하는 순서입니다" : "명령 확인 후 실행");
    int st_style = ST_DIM;
    if (app.screen == SCR_RUN && !app.overlay && !app.show_help) {
        char now[MAX_INPUT_BYTES * 4];
        current_cmdline_utf8(now, sizeof now);
        if (!app.analyzed) {
            snprintf(status, sizeof status, " 실행 판정: 아직 분석 안 함 ");
        } else if (strcmp(now, app.an.input) != 0) {
            snprintf(status, sizeof status, " 입력이 바뀜: Enter로 다시 분석 ");
            st_style = ST_WARN;
        } else if (app.an.can_run) {
            snprintf(status, sizeof status, " 실행 판정: %s ",
                     app.an.needs_confirm ? "가능 (실행 전 확인 필요)" : "가능");
            st_style = app.an.needs_confirm ? ST_WARN : ST_OK;
        } else {
            snprintf(status, sizeof status, " 실행 판정: 불가 (아래 이유 참고) ");
            st_style = ST_BAD;
        }
    }
    attron(style_attr(st_style) | A_BOLD);
    int sw = put_clipped(4, 2, status, COLS - 4);
    attroff(style_attr(st_style) | A_BOLD);
    char pos[96];
    if (total > content_height())
        snprintf(pos, sizeof pos, " %d-%d / %d줄%s ", first, last, total,
                 last < total ? " (아래에 더 있음: PgDn)" : "");
    else
        pos[0] = '\0';
    int pw = display_width(pos);
    if (pw > 0 && COLS - pw - 2 > sw + 2)
        put_clipped(4, COLS - pw - 2, pos, pw);

    draw_actions();

    /* 메시지와 키 안내 */
    attron(style_attr(app.msg_style));
    put_clipped(LINES - 2, 0, app.msg, COLS);
    attroff(style_attr(app.msg_style));
    fill_row(LINES - 1, chrome_attr());
    attron(chrome_attr());
    put_clipped(LINES - 1, 1, key_help(), COLS - 2);
    attroff(chrome_attr());

    if (app.overlay || app.show_help) draw_popup();

    /* 커서 */
    if (editing) {
        curs_set(1);
        if (app.screen == SCR_SEARCH)
            draw_edit(3, "검색어> ", &app.query, 1);
        else
            draw_edit(3, "명령> ", &app.cmdline, 1);
    } else {
        curs_set(0);
    }
    refresh();
}

/* ---------------- 동작 ---------------- */

static void go_screen(Screen s)
{
    app.screen = s;
    app.show_help = 0;
}

static void do_search(void)
{
    wide_to_utf8(app.query.buf, app.query.len, app.query_utf8, sizeof app.query_utf8);
    char *q = trim_in_place(app.query_utf8);
    memmove(app.query_utf8, q, strlen(q) + 1);
    if (app.query_utf8[0] == '\0') {
        set_msg(ST_WARN, "검색어를 입력하세요. 예: 복사, 줄 수, 정렬");
        return;
    }
    cmddb_search(app.db, app.query_utf8, &app.so);
    app.searched = 1;
    app.selected = 0;
    app.follow_selection = 1;
    app.scroll[SCR_SEARCH] = 0;
    rebuild_search();
    if (app.nitems > 0) {
        app.editing[SCR_SEARCH] = 0;
        set_msg(ST_OK, "%d개를 찾았습니다. 위/아래로 고른 뒤 Enter: 설명, r: 명령 가져가기",
                app.nitems);
    } else {
        set_msg(ST_WARN, "검색 결과가 없습니다. 등록된 키워드를 확인하세요.");
    }
}

static void do_analyze(void)
{
    char buf[MAX_INPUT_BYTES * 4];
    current_cmdline_utf8(buf, sizeof buf);
    analyze_command(app.db, app.al, buf, &app.an);
    app.analyzed = 1;
    app.result_more = 0;
    app.editing[SCR_RUN] = 0;
    app.scroll[SCR_RUN] = 0;
    app.scroll[SCR_FLOW] = 0;   /* 새 명령의 연결 그림은 맨 위부터 보여 준다 */
    rebuild_run();
    rebuild_flow();
    if (app.an.can_run)
        set_msg(app.an.needs_confirm ? ST_WARN : ST_OK, "%s",
                app.an.needs_confirm ? "실행할 수 있습니다. Enter를 누르면 확인 창이 뜹니다."
                                     : "실행할 수 있습니다. Enter: 실행, e: 고치기");
    else
        set_msg(ST_BAD, "실행할 수 없는 명령입니다. 아래 이유를 확인하고 e로 고치세요.");
}

static void load_into_run(const char *cmdline)
{
    edit_set_utf8(&app.cmdline, cmdline);
    go_screen(SCR_RUN);
    do_analyze();
}

static int confirm_dialog(void)
{
    Doc d;
    doc_init(&d);
    view_confirm(&d, &app.an);
    app.overlay = &d;
    app.overlay_scroll = 0;
    int answer = 0;
    for (;;) {
        render();
        wint_t ch;
        int r = get_wch(&ch);
        if (g_term_signal) {
            app.quit = 1;
            break;
        }
        if (r == ERR || (r == KEY_CODE_YES && ch == KEY_RESIZE))
            continue;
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
        if (r == OK && (ch == 'y' || ch == 'Y')) {
            answer = 1;
            break;
        }
        if (r == OK && (ch == 'n' || ch == 'N' || ch == KEY_ESC || ch == 'q'))
            break;
        if (r == OK && ch == KEY_CTRL_C) {
            app.quit = 1;
            break;
        }
    }
done:
    app.overlay = NULL;
    doc_free(&d);
    return answer;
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
    if (app.quit)
        return;

    set_msg(ST_WARN, "실행 중... (최대 %d초, 이 동안 키 입력을 받지 않습니다)", app.timeout_sec);
    render();

    if (app.has_run)
        runner_free(&app.run);
    runner_run(&app.an.plan, app.timeout_sec, &app.run);
    app.has_run = 1;
    copy_str(app.run_input, sizeof app.run_input, app.an.input);
    rebuild_run();
    rebuild_flow();
    scroll_to_anchor(SCR_RUN);
    if (app.run.setup_failed)
        set_msg(ST_BAD, "실행 준비 중 오류가 있었습니다: %s", app.run.setup_error);
    else if (app.run.timed_out)
        set_msg(ST_WARN, "시간 제한으로 강제 종료했습니다. 결과와 안내를 확인하세요.");
    else
        set_msg(ST_OK, "실행을 마쳤습니다 (%.2f초). [자세히 읽기]: 명령 설명과 전체 기록",
                (double)app.run.elapsed_ms / 1000.0);
}

/* 스크롤 키 처리. 처리했으면 1 */
static int scroll_key(int *scroll, int is_fn, wint_t ch)
{
    int page = (app.show_help || app.overlay) ? popup_height() - 8 : content_height() - 1;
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

static void handle_mouse(void)
{
    MEVENT ev;
    if (getmouse(&ev) != OK || LINES < MIN_ROWS || COLS < MIN_COLS)
        return;
    int delta = 0;
    if (ev.bstate & BUTTON4_PRESSED) delta = -3;
#ifdef BUTTON5_PRESSED
    if (ev.bstate & BUTTON5_PRESSED) delta = 3;
#endif
    if (delta) {
        if (ev.y < CONTENT_TOP || ev.y >= LINES - FOOTER_ROWS)
            return;
        if (app.show_help) app.help_scroll += delta;
        else {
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
            return;
        }
        if (h.action >= ACT_TAB0 && h.action <= ACT_TAB3) {
            go_screen((Screen)(h.action - ACT_TAB0));
            return;
        }
        switch (h.action) {
        case ACT_SEARCH: do_search(); break;
        case ACT_QUERY: app.editing[SCR_SEARCH] = 1; break;
        case ACT_ANALYZE: do_analyze(); break;
        case ACT_RUN: do_run(); break;
        case ACT_EDIT: go_screen(SCR_RUN); app.editing[SCR_RUN] = 1; break;
        case ACT_BACK: go_screen(SCR_SEARCH); break;
        case ACT_OPEN:
            app.editing[SCR_SEARCH] = 0;
            handle_key(0, '\n');
            break;
        case ACT_EXAMPLE: handle_key(0, 'r'); break;
        case ACT_THEORY: handle_key(0, 'd'); break;
        case ACT_MORE:
            if (app.screen == SCR_DETAIL) {
                app.detail_more = !app.detail_more;
                app.scroll[SCR_DETAIL] = 0;
                rebuild_detail();
            } else if (app.screen == SCR_RUN) {
                app.result_more = !app.result_more;
                rebuild_run();
                scroll_to_anchor(SCR_RUN);
            }
            break;
        case ACT_HELP: app.show_help = 1; app.help_scroll = 0; break;
        case ACT_QUIT: app.quit = 1; break;
        default: break;
        }
        return;
    }
    if (app.show_help) return;
    if (ev.y == 3) {
        if (app.screen == SCR_DETAIL) go_screen(SCR_SEARCH);
        if (app.screen == SCR_FLOW) go_screen(SCR_RUN);
        app.editing[app.screen] = 1;
        return;
    }
    if (app.screen == SCR_SEARCH && ev.x > 0 && ev.x < COLS - 1 &&
        ev.y >= CONTENT_TOP && ev.y < LINES - FOOTER_ROWS) {
        int nv;
        const Doc *d = &app.docs[SCR_SEARCH];
        VisLine *v = wrap_doc(d, body_width(), &nv);
        int k = app.scroll[SCR_SEARCH] + ev.y - CONTENT_TOP;
        int selected = (k >= 0 && k < nv) ? d->lines[v[k].line].select_id : -1;
        free(v);
        if (!app.searched && selected >= 0 && selected < 4) {
            static const char *quick[] = { "복사", "줄 수", "내용 보기", "정렬" };
            edit_set_utf8(&app.query, quick[selected]);
            do_search();
        } else if (selected >= 0 && selected < app.nitems) {
            app.selected = selected;
            app.editing[SCR_SEARCH] = 0;
            app.follow_selection = 0;
            rebuild_search();
            if (ev.bstate & BUTTON1_DOUBLE_CLICKED)
                handle_key(0, '\n');
        }
    }
}

static void handle_key(int is_fn, wint_t ch)
{
    if (!is_fn && ch == KEY_CTRL_C) {
        app.quit = 1;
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
            app.quit = 1;
        return;
    }

    if (app.show_help) {
        if (!is_fn && (ch == '?' || ch == KEY_ESC || ch == 'q'))
            app.show_help = 0;
        else
            scroll_key(&app.help_scroll, is_fn, ch);
        return;
    }

    /* 화면 이동: Tab / Shift+Tab 은 입력 중에도 동작 */
    if (!is_fn && ch == '\t') {
        go_screen((Screen)((app.screen + 1) % SCR_COUNT));
        return;
    }
    if (is_fn && ch == KEY_BTAB) {
        go_screen((Screen)((app.screen + SCR_COUNT - 1) % SCR_COUNT));
        return;
    }

    int enter = (!is_fn && (ch == '\n' || ch == '\r')) || (is_fn && ch == KEY_ENTER);

    /* ---- 입력 중 ---- */
    if (app.editing[app.screen]) {
        if (!is_fn && ch == KEY_ESC) {
            app.editing[app.screen] = 0;
            set_msg(ST_NORMAL, "입력을 끝냈습니다. 단축키를 쓸 수 있습니다. (/ 또는 e: 다시 입력)");
            return;
        }
        if (app.screen == SCR_SEARCH) {
            if (enter) {
                do_search();
                return;
            }
            if (is_fn && (ch == KEY_UP || ch == KEY_DOWN) && app.searched && app.nitems > 0) {
                app.editing[SCR_SEARCH] = 0;
                return;
            }
            edit_key(&app.query, is_fn, ch);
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
            edit_key(&app.cmdline, is_fn, ch);
            return;
        }
    }

    /* ---- 입력 중이 아닐 때: 공통 단축키 ---- */
    if (!is_fn) {
        switch (ch) {
        case 'q': case 'Q': app.quit = 1; return;
        case '1': go_screen(SCR_SEARCH); return;
        case '2': go_screen(SCR_DETAIL); return;
        case '3': go_screen(SCR_RUN); return;
        case '4': go_screen(SCR_FLOW); return;
        case '?': app.show_help = 1; app.help_scroll = 0; return;
        case 'o': case 'O':
            if (app.screen == SCR_DETAIL) {
                app.detail_more = !app.detail_more;
                app.scroll[SCR_DETAIL] = 0;
                rebuild_detail();
            } else if (app.screen == SCR_RUN && run_matches_analysis()) {
                app.result_more = !app.result_more;
                rebuild_run();
                scroll_to_anchor(SCR_RUN);
            }
            return;
        case '/': case 'e': case 'E':
            if (app.screen == SCR_SEARCH || app.screen == SCR_RUN) {
                app.editing[app.screen] = 1;
                set_msg(ST_NORMAL, "입력 중입니다. Enter: %s, Esc: 입력 끝",
                        app.screen == SCR_SEARCH ? "검색" : "분석");
            } else if (app.screen == SCR_DETAIL || app.screen == SCR_FLOW) {
                go_screen(app.screen == SCR_DETAIL ? SCR_SEARCH : SCR_RUN);
                app.editing[app.screen] = 1;
            }
            return;
        case KEY_ESC:
            if (app.screen != SCR_SEARCH)
                go_screen(SCR_SEARCH);
            return;
        }
    }

    /* ---- 화면별 ---- */
    switch (app.screen) {
    case SCR_SEARCH:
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
            if (enter) {
                app.detail_more = 0;
                app.detail_index = app.items[app.selected].cmd_index;
                app.scroll[SCR_DETAIL] = 0;
                rebuild_detail();
                go_screen(SCR_DETAIL);
                set_msg(ST_NORMAL, "r 또는 Enter: 예시 명령을 구성/실행 화면으로 가져가기");
                return;
            }
            if (!is_fn && (ch == 'r' || ch == 'R')) {
                load_into_run(app.items[app.selected].cmdline);
                return;
            }
        }
        if (enter) {
            app.editing[SCR_SEARCH] = 1;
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
            app.detail_index = (app.detail_index + 1) % n;
            app.scroll[SCR_DETAIL] = 0;
            rebuild_detail();
            return;
        }
        if ((!is_fn && ch == 'p') || (is_fn && ch == KEY_LEFT)) {
            app.detail_index = (app.detail_index + n - 1) % n;
            app.scroll[SCR_DETAIL] = 0;
            rebuild_detail();
            return;
        }
        if ((!is_fn && (ch == 'r' || ch == 'R')) || enter) {
            const CommandInfo *c = &app.db->cmds[app.detail_index];
            load_into_run(c->has_example ? c->ex.cmd : c->name);
            return;
        }
        scroll_key(&app.scroll[SCR_DETAIL], is_fn, ch);
        return;
    }

    case SCR_RUN:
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
        if (!is_fn && (ch == 'd' || ch == 'D')) {
            app.flow_detail = !app.flow_detail;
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
    app.al = al;
    app.timeout_sec = timeout_sec;
    if (!getcwd(app.cwd, sizeof app.cwd))
        copy_str(app.cwd, sizeof app.cwd, "(알 수 없음)");
    for (int s = 0; s < SCR_COUNT; s++)
        doc_init(&app.docs[s]);
    doc_init(&app.help);
    view_tui_help(&app.help, db);
    space_paragraphs(&app.help);
    app.follow_selection = 1;
    app.screen = SCR_SEARCH;
    app.editing[SCR_SEARCH] = 1;
    app.editing[SCR_RUN] = 1;
    rebuild_all();
    set_msg(ST_NORMAL, "하고 싶은 일을 한글로 입력하고 Enter를 누르세요. ?: 도움말 (입력 중에는 Esc 후)");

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
        init_pair(CP_OK, COLOR_GREEN, -1);
        init_pair(CP_BAD, COLOR_RED, -1);
        init_pair(CP_WARN, COLOR_YELLOW, -1);
        init_pair(CP_CODE, COLOR_CYAN, -1);
        init_pair(CP_STATIC, COLOR_MAGENTA, -1);
        init_pair(CP_REAL, COLOR_GREEN, -1);
        init_pair(CP_THEORY, COLOR_BLUE, -1);
        init_pair(CP_CHROME, COLOR_WHITE, -1);
        init_pair(CP_ACTIVE, COLOR_BLACK, COLORS >= 256 ? 209 : COLOR_YELLOW);
        init_pair(CP_INPUT, COLOR_WHITE, COLORS >= 256 ? 235 : -1);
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
    doc_free(&app.help);
    return 0;
}
