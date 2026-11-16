/*
 * parser.c - 입력한 명령 분석
 *
 * 이 모듈은 셸(bash)을 흉내 내지 않는다. 공백으로 나눈 단어와 몇 가지 기호만
 * 알아보고, 셸이 특별하게 해석하는 글자(따옴표, *, $ ...)가 하나라도 있으면
 * "지원하지 않음"으로 표시해 실행하지 않는다.
 */
#include "parser.h"
#include "util.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

/* ---------------- 조각(토큰) ---------------- */

typedef struct {
    TokKind kind;
    char text[MAX_WORD_BYTES];
    int bad;            /* 단어 안의 특수문자 종류 (BC_* 비트) */
} Token;

/* 단어 안에 있으면 지원하지 않는 특수문자 */
enum {
    BC_QUOTE    = 1 << 0,
    BC_ESCAPE   = 1 << 1,
    BC_GLOB     = 1 << 2,
    BC_DOLLAR   = 1 << 3,
    BC_BACKTICK = 1 << 4,
    BC_BRACE    = 1 << 5,
    BC_TILDE    = 1 << 6,
    BC_HASH     = 1 << 7,
    BC_BANG     = 1 << 8
};

static const struct {
    int flag;
    const char *chars;
    const char *desc;
} BAD_CHARS[] = {
    { BC_QUOTE,    "'\"",  "따옴표(' 또는 \")는 지원하지 않습니다. 공백 없는 단어만 입력하세요." },
    { BC_ESCAPE,   "\\",   "이스케이프 문자(\\)는 지원하지 않습니다." },
    { BC_GLOB,     "*?[]", "와일드카드(*, ?, [ ])는 지원하지 않습니다. 파일 이름을 직접 입력하세요." },
    { BC_DOLLAR,   "$",    "$ 를 쓰는 환경변수 치환($HOME)이나 명령 치환($( ))은 지원하지 않습니다." },
    { BC_BACKTICK, "`",    "역따옴표(`)를 쓰는 명령 치환은 지원하지 않습니다." },
    { BC_BRACE,    "{}",   "중괄호 확장({ })은 지원하지 않습니다." },
    { BC_TILDE,    "~",    "~ (홈 디렉터리 확장)는 지원하지 않습니다. 경로를 직접 입력하세요." },
    { BC_HASH,     "#",    "# (셸 주석)은 지원하지 않습니다." },
    { BC_BANG,     "!",    "! (셸의 기록 확장 등)는 지원하지 않습니다." },
};
#define N_BAD_CHARS ((int)(sizeof BAD_CHARS / sizeof BAD_CHARS[0]))

static int bad_char_flag(char c)
{
    for (int i = 0; i < N_BAD_CHARS; i++)
        if (strchr(BAD_CHARS[i].chars, c))
            return BAD_CHARS[i].flag;
    return 0;
}

static int is_op_char(char c)
{
    return c == '|' || c == '&' || c == ';' || c == '<' || c == '>' ||
           c == '(' || c == ')';
}

static int is_separator(TokKind k)
{
    return k == TK_PIPE || k == TK_OR || k == TK_AND || k == TK_BG ||
           k == TK_SEMI || k == TK_OP_OTHER;
}

static int is_redirect(TokKind k)
{
    return k == TK_REDIR_IN || k == TK_REDIR_OUT || k == TK_REDIR_APPEND ||
           k == TK_REDIR_OTHER;
}

static int all_digits(const char *s)
{
    if (!*s)
        return 0;
    for (; *s; s++)
        if (!isdigit((unsigned char)*s))
            return 0;
    return 1;
}

/* 기호 하나를 읽어 종류와 길이를 정한다. */
static TokKind read_operator(const char *s, int *len)
{
    char c = s[0], d = s[1];
    *len = 1;
    switch (c) {
    case '|':
        if (d == '|') { *len = 2; return TK_OR; }
        if (d == '&') { *len = 2; return TK_OP_OTHER; }
        return TK_PIPE;
    case '&':
        if (d == '&') { *len = 2; return TK_AND; }
        if (d == '>') { *len = (s[2] == '>') ? 3 : 2; return TK_REDIR_OTHER; }
        return TK_BG;
    case ';':
        return TK_SEMI;
    case '(':
        return TK_LPAREN;
    case ')':
        return TK_RPAREN;
    case '<':
        if (d == '<') { *len = (s[2] == '<') ? 3 : 2; return TK_REDIR_OTHER; }
        if (d == '>' || d == '&') { *len = 2; return TK_REDIR_OTHER; }
        return TK_REDIR_IN;
    case '>':
        if (d == '>') { *len = 2; return TK_REDIR_APPEND; }
        if (d == '&' || d == '|') { *len = 2; return TK_REDIR_OTHER; }
        return TK_REDIR_OUT;
    }
    return TK_NONE;
}

