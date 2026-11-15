/*
 * doc.h - 화면에 보여 줄 "문서"(줄 목록)
 *
 * view.c가 검색 결과, 설명, 실행 결과 등을 Doc으로 만든다.
 * 같은 Doc을 ui.c(ncursesw 화면)와 cli.c(테스트용 텍스트 출력)가
 * 함께 사용하므로, 테스트에서 확인한 문구가 화면 문구와 같다.
 */
#ifndef ESR_DOC_H
#define ESR_DOC_H

#include <stddef.h>

typedef enum {
    ST_NORMAL = 0,
    ST_TITLE,   /* 구역 제목 */
    ST_LABEL,   /* 작은 제목, 표의 머리글 */
    ST_OK,      /* 성공, 실행 가능 */
    ST_BAD,     /* 실패, 실행 불가 */
    ST_WARN,    /* 주의 */
    ST_DIM,     /* 덜 중요한 안내 */
    ST_CODE,    /* 명령이나 프로그램 출력 */
    ST_STATIC,  /* [고정 예시] 표시 */
    ST_REAL,    /* [실행 결과], [실행 기록] 표시 */
    ST_THEORY,  /* [일반 원리] 표시 */
    ST_COUNT
} LineStyle;

typedef struct {
    char *text;       /* 출력 가능한 UTF-8 (탭, 제어 문자는 이미 바뀜) */
    int style;
    int cont_indent;  /* 줄이 길어 접힐 때 다음 줄의 들여쓰기 칸 수 */
    int select_id;    /* 선택 가능한 줄이면 0 이상, 아니면 -1 */
} DocLine;

typedef struct {
    DocLine *lines;
    int n, cap;
    int anchor;       /* 화면을 처음 열 때 보여 줄 줄 번호 (-1이면 맨 위) */
} Doc;

void doc_init(Doc *d);
void doc_clear(Doc *d);
void doc_free(Doc *d);

/* printf 형식으로 한 줄 추가. 탭/제어 문자/잘못된 UTF-8은 안전하게 바꾼다. */
void doc_add(Doc *d, int style, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

/* 들여쓰기와 접힘 들여쓰기를 지정해 한 줄 추가 */
void doc_add_ind(Doc *d, int style, int indent, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));

/* "- " 로 시작하는 목록 한 줄. 접히면 "- " 뒤에 맞춰 들여쓴다. */
void doc_add_bullet(Doc *d, int style, int indent, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));

/* 칸을 맞춘 표의 한 줄. widths는 마지막 칸을 뺀 칸들의 폭(터미널 칸 수). */
void doc_add_row(Doc *d, int style, int indent, const int *widths,
                 const char *const *cells, int ncells);

/* 여러 줄 텍스트(프로그램 출력 등)를 줄 단위로 추가. 추가한 줄 수를 돌려준다.
 * max_lines를 넘으면 멈추고, *stopped 에 1을 넣는다. */
int doc_add_block(Doc *d, int style, int indent, const char *text, size_t len,
                  int max_lines, int *stopped);

void doc_blank(Doc *d);
void doc_set_anchor(Doc *d);
/* 마지막에 추가한 줄을 선택 가능한 줄로 표시 */
void doc_mark_last_selectable(Doc *d, int select_id);

/* Copy an already sanitized line without a printf buffer size limit. */
void doc_copy_line(Doc *d, const DocLine *line);

#endif
