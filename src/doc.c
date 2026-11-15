/*
 * doc.c - 화면용 줄 목록 만들기
 */
#include "doc.h"
#include "util.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <limits.h>

#define TAB_STOP 8

void doc_init(Doc *d)
{
    d->lines = NULL;
    d->n = d->cap = 0;
    d->anchor = -1;
}

void doc_clear(Doc *d)
{
    for (int i = 0; i < d->n; i++)
        free(d->lines[i].text);
    d->n = 0;
    d->anchor = -1;
}

void doc_free(Doc *d)
{
    doc_clear(d);
    free(d->lines);
    doc_init(d);
}

/* 화면에 그대로 내보내면 위험하거나 폭 계산이 틀어지는 글자를 바꾼다.
 *  - 탭      : 다음 탭 위치까지 공백
 *  - 제어 문자, 출력 불가 문자, 잘못된 UTF-8 : '?'
 * start_col은 이 텍스트가 놓일 시작 칸 (탭 위치 계산용). */
static char *sanitize(const char *s, size_t len, int start_col)
{
    size_t cap = len * 2 + 16, out = 0;
    char *buf = xmalloc(cap);
    int col = start_col;
    mbstate_t st;
    memset(&st, 0, sizeof st);

    size_t i = 0;
    while (i < len) {
        if (out + TAB_STOP + MB_LEN_MAX + 1 >= cap) {
            cap *= 2;
            buf = xrealloc(buf, cap);
        }
        unsigned char c = (unsigned char)s[i];
        if (c == '\t') {
            int spaces = TAB_STOP - (col % TAB_STOP);
            for (int k = 0; k < spaces; k++)
                buf[out++] = ' ';
            col += spaces;
            i++;
            continue;
        }
        wchar_t wc;
        size_t r = mbrtowc(&wc, s + i, len - i, &st);
        if (r == (size_t)-1 || r == (size_t)-2 || r == 0) {
            memset(&st, 0, sizeof st);
            buf[out++] = '?';
            col++;
            i++;
            continue;
        }
        int w = wcwidth(wc);
        if (w < 0 || !iswprint((wint_t)wc)) {
            buf[out++] = '?';
            col++;
        } else {
            memcpy(buf + out, s + i, r);
            out += r;
            col += w;
        }
        i += r;
    }
    buf[out] = '\0';
    return buf;
}

static void push_line(Doc *d, int style, int cont_indent, char *owned_text)
{
    if (d->n == d->cap) {
        d->cap = d->cap ? d->cap * 2 : 32;
        d->lines = xrealloc(d->lines, (size_t)d->cap * sizeof *d->lines);
    }
    d->lines[d->n].text = owned_text;
    d->lines[d->n].style = style;
    d->lines[d->n].cont_indent = cont_indent;
    d->lines[d->n].select_id = -1;
    d->n++;
}

static void add_indented(Doc *d, int style, int indent, const char *text)
{
    char *clean = sanitize(text, strlen(text), indent);
    size_t n = strlen(clean);
    char *line = xmalloc((size_t)indent + n + 1);
    memset(line, ' ', (size_t)indent);
    memcpy(line + indent, clean, n + 1);
    free(clean);
    push_line(d, style, indent, line);
}

void doc_copy_line(Doc *d, const DocLine *line)
{
    int style = line->style, indent = line->cont_indent, selected = line->select_id;
    char *text = xstrdup(line->text);
    push_line(d, style, indent, text);
    d->lines[d->n - 1].select_id = selected;
}

void doc_add(Doc *d, int style, const char *fmt, ...)
{
    char tmp[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    add_indented(d, style, 0, tmp);
}

void doc_add_ind(Doc *d, int style, int indent, const char *fmt, ...)
{
    char tmp[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    add_indented(d, style, indent, tmp);
}

void doc_add_bullet(Doc *d, int style, int indent, const char *fmt, ...)
{
    char tmp[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    char line[2100];
    snprintf(line, sizeof line, "- %s", tmp);
    add_indented(d, style, indent, line);
    d->lines[d->n - 1].cont_indent = indent + 2;
}

void doc_add_row(Doc *d, int style, int indent, const int *widths,
                 const char *const *cells, int ncells)
{
    char line[4096];
    size_t pos = 0;
    int col = indent;
    for (int k = 0; k < indent && pos < sizeof line - 1; k++)
        line[pos++] = ' ';

    int target = indent;
    for (int c = 0; c < ncells; c++) {
        char *clean = sanitize(cells[c], strlen(cells[c]), col);
        size_t n = strlen(clean);
        if (pos + n + 2 < sizeof line) {
            memcpy(line + pos, clean, n);
            pos += n;
            col += display_width(clean);
        }
        free(clean);
        if (c < ncells - 1) {
            target += widths[c];
            /* 칸 폭보다 길면 최소 한 칸은 띄운다 */
            int spaces = target - col;
            if (spaces < 1)
                spaces = 1;
            for (int k = 0; k < spaces && pos < sizeof line - 1; k++)
                line[pos++] = ' ';
            col += spaces;
        }
    }
    line[pos] = '\0';
    push_line(d, style, target, xstrdup(line));
}

int doc_add_block(Doc *d, int style, int indent, const char *text, size_t len,
                  int max_lines, int *stopped)
{
    int added = 0;
    size_t start = 0;
    if (stopped)
        *stopped = 0;
    while (start < len) {
        if (added >= max_lines) {
            if (stopped)
                *stopped = 1;
            break;
        }
        size_t end = start;
        while (end < len && text[end] != '\n')
            end++;
        char *clean = sanitize(text + start, end - start, 0);
        size_t n = strlen(clean);
        char *line = xmalloc((size_t)indent + n + 1);
        memset(line, ' ', (size_t)indent);
        memcpy(line + indent, clean, n + 1);
        free(clean);
        push_line(d, style, indent, line);
        added++;
        start = end + 1; /* '\n' 건너뜀. 마지막 줄에 '\n'이 없어도 그 줄은 추가됨 */
    }
    return added;
}

void doc_blank(Doc *d) { push_line(d, ST_NORMAL, 0, xstrdup("")); }

void doc_set_anchor(Doc *d) { d->anchor = d->n; }

void doc_mark_last_selectable(Doc *d, int select_id)
{
    if (d->n > 0)
        d->lines[d->n - 1].select_id = select_id;
}