/* 입력을 조각으로 나눈다. 조각 수가 max를 넘으면 -1. */
static int tokenize(const char *s, Token *toks, int max)
{
    int n = 0;
    int last_word_end = -1;
    int i = 0;
    while (s[i]) {
        if (s[i] == ' ' || s[i] == '\t') {
            i++;
            continue;
        }
        if (is_op_char(s[i])) {
            int len;
            TokKind k = read_operator(s + i, &len);
            /* 2>file 처럼 숫자 바로 뒤에 붙은 리다이렉션은 "fd 번호 지정"이다.
             * 숫자를 인자로 잘못 설명하지 않도록 하나의 기호로 합친다. */
            if (is_redirect(k) && n > 0 && toks[n - 1].kind == TK_WORD &&
                last_word_end == i && all_digits(toks[n - 1].text)) {
                Token *prev = &toks[n - 1];
                size_t pl = strlen(prev->text);
                prev->kind = TK_REDIR_OTHER;
                snprintf(prev->text + pl, sizeof prev->text - pl, "%.*s", len, s + i);
            } else {
                if (n >= max)
                    return -1;
                toks[n].kind = k;
                snprintf(toks[n].text, sizeof toks[n].text, "%.*s", len, s + i);
                toks[n].bad = 0;
                n++;
            }
            i += len;
            continue;
        }
        /* 단어: 공백이나 기호가 나올 때까지 */
        if (n >= max)
            return -1;
        int start = i, bad = 0;
        while (s[i] && s[i] != ' ' && s[i] != '\t' && !is_op_char(s[i])) {
            bad |= bad_char_flag(s[i]);
            i++;
        }
        toks[n].kind = TK_WORD;
        snprintf(toks[n].text, sizeof toks[n].text, "%.*s", i - start, s + start);
        toks[n].bad = bad;
        n++;
        last_word_end = i;
    }
    return n;
}

/* ---------------- 결과 기록 도우미 ---------------- */

static ExplainPart *add_part(Analysis *a, int seg, ExplainStatus st,
                             const char *text, const char *kind,
                             const char *fmt, ...)
    __attribute__((format(printf, 6, 7)));

static ExplainPart *add_part(Analysis *a, int seg, ExplainStatus st,
                             const char *text, const char *kind,
                             const char *fmt, ...)
{
    if (st == EX_UNKNOWN)
        a->n_unknown++;
    else if (st == EX_UNSUPPORTED)
        a->n_unsupported++;
    if (a->nparts >= MAX_PARTS) {
        a->parts_truncated = 1;
        return NULL;
    }
    ExplainPart *p = &a->parts[a->nparts++];
    copy_str(p->text, sizeof p->text, text);
    copy_str(p->kind_label, sizeof p->kind_label, kind);
    p->status = st;
    p->segment = seg;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p->meaning, sizeof p->meaning, fmt, ap);
    va_end(ap);
    return p;
}

static void add_reason(Analysis *a, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

static void add_reason(Analysis *a, const char *fmt, ...)
{
    char tmp[sizeof a->reasons[0]];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    for (int i = 0; i < a->nreasons; i++)
        if (strcmp(a->reasons[i], tmp) == 0)
            return; /* 같은 이유는 한 번만 */
    if (a->nreasons < MAX_REASONS)
        copy_str(a->reasons[a->nreasons++], sizeof a->reasons[0], tmp);
}

static void add_note(Analysis *a, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

static void add_note(Analysis *a, const char *fmt, ...)
{
    if (a->nnotes >= MAX_NOTES)
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(a->notes[a->nnotes++], sizeof a->notes[0], fmt, ap);
    va_end(ap);
}

static void bad_char_meaning(int bad, char *buf, size_t size)
{
    size_t used = snprintf(buf, size, "지원하지 않는 특수문자가 있습니다:");
    for (int i = 0; i < N_BAD_CHARS && used < size; i++)
        if (bad & BAD_CHARS[i].flag)
            used += snprintf(buf + used, size - used, " %s", BAD_CHARS[i].chars);
    if (used < size)
        snprintf(buf + used, size - used, " (셸처럼 해석하지 않음)");
}

/* ---------------- 명령 구간 하나 설명 ---------------- */

typedef struct {
    const CommandInfo *ci;   /* 설명 데이터 (없으면 NULL) */
    int unregistered_opt;    /* 등록되지 않은 옵션이 있음 */
    int missing_value;       /* 값을 받는 옵션에 값이 없음 */
    int file_args;           /* 파일 역할 인자 개수 (표준 입력 안내용) */
    int nplain;              /* 옵션이 아닌 일반 인자 개수 */
} SegInfo;

static void set_arg_role(ExplainPart *p, const ArgRole *role, const CommandInfo *ci)
{
    if (!p)
        return;
    if (role && role->label) {
        snprintf(p->kind_label, sizeof p->kind_label, "인자(%s)", role->label);
        copy_str(p->meaning, sizeof p->meaning, role->desc);
    } else if (ci) {
        copy_str(p->kind_label, sizeof p->kind_label, "인자");
        copy_str(p->meaning, sizeof p->meaning, "명령에 그대로 전달되는 값입니다.");
    }
}

static void explain_option(Analysis *a, int seg, SegInfo *si, const char *cmdname,
                           const char *word, const OptionInfo **pending)
{
    const CommandInfo *ci = si->ci;
    if (!ci) {
        add_part(a, seg, EX_UNKNOWN, word, "옵션?",
                 "옵션처럼 보이지만, 이 명령의 설명 데이터가 없어 해석하지 않습니다.");
        si->unregistered_opt = 1;
        return;
    }
    if (strcmp(word, "--") == 0) {
        add_part(a, seg, EX_UNKNOWN, word, "옵션",
                 "-- (옵션의 끝 표시)는 이 초안에서 해석하지 않습니다.");
        si->unregistered_opt = 1;
        return;
    }
    if (word[1] == '-') { /* 긴 옵션: 명령마다 따로 등록 */
        const OptionInfo *o = cmddb_find_option(ci, word);
        if (o) {
            add_part(a, seg, EX_OK, word, "긴 옵션", "%s", o->meaning);
        } else {
            add_part(a, seg, EX_UNKNOWN, word, "긴 옵션",
                     "설명이 준비되지 않았습니다. man %s 로 직접 확인하세요.", cmdname);
            si->unregistered_opt = 1;
        }
        return;
    }
    /* head -1 처럼 "-숫자" 형식을 받는 명령은 데이터에 numeric_opt로 등록한다 */
    int digits_only = 1;
    for (const char *q = word + 1; *q; q++)
        if (!isdigit((unsigned char)*q))
            digits_only = 0;
    if (digits_only && ci->numeric_opt) {
        add_part(a, seg, EX_OK, word, "옵션(-숫자)", "%s", ci->numeric_opt);
        return;
    }
    if (strlen(word) > 2) {
        char first[3] = { '-', word[1], '\0' };
        const OptionInfo *fo = cmddb_find_option(ci, first);
        if (fo && fo->value_name)
            add_part(a, seg, EX_OK, word, "옵션+값",
                     "옵션(%s)과 그 값(%s)을 붙여 쓴 것입니다.", first, word + 2);
        else
            add_part(a, seg, EX_OK, word, "묶인 옵션",
                     "짧은 옵션을 붙여 쓴 것입니다. 한 글자씩 나누어 읽고, 값을 받는 "
                     "옵션이 나오면 그 뒤의 글자는 값으로 읽습니다.");
    }

    for (int i = 1; word[i]; i++) {
        char opt[3] = { '-', word[i], '\0' };
        /* 같은 옵션 글자라도 명령마다 뜻이 다르므로 ci(명령)와 함께 조회한다 */
        const OptionInfo *o = cmddb_find_option(ci, opt);
        if (!o) {
            add_part(a, seg, EX_UNKNOWN, opt, "옵션",
                     "설명이 준비되지 않았습니다. man %s 로 직접 확인하세요.", cmdname);
            si->unregistered_opt = 1;
            continue;
        }
        if (o->value_name) {
            add_part(a, seg, EX_OK, opt, "옵션", "%s (값: %s)", o->meaning, o->value_name);
            if (word[i + 1]) {
                /* -n5 처럼 붙여 쓴 경우 나머지 글자 전체가 값 */
                add_part(a, seg, EX_OK, word + i + 1, "옵션 값",
                         "%s 옵션의 값(%s)입니다. 옵션 바로 뒤에 붙여 썼습니다.",
                         opt, o->value_name);
            } else {
                *pending = o; /* 다음 단어가 값 */
            }
            return;
        }
        add_part(a, seg, EX_OK, opt, "옵션", "%s", o->meaning);
    }
}

static void explain_redirect(Analysis *a, int seg, Segment *S, const Token *op,
                             const Token *target)
{
    char text[sizeof a->parts[0].text];
    snprintf(text, sizeof text, "%s %s", op->text, target ? target->text : "");

    if (op->kind == TK_REDIR_OTHER) {
        add_part(a, seg, EX_UNSUPPORTED, text, "리다이렉션",
                 "이 초안에서 설명하지 않는 리다이렉션입니다. (2>, &>, << 등)");
        add_reason(a, "%s : 이 형식의 리다이렉션은 지원하지 않습니다.", op->text);
        return;
    }
    a->has_redirect = 1;
    if (!target) {
        add_part(a, seg, EX_UNSUPPORTED, op->text, "리다이렉션",
                 "리다이렉션 뒤에 파일 이름이 없습니다.");
        add_reason(a, "%s 뒤에 파일 이름이 없습니다.", op->text);
        return;
    }
    if (S->nredirs < MAX_REDIRS) {
        S->redirs[S->nredirs].op = op->kind;
        copy_str(S->redirs[S->nredirs].target, sizeof S->redirs[0].target, target->text);
        S->nredirs++;
    }
    if (target->bad) {
        char m[300];
        bad_char_meaning(target->bad, m, sizeof m);
        add_part(a, seg, EX_UNSUPPORTED, text, "리다이렉션", "%s", m);
        return;
    }
    const char *t = target->text;
    if (op->kind == TK_REDIR_OUT)
        add_part(a, seg, EX_OK, text, "리다이렉션",
                 "표준 출력(1번)을 %s 파일로 보냅니다. 파일이 없으면 만들고, 이미 있으면 "
                 "내용을 지우고 덮어씁니다. 출력은 화면에 보이지 않습니다. (실행 전 확인)", t);
    else if (op->kind == TK_REDIR_APPEND)
        add_part(a, seg, EX_OK, text, "리다이렉션",
                 "표준 출력(1번)을 %s 파일의 끝에 덧붙입니다. 기존 내용은 그대로이고, 파일이 "
                 "없으면 만듭니다. (실행 전 확인)", t);
    else
        add_part(a, seg, EX_OK, text, "리다이렉션",
                 "표준 입력(0번)을 %s 파일에서 읽습니다. 파일 내용은 바뀌지 않습니다.", t);
}

static void explain_segment(const CommandDB *db, const AllowList *al, Analysis *a,
                            int seg, const Token *toks, int n, SegInfo *si)
{
    Segment *S = &a->segs[seg];
    memset(si, 0, sizeof *si);

    if (n == 0) {
        add_part(a, seg, EX_UNSUPPORTED, "(빈 명령)", "명령어",
                 "연산자(| ; && 등)의 앞이나 뒤에 명령이 없습니다.");
        add_reason(a, "연산자의 앞이나 뒤에 명령이 없습니다.");
        return;
    }

    int have_cmd = 0;
    const OptionInfo *pending = NULL;
    int plain[MAX_TOKENS];
    int nplain = 0;

    for (int k = 0; k < n; k++) {
        const Token *t = &toks[k];

        if (is_redirect(t->kind)) {
            const Token *target = NULL;
            if (k + 1 < n && toks[k + 1].kind == TK_WORD)
                target = &toks[++k];
            explain_redirect(a, seg, S, t, target);
            continue;
        }
        if (t->kind == TK_LPAREN || t->kind == TK_RPAREN) {
            add_part(a, seg, EX_UNSUPPORTED, t->text, "기호",
                     "괄호(서브셸)는 지원하지 않습니다.");
            add_reason(a, "괄호 ( ) 는 지원하지 않습니다.");
            continue;
        }

        /* 여기부터는 단어(TK_WORD) */
        if (S->nwords < MAX_WORDS_PER_CMD && seg < MAX_PIPELINE_CMDS)
            copy_str(a->plan.words[seg][S->nwords], MAX_WORD_BYTES, t->text);
        S->nwords++;
        size_t dl = strlen(S->display);
        snprintf(S->display + dl, sizeof S->display - dl, "%s%s", dl ? " " : "", t->text);
        if (t->bad)
            S->has_bad_chars = 1;

        if (!have_cmd) {
            have_cmd = 1;
            copy_str(S->name, sizeof S->name, t->text);
            if (t->bad) {
                char m[300];
                bad_char_meaning(t->bad, m, sizeof m);
                add_part(a, seg, EX_UNSUPPORTED, t->text, "명령어", "%s", m);
                continue;
            }
            si->ci = cmddb_find_command(db, t->text);
            if (si->ci) {
                add_part(a, seg, EX_OK, t->text, "명령어", "%s", si->ci->summary);
            } else {
                const AllowEntry *e;
                const char *why;
                PolicyVerdict pv = policy_check(al, t->text, &e, &why);
                if (pv == POL_INTERACTIVE)
                    add_part(a, seg, EX_UNKNOWN, t->text, "명령어",
                             "대화형 프로그램입니다. 이 초안에는 설명 데이터가 없습니다. "
                             "man %s 로 확인하세요.", t->text);
                else if (pv == POL_HAS_PATH)
                    add_part(a, seg, EX_UNKNOWN, t->text, "명령어",
                             "경로로 지정한 명령입니다. 설명 데이터에서 찾지 않습니다.");
                else
                    add_part(a, seg, EX_UNKNOWN, t->text, "명령어",
                             "설명 데이터에 없는 명령어입니다. 뜻을 추측하지 않습니다. "
                             "man %s 로 직접 확인하세요.", t->text);
            }
            continue;
        }

        if (pending) { /* 앞 옵션(-n 등)의 값 */
            add_part(a, seg, t->bad ? EX_UNSUPPORTED : EX_OK, t->text, "옵션 값",
                     "%s 옵션의 값(%s)입니다.", pending->name, pending->value_name);
            pending = NULL;
            continue;
        }
        if (t->bad) {
            char m[300];
            bad_char_meaning(t->bad, m, sizeof m);
            add_part(a, seg, EX_UNSUPPORTED, t->text, "인자", "%s", m);
            continue;
        }
        if (t->text[0] == '-' && t->text[1] != '\0') {
            explain_option(a, seg, si, S->name, t->text, &pending);
            continue;
        }
        /* 일반 인자: 역할(파일, 패턴, 대상 ...)은 인자를 모두 본 뒤 정한다 */
        ExplainPart *p = add_part(a, seg, si->ci ? EX_OK : EX_UNKNOWN, t->text, "인자",
                                  "명령에 그대로 전달되는 인자입니다. (이 명령의 설명 "
                                  "데이터가 없어 역할은 설명하지 않음)");
        if (p)
            plain[nplain++] = (int)(p - a->parts);
    }

    if (pending) {
        add_part(a, seg, EX_UNKNOWN, "(값 없음)", "옵션 값",
                 "%s 옵션은 값(%s)이 필요하지만 입력되지 않았습니다.",
                 pending->name, pending->value_name);
        si->missing_value = 1;
    }

    /* 인자 역할 정하기: 첫 인자(예: grep 패턴), 마지막 인자(예: cp 대상), 나머지 */
    const CommandInfo *ci = si->ci;
    if (ci) {
        int start = 0, end = nplain;
        if (ci->arg_first.label && nplain >= 1) {
            set_arg_role(&a->parts[plain[0]], &ci->arg_first, ci);
            start = 1;
        }
        if (ci->arg_last.label && end - start >= 2) {
            set_arg_role(&a->parts[plain[end - 1]], &ci->arg_last, ci);
            end--;
        }
        for (int k = start; k < end; k++)
            set_arg_role(&a->parts[plain[k]], &ci->arg_other, ci);
        si->file_args = nplain - (ci->arg_first.label ? 1 : 0);
        if (si->file_args < 0)
            si->file_args = 0;
    }
    si->nplain = nplain;
}

static void explain_operator(Analysis *a, int seg, const Token *t)
{
    switch (t->kind) {
    case TK_PIPE:
        add_part(a, seg, EX_OK, "|", "파이프",
                 "앞 명령의 표준 출력(1번)을 뒤 명령의 표준 입력(0번)으로 이어 줍니다.");
        a->npipes++;
        break;
    case TK_OR:
        add_part(a, seg, EX_UNSUPPORTED, t->text, "연산자",
                 "앞 명령이 실패하면 뒤 명령을 실행하는 연산자입니다. 지원하지 않습니다.");
        add_reason(a, "|| 연산자는 지원하지 않습니다.");
        break;
    case TK_AND:
        add_part(a, seg, EX_UNSUPPORTED, t->text, "연산자",
                 "앞 명령이 성공하면 뒤 명령을 실행하는 연산자입니다. 지원하지 않습니다.");
        add_reason(a, "&& 연산자는 지원하지 않습니다.");
        break;
    case TK_SEMI:
        add_part(a, seg, EX_UNSUPPORTED, t->text, "연산자",
                 "명령을 차례로 이어 실행하는 구분자입니다. 지원하지 않습니다.");
        add_reason(a, "; (명령 이어 실행)는 지원하지 않습니다.");
        break;
    case TK_BG:
        add_part(a, seg, EX_UNSUPPORTED, t->text, "연산자",
                 "명령을 백그라운드에서 실행하는 기호입니다. 지원하지 않습니다.");
        add_reason(a, "& (백그라운드 실행)는 지원하지 않습니다.");
        break;
    default:
        add_part(a, seg, EX_UNSUPPORTED, t->text, "연산자",
                 "이 초안에서 설명하지 않는 연산자입니다.");
        add_reason(a, "%s 연산자는 지원하지 않습니다.", t->text);
        break;
    }
}

/* ---------------- 리다이렉션 실행 판정 ---------------- */

/* 위치 규칙
 *   <       : 첫 번째 명령에만, 한 번만 (뒤 명령의 입력은 파이프이므로)
 *   >, >>   : 마지막 명령에만, 한 번만 (앞 명령의 출력은 파이프로 가야 하므로)
 * 대상 파일 규칙 (> , >>)
 *   - 없으면 새로 만든다. 있으면 일반 파일이어야 한다 (/dev/null 은 예외로 허용).
 *   - 심볼릭 링크, 디렉터리, 장치 파일에는 쓰지 않는다.
 *   - 같은 명령 줄의 입력 파일(< 대상이나 인자)과 같은 파일이면 실행하지 않는다.
 *     sort a.txt > a.txt 는 sort가 읽기 전에 a.txt 가 비워져 내용이 사라진다. */
static void collect_redirects(Analysis *a)
{
    for (int s = 0; s < a->nsegs; s++) {
        const Segment *S = &a->segs[s];
        for (int k = 0; k < S->nredirs; k++) {
            const Redir *rd = &S->redirs[k];
            if (rd->op == TK_REDIR_IN) {
                if (s != 0)
                    add_reason(a, "< 는 첫 번째 명령에만 쓸 수 있습니다. 파이프 뒤 명령의 "
                                  "표준 입력은 이미 파이프에 연결되어 있습니다.");
                else if (a->has_in_redir)
                    add_reason(a, "< 는 한 번만 쓸 수 있습니다.");
                else {
                    a->has_in_redir = 1;
                    copy_str(a->in_target, sizeof a->in_target, rd->target);
                }
            } else {
                if (s != a->nsegs - 1)
                    add_reason(a, "> , >> 는 마지막 명령에만 쓸 수 있습니다. 앞 명령의 "
                                  "표준 출력은 파이프로 뒤 명령에 넘어가야 합니다.");
                else if (a->has_out_redir)
                    add_reason(a, "출력 리다이렉션(> , >>)은 한 번만 쓸 수 있습니다.");
                else {
                    a->has_out_redir = 1;
                    a->out_append = (rd->op == TK_REDIR_APPEND);
                    copy_str(a->out_target, sizeof a->out_target, rd->target);
                }
            }
        }
    }
}

static int same_file(const struct stat *x, const char *path)
{
    struct stat y;
    if (stat(path, &y) != 0)
        return 0;
    return x->st_dev == y.st_dev && x->st_ino == y.st_ino;
}

static void check_output_target(Analysis *a)
{
    if (!a->has_out_redir)
        return;
    const char *t = a->out_target;
    const char *op = a->out_append ? ">>" : ">";
    struct stat lsb;
    if (lstat(t, &lsb) != 0) {
        if (errno != ENOENT)
            add_reason(a, "%s %s : 대상 파일을 확인할 수 없습니다 (%s).", op, t, strerror(errno));
        return; /* 없는 파일: 실행할 때 새로 만든다 */
    }
    if (S_ISLNK(lsb.st_mode)) {
        add_reason(a, "%s %s : 심볼릭 링크에는 출력하지 않습니다. 실제로 어느 파일이 바뀔지 "
                      "화면에서 확인하기 어렵기 때문입니다.", op, t);
        return;
    }
    if (S_ISDIR(lsb.st_mode)) {
        add_reason(a, "%s %s : 디렉터리에는 출력할 수 없습니다.", op, t);
        return;
    }
    if (!S_ISREG(lsb.st_mode)) {
        if (strcmp(t, "/dev/null") != 0)
            add_reason(a, "%s %s : 일반 파일이 아니라(장치 등) 출력하지 않습니다. "
                          "(/dev/null 만 예외)", op, t);
        return;
    }
    /* 같은 명령 줄의 입력과 같은 파일인지: < 대상과, 명령어 뒤의 모든 단어 */
    const char *clash = NULL;
    if (a->has_in_redir && same_file(&lsb, a->in_target))
        clash = a->in_target;
    for (int s = 0; s < a->nsegs && s < MAX_PIPELINE_CMDS && !clash; s++) {
        if (!strcmp(a->segs[s].name, "echo")) continue; /* operands are text */
        int nw = a->segs[s].nwords < MAX_WORDS_PER_CMD ? a->segs[s].nwords : MAX_WORDS_PER_CMD;
        for (int w = 1; w < nw && !clash; w++) {
            const char *word = a->plan.words[s][w];
            if (word[0] != '-' && same_file(&lsb, word))
                clash = word;
        }
    }
    if (!clash)
        return;
    if (a->out_append)
        add_reason(a, ">> %s : 이 명령이 읽는 파일(%s)과 같은 파일입니다. 읽는 동안 같은 파일에 "
                      "덧붙이면 결과가 꼬이거나 파일이 계속 커질 수 있어 실행하지 않습니다.",
                   t, clash);
    else
        add_reason(a, "> %s : 이 명령이 읽는 파일(%s)과 같은 파일입니다. > 는 명령이 실행되기 "
                      "전에 파일을 비우므로 명령은 빈 파일을 읽고 원래 내용은 사라집니다. "
                      "다른 이름으로 저장하세요.", t, clash);
}

/* ---------------- 전체 분석 ---------------- */

static void set_fatal(Analysis *a, const char *msg)
{
    a->fatal = 1;
    copy_str(a->fatal_msg, sizeof a->fatal_msg, msg);
    add_reason(a, "%s", msg);
}

void analyze_command(const CommandDB *db, const AllowList *al,
                     const char *input, Analysis *a)
{
    memset(a, 0, sizeof *a);
    size_t len = strlen(input);
    a->input_bytes = (int)len;

    /* ---- 1) 입력 전체 검사 ---- */
    if (len > MAX_INPUT_BYTES) {
        char m[200];
        snprintf(m, sizeof m, "입력이 너무 깁니다: %zu바이트 (최대 %d바이트, 한글은 한 글자에 3바이트)",
                 len, MAX_INPUT_BYTES);
        set_fatal(a, m);
        return;
    }
    copy_str(a->input, sizeof a->input, input);
    if (!utf8_is_valid(input, len)) {
        set_fatal(a, "UTF-8이 아닌 글자가 들어 있습니다.");
        return;
    }
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)input[i];
        if ((c < 0x20 && c != '\t') || c == 0x7f) {
            set_fatal(a, "제어 문자가 들어 있습니다.");
            return;
        }
    }
    int blank = 1;
    for (size_t i = 0; i < len; i++)
        if (input[i] != ' ' && input[i] != '\t')
            blank = 0;
    if (blank) {
        set_fatal(a, "명령을 입력하세요.");
        return;
    }

    /* ---- 2) 조각 나누기 ---- */
    Token toks[MAX_TOKENS];
    int ntok = tokenize(input, toks, MAX_TOKENS);
    if (ntok < 0) {
        char m[160];
        snprintf(m, sizeof m, "단어와 기호가 너무 많습니다. (최대 %d개)", MAX_TOKENS);
        set_fatal(a, m);
        return;
    }

    /* ---- 3) 구간별 구성 설명 ---- */
    SegInfo info[MAX_SEGMENTS];
    a->nsegs = 1;
    a->segs[0].op_after = TK_NONE;
    int i = 0, seg = 0;
    for (;;) {
        int j = i;
        while (j < ntok && !is_separator(toks[j].kind))
            j++;
        explain_segment(db, al, a, seg, toks + i, j - i, &info[seg]);
        if (j >= ntok)
            break;
        a->segs[seg].op_after = toks[j].kind;
        explain_operator(a, seg, &toks[j]);
        if (a->nsegs >= MAX_SEGMENTS) {
            add_reason(a, "명령 구간이 너무 많습니다. (최대 %d개)", MAX_SEGMENTS);
            break;
        }
        seg = a->nsegs++;
        a->segs[seg].op_after = TK_NONE;
        i = j + 1;
    }

    /* ---- 4) 실행 판정 ---- */
    /* 4-1) 단어 안의 특수문자 (전체 입력에서 한 종류씩) */
    int all_bad = 0;
    for (int t = 0; t < ntok; t++)
        if (toks[t].kind == TK_WORD)
            all_bad |= toks[t].bad;
    for (int k = 0; k < N_BAD_CHARS; k++)
        if (all_bad & BAD_CHARS[k].flag)
            add_reason(a, "%s", BAD_CHARS[k].desc);

    /* 4-2) 파이프 수와 리다이렉션 */
    if (a->npipes >= 2)
        add_reason(a, "파이프는 1개까지만 실행할 수 있습니다. (입력에 %d개)", a->npipes);
    collect_redirects(a);
    check_output_target(a);

    /* 4-3) 구간마다: 허용 목록, 옵션 등록 여부, 단어 수 */
    for (int s = 0; s < a->nsegs; s++) {
        Segment *S = &a->segs[s];
        if (S->nwords == 0) {
            add_reason(a, "%d번째 구간에 명령이 없습니다. 리다이렉션만 실행할 수 없습니다.", s + 1);
            continue;
        }
        if (S->has_bad_chars)
            continue; /* 이미 이유를 적었음 */
        if (S->nwords > MAX_WORDS_PER_CMD)
            add_reason(a, "%s: 명령 하나의 단어는 최대 %d개입니다. (입력: %d개)",
                       S->name, MAX_WORDS_PER_CMD, S->nwords);

        const AllowEntry *entry;
        const char *why;
        PolicyVerdict pv = policy_check(al, S->name, &entry, &why);
        if (pv != POL_ALLOWED) {
            add_reason(a, "%s: %s", S->name, why);
        } else if (entry->kind == RUN_CONFIRM && a->nconfirm < MAX_PIPELINE_CMDS) {
            a->confirm_seg[a->nconfirm] = s;
            copy_str(a->confirm_note[a->nconfirm], sizeof a->confirm_note[0], entry->note);
            a->nconfirm++;
        }
        if (info[s].unregistered_opt) {
            if (info[s].ci)
                add_reason(a, "%s: 등록되지 않은 옵션이 있어 실행하지 않습니다. "
                              "(무슨 일을 할지 확인할 수 없음)", S->name);
            else
                add_reason(a, "%s: 설명 데이터가 없는 명령이라 옵션을 확인할 수 없어 "
                              "실행하지 않습니다.", S->name);
        }
        if (info[s].missing_value)
            add_reason(a, "%s: 값이 필요한 옵션에 값이 없습니다.", S->name);
        if (info[s].ci && info[s].ci->has_max_args && info[s].nplain > info[s].ci->max_args)
            add_reason(a, "%s: %s (일반 인자 %d개)", S->name, info[s].ci->max_args_why,
                       info[s].nplain);
    }

    a->can_run = (a->nreasons == 0 && a->nsegs <= MAX_PIPELINE_CMDS);
    a->redir_confirm = a->has_out_redir;
    a->needs_confirm = a->can_run && (a->nconfirm > 0 || a->redir_confirm);
    if (a->can_run) {
        a->plan.ncmds = a->nsegs;
        for (int s = 0; s < a->nsegs; s++)
            a->plan.nwords[s] = a->segs[s].nwords;
        if (a->has_in_redir)
            copy_str(a->plan.in_file, sizeof a->plan.in_file, a->in_target);
        if (a->has_out_redir) {
            copy_str(a->plan.out_file, sizeof a->plan.out_file, a->out_target);
            a->plan.out_append = a->out_append;
            struct stat target;
            a->plan.guard_output = 1;
            a->plan.output_existed = lstat(a->out_target, &target) == 0;
            if (a->plan.output_existed) {
                a->plan.output_dev = target.st_dev;
                a->plan.output_ino = target.st_ino;
                a->plan.output_size = target.st_size;
                a->plan.output_ctime = target.st_ctim;
                a->plan.output_mtime = target.st_mtim;
            }
        }
    } else {
        memset(&a->plan, 0, sizeof a->plan);
    }

    /* ---- 5) 참고 안내 ---- */
    const SegInfo *first = &info[0];
    if (a->segs[0].nwords > 0 && first->ci && first->ci->reads_stdin && first->file_args == 0 &&
        !a->has_in_redir)
        add_note(a, "%s 에 파일 인자가 없어 표준 입력을 읽습니다. ESR에서 첫 명령의 표준 "
                    "입력은 /dev/null(빈 입력)이라 읽을 내용이 없습니다.", a->segs[0].name);
    if (a->has_in_redir && first->ci && !first->ci->reads_stdin)
        add_note(a, "%s 는 표준 입력을 읽지 않는 명령이라 < %s 는 결과에 영향이 없습니다.",
                 a->segs[0].name, a->in_target);
    if (a->has_in_redir && first->ci && first->ci->reads_stdin && first->file_args > 0)
        add_note(a, "%s 에 파일 인자가 있으면 보통 그 파일을 읽고, < %s 로 연결한 표준 입력은 "
                    "읽지 않습니다.", a->segs[0].name, a->in_target);
    if (a->can_run && a->has_out_redir)
        add_note(a, "마지막 명령의 표준 출력은 %s 파일로 가므로 화면(ESR)에는 보이지 않습니다. "
                    "실행 후 cat %s 로 확인하세요.", a->out_target, a->out_target);
    if (a->needs_confirm)
        add_note(a, "파일을 만들거나 바꿀 수 있어, 실행 전에 확인을 받습니다.");
}
