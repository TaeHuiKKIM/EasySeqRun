/*
 * view.c - 화면 내용 만들기
 *
 * 표시 원칙
 *   [고정 예시] 데이터 파일에 미리 적어 둔 값 (실행한 결과가 아님)
 *   [실행 결과] ESR이 방금 실제로 실행해 받은 값
 *   [실행 기록] ESR(부모)이 실행 중 직접 받은 PID, fd 번호, 종료 상태
 *   [일반 원리] 일반적인 동작 설명 (이번 실행에서 관찰한 값이 아님)
 *
 * 화면 정렬이 깨지지 않도록 폭이 애매한 기호(화살표, 가운뎃점, 상자 문자)는
 * 쓰지 않고 ASCII 기호(->, |, +, -)만 쓴다.
 */
#include "view.h"
#include "util.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wchar.h>

/* 표의 칸 폭 (터미널 칸 수) */
static const int PART_COLS[] = { 16, 16 };     /* 부분 | 종류 | 뜻 */
static const int OPT_COLS[]  = { 10 };         /* 옵션 | 뜻 */
static const int KV_COLS[]   = { 20 };         /* 항목 | 값 */

static const char *status_word(ExplainStatus st)
{
    switch (st) {
    case EX_OK:          return "";
    case EX_UNKNOWN:     return "[등록 안 됨] ";
    case EX_UNSUPPORTED: return "[지원 안 함] ";
    }
    return "";
}

static int status_style(ExplainStatus st)
{
    return st == EX_OK ? ST_NORMAL : (st == EX_UNKNOWN ? ST_WARN : ST_BAD);
}

static void kv(Doc *d, int style, int indent, const char *key, const char *value)
{
    const char *cells[2] = { key, value };
    doc_add_row(d, style, indent, KV_COLS, cells, 2);
}

/* ================= 찾기 화면 ================= */

static void list_registered_keywords(Doc *d, const CommandDB *db)
{
    char line[1024];
    size_t used = 0;
    line[0] = '\0';
    doc_add(d, ST_LABEL, "등록된 키워드");
    for (int i = 0; i < db->nkws; i++) {
        const char *w = db->kws[i].word;
        if (used + strlen(w) + 3 >= sizeof line)
            break;
        used += snprintf(line + used, sizeof line - used, "%s%s", i ? ", " : "", w);
    }
    doc_add_ind(d, ST_NORMAL, 2, "%s", line);

    used = 0;
    line[0] = '\0';
    for (int i = 0; i < db->ncmds; i++)
        used += snprintf(line + used, sizeof line - used, "%s%s", i ? ", " : "",
                         db->cmds[i].name);
    doc_add(d, ST_LABEL, "등록된 명령어 (이름으로도 찾을 수 있음)");
    doc_add_ind(d, ST_NORMAL, 2, "%s", line);
}

void view_search_home(Doc *d, const CommandDB *db)
{
    doc_clear(d);
    doc_add(d, ST_TITLE, "한글 키워드로 명령어 찾기");
    doc_add(d, ST_NORMAL, "하고 싶은 일을 입력하고 Enter를 누르세요. 예: 복사, 줄 수, 정렬");
    doc_add(d, ST_DIM, "키워드, 별칭, 명령어 이름의 일부로 검색합니다. 정확히 일치하는 결과가 먼저 나옵니다.");
    doc_add(d, ST_DIM, "문장의 뜻을 이해하거나 비슷한 말을 추측하지는 않습니다.");
    doc_blank(d);
    list_registered_keywords(d, db);
}

static void add_preview(Doc *d, const CommandDB *db, const SearchItem *it)
{
    const CommandInfo *c = &db->cmds[it->cmd_index];
    doc_blank(d);
    doc_add(d, ST_LABEL, "미리 보기: %s", c->name);
    kv(d, ST_NORMAL, 2, "기능", c->summary);
    kv(d, ST_NORMAL, 2, "사용법", c->usage);
    kv(d, ST_CODE, 2, "가져올 명령", it->cmdline);
}

int view_search(Doc *d, const CommandDB *db, const SearchOutput *so, const char *query,
                SearchItem *items, int selected)
{
    doc_clear(d);
    int n = 0;
    if (!so->nmatch) {
        doc_add(d, ST_WARN, "\"%s\" 에 대한 검색 결과가 없습니다.", query);
        doc_add(d, ST_NORMAL, "아래의 등록된 키워드나 명령어 이름을 입력해 보세요.");
        doc_blank(d);
        list_registered_keywords(d, db);
        return 0;
    }

    static const int RES_COLS[] = { 35, 18 };
    const char *head[3] = { "명령", "관계", "한 줄 설명" };
    doc_add(d, ST_TITLE, "검색 결과: %s", query);
    doc_add_row(d, ST_LABEL, 2, RES_COLS, head, 3);

    for (int i = 0; i < so->nmatch && n < MAX_SEARCH_ITEMS; i++) {
        const SearchMatch *m = &so->matches[i];
        const char *cells[3] = {m->cmdline, m->name_match ? "명령어 이름" : relation_label(m->rel), m->summary};
        doc_add_row(d, m->rel == REL_CONFUSABLE ? ST_WARN : ST_NORMAL, 2, RES_COLS, cells, 3);
        doc_mark_last_selectable(d, n);
        items[n++] = (SearchItem){m->cmd_index, m->cmdline};
    }
    doc_add(d, ST_DIM, "%d개를 찾았습니다.", n);
    if (so->keyword && so->keyword->note)
        doc_add(d, ST_WARN, "참고: %s", so->keyword->note);
    if (so->keyword) {
        for (int i = 0; i < so->keyword->nresults; i++)
            if (so->keyword->results[i].rel == REL_CONFUSABLE) {
                doc_add(d, ST_DIM, "\"함께 알아볼 명령\"은 헷갈리기 쉬워 함께 보여 주는 명령입니다.");
                break;
            }
    }
    if (selected >= 0 && selected < n)
        add_preview(d, db, &items[selected]);
    return n;
}

/* ================= 설명 화면 ================= */

void view_command(Doc *d, const CommandDB *db, int cmd_index, const AllowList *al)
{
    doc_clear(d);
    const CommandInfo *c = &db->cmds[cmd_index];
    doc_add(d, ST_TITLE, "명령어 %s  (%d/%d)", c->name, cmd_index + 1, db->ncmds);
    kv(d, ST_NORMAL, 2, "기능", c->summary);
    kv(d, ST_CODE, 2, "사용법", c->usage);
    for (int i = 0; i < c->ndetails; i++)
        doc_add_bullet(d, ST_NORMAL, 2, "%s", c->details[i]);

    /* 설명 가능 여부와 실행 허용 여부는 별개의 정책이다 */
    const AllowEntry *e;
    const char *why;
    PolicyVerdict pv = policy_check(al, c->name, &e, &why);
    if (pv == POL_ALLOWED)
        kv(d, e->kind == RUN_CONFIRM ? ST_WARN : ST_OK, 2, "실행 허용",
           e->kind == RUN_CONFIRM ? "예 (파일을 바꿀 수 있어 실행 전에 확인을 받음)" : "예");
    else
        kv(d, ST_BAD, 2, "실행 허용", why);

    doc_blank(d);
    doc_add(d, ST_LABEL, "대표 옵션 (등록된 옵션만 설명합니다)");
    for (int i = 0; i < c->nopts; i++) {
        char name[96];
        const OptionInfo *o = &c->opts[i];
        if (o->value_name)
            snprintf(name, sizeof name, "%s %s", o->name, o->value_name);
        else
            snprintf(name, sizeof name, "%s", o->name);
        const char *cells[2] = { name, o->meaning };
        doc_add_row(d, ST_NORMAL, 2, OPT_COLS, cells, 2);
    }
    if (c->numeric_opt) {
        const char *cells[2] = { "-숫자", c->numeric_opt };
        doc_add_row(d, ST_NORMAL, 2, OPT_COLS, cells, 2);
    }
    if (c->nopts == 0 && !c->numeric_opt)
        doc_add_ind(d, ST_DIM, 2, "(등록된 옵션 없음)");
    doc_add_ind(d, ST_DIM, 2, "여기 없는 옵션은 man %s 로 확인하세요.", c->name);

    if (c->nexits > 0) {
        doc_blank(d);
        doc_add(d, ST_LABEL, "종료 코드의 뜻");
        doc_add_ind(d, ST_NORMAL, 2, "0  성공");
        for (int i = 0; i < c->nexits; i++)
            doc_add_ind(d, ST_NORMAL, 2, "%-2d %s", c->exits[i].code, c->exits[i].meaning);
    }

    doc_blank(d);
    if (!c->has_example) {
        doc_add(d, ST_DIM, "(고정 예시 없음)");
        return;
    }
    const ExampleInfo *x = &c->ex;
    doc_add(d, ST_STATIC, "[고정 예시] 데이터 파일에 미리 적어 둔 내용입니다. 이번에 실행한 결과가 아닙니다.");
    kv(d, ST_CODE, 2, "명령", x->cmd);
    if (x->file) {
        doc_add_ind(d, ST_LABEL, 2, "%s 내용 (각 줄 끝에 줄바꿈 있음)", x->file);
        for (int i = 0; i < x->nin; i++)
            doc_add_ind(d, ST_CODE, 6, "%s", x->in[i]);
    }
    doc_add_ind(d, ST_LABEL, 2, "예상 출력");
    if (x->no_output)
        doc_add_ind(d, ST_DIM, 6, "(출력 없음)");
    for (int i = 0; i < x->nout; i++)
        doc_add_ind(d, ST_CODE, 6, "%s", x->out[i]);
    for (int i = 0; i < x->nnotes; i++)
        doc_add_ind(d, ST_DIM, 2, "참고: %s", x->notes[i]);
    doc_add_ind(d, ST_DIM, 2, "이 예시는 tests/verify_examples.sh 로 실제 실행 결과와 비교할 수 있습니다.");
    doc_add_ind(d, ST_DIM, 2, "내 파일의 실제 결과는 [3 구성/실행] 화면에서 확인하세요. (r: 예시 명령 가져가기)");
}

/* ================= 구성/실행 화면 ================= */

static void add_verdicts(Doc *d, const Analysis *a)
{
    doc_add(d, ST_LABEL, "판정 (설명 지원과 실행 허용은 따로 정합니다)");
    if (a->fatal) {
        kv(d, ST_BAD, 2, "설명 판정", "분석하지 않았습니다.");
    } else if (a->n_unknown == 0 && a->n_unsupported == 0) {
        kv(d, ST_OK, 2, "설명 판정", "모든 부분을 설명했습니다.");
    } else {
        char buf[200];
        snprintf(buf, sizeof buf, "일부만 설명했습니다. (등록 안 됨 %d개, 지원 안 함 %d개)",
                 a->n_unknown, a->n_unsupported);
        kv(d, ST_WARN, 2, "설명 판정", buf);
    }
    if (a->can_run) {
        char buf[200];
        snprintf(buf, sizeof buf, "실행할 수 있습니다. (명령 %d개, 파이프 %d개%s)",
                 a->nsegs, a->npipes, a->needs_confirm ? ", 실행 전 확인 필요" : ", 파일 변경 없음");
        kv(d, a->needs_confirm ? ST_WARN : ST_OK, 2, "실행 판정", buf);
    } else {
        kv(d, ST_BAD, 2, "실행 판정", "이 명령은 실행할 수 없습니다.");
        for (int i = 0; i < a->nreasons; i++)
            doc_add_bullet(d, ST_BAD, 4, "%s", a->reasons[i]);
        doc_add_ind(d, ST_DIM, 4, "지원 범위를 벗어난 부분이 있어 실행하지 않았습니다.");
    }
    for (int i = 0; i < a->nnotes; i++)
        doc_add_ind(d, ST_DIM, 2, "참고: %s", a->notes[i]);
}

void view_analysis(Doc *d, const Analysis *a)
{
    doc_clear(d);
    if (a->fatal) {
        doc_add(d, ST_TITLE, "명령 분석");
        doc_add(d, ST_BAD, "%s", a->fatal_msg);
        doc_blank(d);
        add_verdicts(d, a);
        return;
    }
    doc_add(d, ST_TITLE, "명령: %s", a->input);
    add_verdicts(d, a);
    doc_blank(d);
    doc_add(d, ST_LABEL, "구성 설명");
    const char *head[3] = { "부분", "종류", "뜻" };
    doc_add_row(d, ST_LABEL, 2, PART_COLS, head, 3);
    for (int i = 0; i < a->nparts; i++) {
        const ExplainPart *p = &a->parts[i];
        char meaning[sizeof p->meaning + 32];
        snprintf(meaning, sizeof meaning, "%s%s", status_word(p->status), p->meaning);
        const char *cells[3] = { p->text, p->kind_label, meaning };
        doc_add_row(d, status_style(p->status), 2, PART_COLS, cells, 3);
    }
    if (a->parts_truncated)
        doc_add_ind(d, ST_DIM, 2, "(부분이 너무 많아 일부 설명을 생략했습니다)");
}

void view_confirm(Doc *d, const Analysis *a)
{
    doc_clear(d);
    doc_add(d, ST_WARN, "이 명령 줄은 파일을 만들거나 바꿀 수 있습니다. 실행할까요?");
    doc_blank(d);
    for (int c = 0; c < a->nconfirm; c++) {
        const Segment *S = &a->segs[a->confirm_seg[c]];
        kv(d, ST_CODE, 2, "명령", S->display);
        if (a->confirm_note[c][0])
            kv(d, ST_WARN, 2, "변경 가능성", a->confirm_note[c]);
        doc_add_ind(d, ST_LABEL, 2, "인자의 현재 상태 (지금 확인한 값)");
        int seg = a->confirm_seg[c];
        for (int w = 1; w < S->nwords && w < MAX_WORDS_PER_CMD; w++) {
            const char *word = a->plan.words[seg][w];
            if (word[0] == '-')
                continue; /* 옵션 */
            char state[160];
            describe_path_state(word, state, sizeof state);
            const char *cells[2] = { word, state };
            doc_add_row(d, ST_NORMAL, 4, KV_COLS, cells, 2);
        }
    }
    if (a->redir_confirm) {
        char op[MAX_WORD_BYTES + 8], state[160];
        const char *t = a->out_target;
        snprintf(op, sizeof op, "%s %s", a->out_append ? ">>" : ">", t);
        if (a->nconfirm > 0)
            doc_blank(d);
        kv(d, ST_CODE, 2, "출력 리다이렉션", op);
        describe_path_state(t, state, sizeof state);
        kv(d, ST_NORMAL, 2, "현재 상태", state);
        int exists = (strncmp(state, "있음", strlen("있음")) == 0);
        const char *what;
        if (strcmp(t, "/dev/null") == 0)
            what = "출력을 버립니다. (/dev/null 은 쓴 내용을 모두 버리는 특수 파일)";
        else if (!exists)
            what = "새 파일을 만들고 마지막 명령의 출력을 씁니다.";
        else if (a->out_append)
            what = "기존 내용은 그대로 두고, 끝에 출력을 덧붙입니다.";
        else
            what = "기존 내용을 모두 지우고 새 출력으로 덮어씁니다. 지운 내용은 되돌릴 수 없습니다.";
        kv(d, (exists && !a->out_append && strcmp(t, "/dev/null") != 0) ? ST_BAD : ST_WARN,
           2, "실행하면", what);
    }
    doc_blank(d);
    doc_add(d, ST_DIM, "이 확인 창은 보안 장치가 아닙니다. 실행하면 되돌릴 수 없는 변경일 수 있습니다.");
    doc_add(d, ST_DIM, "연습용 디렉터리(make lab 으로 만든 lab/)에서 실행하는 것을 권장합니다.");
    doc_blank(d);
    doc_add(d, ST_LABEL, "[y] 실행    [n 또는 Esc] 취소");
}

/* ---- 실행 결과 ---- */

static const CommandInfo *seg_info(const CommandDB *db, const Analysis *a, int i)
{
    return cmddb_find_command(db, a->segs[i].name);
}

static void describe_status(const ProcRecord *p, const CommandInfo *ci, int idx,
                            const RunResult *r, char *buf, size_t size)
{
    if (p->pid <= 0) {
        snprintf(buf, size, "실행하지 않음 (자식을 만들기 전에 중단)");
        return;
    }
    if (!p->reaped) {
        snprintf(buf, size, "회수하지 못함 (waitpid 오류)");
        return;
    }
    if (p->exec_check == EXEC_FAILED) {
        snprintf(buf, size, "실행 실패: 자식이 %s 단계의 실패를 보고함 (%s). 명령은 실행되지 "
                 "않았고, 종료 코드 %d은 ESR의 자식이 실패 후 직접 정한 값입니다.",
                 fail_stage_name(p->fail_stage), strerror(p->fail_errno), p->exit_code);
        return;
    }
    size_t used = 0;
    if (p->signaled) {
        if (p->killed_by_esr && r->timed_out)
            used = snprintf(buf, size, "ESR이 시간 제한(%d초)을 넘어 SIGKILL로 강제 종료",
                            r->timeout_sec);
        else if (p->killed_by_esr)
            used = snprintf(buf, size, "ESR이 정리를 위해 SIGKILL로 강제 종료");
        else
            used = snprintf(buf, size, "시그널 %d(%s)로 종료", p->signo,
                            signal_name_ko(p->signo));
        if (p->signo == SIGPIPE && !p->killed_by_esr && idx == 0 && r->ncmds == 2)
            snprintf(buf + used, size - used,
                     ". 뒤 명령이 먼저 끝나 파이프에 더 쓸 수 없어 받은 시그널로, "
                     "파이프에서는 정상적으로 생길 수 있습니다.");
    } else if (p->exited) {
        if (p->exit_code == 0) {
            used = snprintf(buf, size, "종료 코드 0 (성공)");
        } else {
            const char *m = cmddb_exit_meaning(ci, p->exit_code);
            if (m)
                used = snprintf(buf, size, "종료 코드 %d (%s)", p->exit_code, m);
            else
                used = snprintf(buf, size, "종료 코드 %d (0이 아님: 보통 실패를 뜻함)", p->exit_code);
            if (p->exit_code == 127 && p->exec_check == EXEC_OK && used < size)
                snprintf(buf + used, size - used,
                         " - exec는 성공했고 명령 자체가 127로 끝났습니다.");
        }
    } else {
        snprintf(buf, size, "알 수 없는 종료 상태");
    }
    if (p->exec_check == EXEC_UNCONFIRMED) {
        used = strlen(buf);
        if (used < size)
            snprintf(buf + used, size - used, " (exec 성공 여부는 확인하지 못함)");
    }
}

/* 표준 오류 내용에서 팀이 준비한 대표 오류에 쉬운 안내를 붙인다. */
static const struct { const char *pattern; const char *hint; } HINTS[] = {
    { "Permission denied",  "권한이 없어 읽거나 쓸 수 없습니다. ls -l 로 권한을 확인하세요." },
    { "Is a directory",     "디렉터리는 파일처럼 읽을 수 없습니다." },
    { "omitting directory", "디렉터리를 복사하려면 -r 옵션이 필요합니다." },
    { "File exists",        "같은 이름이 이미 있습니다. (mkdir -p 를 쓰면 오류가 아님)" },
    { "missing",            "필요한 인자가 빠졌습니다. [2 설명] 화면에서 사용법을 확인하세요." },
    { "Not a directory",    "디렉터리가 아닌 것을 디렉터리처럼 사용했습니다." },
    { "invalid",            "값이나 옵션이 올바르지 않습니다. 사용법을 확인하세요." },
    { "are the same file",  "원본과 대상이 같은 파일입니다." },
};

/* "cat: nofile.txt: No such file or directory" 에서 nofile.txt 를 뽑는다. */
static int extract_missing_name(const char *line, char *name, size_t size)
{
    const char *pos = strstr(line, ": No such file or directory");
    if (!pos)
        return 0;
    size_t prefix_len = (size_t)(pos - line);
    char prefix[512];
    if (prefix_len >= sizeof prefix)
        return 0;
    memcpy(prefix, line, prefix_len);
    prefix[prefix_len] = '\0';
    char *q1 = strchr(prefix, '\'');
    char *q2 = q1 ? strrchr(prefix, '\'') : NULL;
    if (q1 && q2 && q2 > q1) {          /* ls: cannot access 'x' */
        *q2 = '\0';
        copy_str(name, size, q1 + 1);
        return 1;
    }
    char *colon = strstr(prefix, ": "); /* cat: x */
    if (!colon)
        return 0;
    copy_str(name, size, colon + 2);
    return name[0] != '\0';
}

static void add_hints_for_stderr(Doc *d, const Capture *err, const char *cwd, int *count)
{
    if (err->len == 0)
        return;
    /* 줄 단위로 보며 대표 오류를 찾는다. */
    const char *s = err->data;
    int used_hint[sizeof HINTS / sizeof HINTS[0]] = { 0 };
    while (*s) {
        const char *nl = strchr(s, '\n');
        size_t n = nl ? (size_t)(nl - s) : strlen(s);
        char line[512];
        if (n >= sizeof line)
            n = sizeof line - 1;
        memcpy(line, s, n);
        line[n] = '\0';
        char name[256];
        if (extract_missing_name(line, name, sizeof name)) {
            doc_add_bullet(d, ST_NORMAL, 2, "%s 을(를) 찾을 수 없습니다. 이름과 현재 디렉터리(%s)를 확인하세요.",
                        name, cwd);
            (*count)++;
        } else {
            for (size_t h = 0; h < sizeof HINTS / sizeof HINTS[0]; h++) {
                if (!used_hint[h] && strstr(line, HINTS[h].pattern)) {
                    doc_add_bullet(d, ST_NORMAL, 2, "%s", HINTS[h].hint);
                    used_hint[h] = 1;
                    (*count)++;
                    break;
                }
            }
        }
        if (!nl)
            break;
        s = nl + 1;
    }
}

static int proc_failed(const ProcRecord *p)
{
    return p->exec_check == EXEC_FAILED || p->signaled || (p->exited && p->exit_code != 0);
}

void view_result(Doc *d, const CommandDB *db, const Analysis *a, const RunResult *r,
                 const char *cwd)
{
    doc_blank(d);
    doc_set_anchor(d); /* 실행 후 화면을 여기부터 보여 준다 */
    doc_add(d, ST_REAL, "[실행 결과] ESR이 방금 실제로 실행해서 받은 값입니다. (고정 예시 아님)");
    char tmp[256];
    snprintf(tmp, sizeof tmp, "%.2f초", (double)r->elapsed_ms / 1000.0);
    kv(d, ST_NORMAL, 2, "걸린 시간", tmp);
    kv(d, ST_NORMAL, 2, "현재 디렉터리", cwd);
    if (a->plan.in_file[0]) {
        char in[MAX_WORD_BYTES + 40];
        snprintf(in, sizeof in, "%s 파일 (< 리다이렉션)", a->plan.in_file);
        kv(d, ST_NORMAL, 2, "첫 명령의 입력", in);
    } else {
        kv(d, ST_DIM, 2, "첫 명령의 입력", "/dev/null (빈 입력. 키보드 입력은 넘기지 않음)");
    }

    if (r->setup_failed) {
        doc_add_ind(d, ST_BAD, 2, "실행 준비 중 오류: %s", r->setup_error);
        doc_add_ind(d, ST_DIM, 2, "열었던 통로는 모두 닫고, 이미 만든 자식은 SIGKILL로 끝낸 뒤 회수했습니다.");
    }

    /* 표준 출력 */
    doc_blank(d);
    const ProcRecord *last = &r->proc[r->ncmds - 1];
    if (a->plan.out_file[0]) {
        const char *t = a->plan.out_file;
        doc_add_ind(d, ST_LABEL, 2, "표준 출력 (마지막 명령 %s 의 출력) -> %s 파일 (%s)",
                    a->segs[r->ncmds - 1].display, t, a->plan.out_append ? ">> 덧붙이기" : "> 덮어쓰기");
        if (last->exec_check == EXEC_FAILED && last->fail_stage == STAGE_OPEN_OUTPUT) {
            doc_add_ind(d, ST_BAD, 6, "출력 파일을 열지 못해 아무것도 쓰지 않았습니다.");
        } else if (last->exec_check == EXEC_FAILED) {
            doc_add_ind(d, ST_BAD, 6, "파일은 열었지만 명령이 실행되지 않았습니다.%s",
                        a->plan.out_append ? "" : " (> 이므로 파일은 이미 비워졌습니다)");
        } else {
            if (strcmp(t, "/dev/null") == 0)
                doc_add_ind(d, ST_NORMAL, 6, "출력은 /dev/null 로 가서 버려졌습니다.");
            else
                doc_add_ind(d, ST_NORMAL, 6, "출력은 파일로 갔으므로 화면에는 보이지 않습니다. 내용은 cat %s 로 확인하세요.", t);
        }
        char state[160];
        describe_path_state(t, state, sizeof state);
        doc_add_ind(d, ST_NORMAL, 6, "실행 후 %s: %s (지금 확인한 값)", t, state);
    } else {
        doc_add_ind(d, ST_LABEL, 2, "표준 출력 (마지막 명령 %s 의 출력)", a->segs[r->ncmds - 1].display);
        if (r->out.total == 0) {
            doc_add_ind(d, ST_DIM, 6, "(출력 없음)");
        } else {
            int stopped = 0;
            doc_add_block(d, ST_CODE, 6, r->out.data, r->out.len, MAX_DISPLAY_LINES, &stopped);
            if (stopped || r->out.truncated)
                doc_add_ind(d, ST_WARN, 4, "[출력 일부만 표시] 전체 %zu바이트, 줄바꿈 %ld개 중 "
                            "앞부분만 보여 줍니다. (보관 한도 %d KiB, 화면 한도 %d줄)",
                            r->out.total, r->out.newlines, STDOUT_KEEP_MAX / 1024, MAX_DISPLAY_LINES);
            else if (r->out.data[r->out.len - 1] != '\n')
                doc_add_ind(d, ST_DIM, 4, "(마지막 줄 끝에 줄바꿈 없음)");
        }
    }

    /* 명령별 표준 오류 */
    for (int i = 0; i < r->ncmds; i++) {
        const ProcRecord *p = &r->proc[i];
        doc_add_ind(d, ST_LABEL, 2, "표준 오류 (%s, 원래 메시지)", a->segs[i].display);
        if (p->err.total == 0) {
            doc_add_ind(d, ST_DIM, 6, "(없음)");
        } else {
            int stopped = 0;
            doc_add_block(d, ST_BAD, 6, p->err.data, p->err.len, MAX_DISPLAY_LINES, &stopped);
            if (stopped || p->err.truncated)
                doc_add_ind(d, ST_WARN, 4, "[일부만 표시] 전체 %zu바이트", p->err.total);
        }
    }

    /* 종료 상태 */
    doc_blank(d);
    doc_add_ind(d, ST_LABEL, 2, "종료 상태 (waitpid로 확인)");
    for (int i = 0; i < r->ncmds; i++) {
        const ProcRecord *p = &r->proc[i];
        char st[512];
        describe_status(p, seg_info(db, a, i), i, r, st, sizeof st);
        const char *cells[2] = { a->segs[i].display, st };
        doc_add_row(d, proc_failed(p) ? ST_WARN : ST_OK, 4, KV_COLS, cells, 2);
    }

    /* 쉬운 안내 */
    doc_blank(d);
    doc_add_ind(d, ST_LABEL, 2, "안내");
    int hints = 0;
    if (r->timed_out) {
        doc_add_bullet(d, ST_WARN, 2, "시간 제한 %d초를 넘어 강제로 끝냈습니다. 출력은 그때까지 받은 것입니다.",
                    r->timeout_sec);
        hints++;
    }
    for (int i = 0; i < r->ncmds; i++) {
        const ProcRecord *p = &r->proc[i];
        if (p->exec_check == EXEC_FAILED) {
            const char *why = strerror(p->fail_errno);
            if (p->fail_stage == STAGE_EXEC && p->fail_errno == ENOENT) {
                doc_add_bullet(d, ST_NORMAL, 2, "%s 프로그램을 찾을 수 없습니다. 설치되어 있는지 확인하세요.",
                               a->segs[i].name);
            } else if (p->fail_stage == STAGE_OPEN_INPUT) {
                if (p->fail_errno == ENOENT)
                    doc_add_bullet(d, ST_NORMAL, 2, "< 의 입력 파일 %s 을(를) 찾을 수 없습니다. 이름과 현재 "
                                   "디렉터리(%s)를 확인하세요.", a->plan.in_file, cwd);
                else
                    doc_add_bullet(d, ST_NORMAL, 2, "< 의 입력 파일 %s 을(를) 열지 못했습니다: %s",
                                   a->plan.in_file, why);
            } else if (p->fail_stage == STAGE_OPEN_OUTPUT) {
                if (p->fail_errno == ENOENT)
                    doc_add_bullet(d, ST_NORMAL, 2, "출력 파일 %s 을(를) 만들 수 없습니다. 경로 중간의 "
                                   "디렉터리가 있는지 확인하세요.", a->plan.out_file);
                else if (p->fail_errno == ELOOP)
                    doc_add_bullet(d, ST_NORMAL, 2, "출력 파일 %s 이(가) 심볼릭 링크라 열지 않았습니다.",
                                   a->plan.out_file);
                else if (p->fail_errno == EACCES || p->fail_errno == EPERM)
                    doc_add_bullet(d, ST_NORMAL, 2, "출력 파일 %s 에 쓸 권한이 없습니다. ls -l 로 권한을 "
                                   "확인하세요.", a->plan.out_file);
                else
                    doc_add_bullet(d, ST_NORMAL, 2, "출력 파일 %s 을(를) 열지 못했습니다: %s",
                                   a->plan.out_file, why);
            } else {
                doc_add_bullet(d, ST_NORMAL, 2, "%s 단계에서 실패했습니다: %s",
                               fail_stage_name(p->fail_stage), why);
            }
            hints++;
        }
        add_hints_for_stderr(d, &p->err, cwd, &hints);
    }
    if (r->ncmds == 2 && proc_failed(&r->proc[0]) && !proc_failed(&r->proc[1]) &&
        !(r->proc[0].signaled && r->proc[0].signo == SIGPIPE)) {
        doc_add_bullet(d, ST_NORMAL, 2, "뒤 명령(%s)은 앞 명령이 파이프로 보낸 내용만 받습니다. "
                    "앞 명령이 실패해 받은 입력이 없거나 일부일 수 있습니다.", a->segs[1].name);
        hints++;
    }
    if (hints == 0)
        doc_add_ind(d, ST_DIM, 2, "(덧붙일 안내 없음)");
    doc_add_ind(d, ST_DIM, 2, "[4 연결 원리] 화면에서 이번 실행의 PID, fd 번호를 볼 수 있습니다.");
}

/* ================= 연결 원리 화면 ================= */

static void draw_box(Doc *d, const char *label, const char *side_note)
{
    int w = display_width(label);
    char border[160];
    int bw = w + 2;
    if (bw > (int)sizeof border - 3)
        bw = (int)sizeof border - 3;
    border[0] = '+';
    memset(border + 1, '-', (size_t)bw);
    border[bw + 1] = '+';
    border[bw + 2] = '\0';
    doc_add_ind(d, ST_CODE, 4, "%s", border);
    if (side_note)
        doc_add_ind(d, ST_CODE, 4, "| %s |  %s", label, side_note);
    else
        doc_add_ind(d, ST_CODE, 4, "| %s |", label);
    doc_add_ind(d, ST_CODE, 4, "%s", border);
}

static void arrow(Doc *d, const char *label)
{
    doc_add_ind(d, ST_CODE, 8, "|  %s", label);
    doc_add_ind(d, ST_CODE, 8, "v");
}

static void add_runtime_record(Doc *d, const Analysis *a, const RunResult *r)
{
    doc_add(d, ST_REAL, "[실행 기록] ESR(부모 프로세스)이 이번 실행에서 직접 받은 값입니다.");
    if (r->setup_failed)
        doc_add_ind(d, ST_BAD, 2, "준비 과정 오류: %s", r->setup_error);

    doc_add_ind(d, ST_LABEL, 2, "부모가 pipe()를 호출한 직후 받은 fd 번호 (읽기 끝 / 쓰기 끝)");
    char v[128];
    if (r->fd_out[0] >= 0) {
        snprintf(v, sizeof v, "%d / %d", r->fd_out[0], r->fd_out[1]);
        kv(d, ST_NORMAL, 4, "결과 수집 통로", v);
    }
    for (int i = 0; i < r->ncmds; i++) {
        if (r->proc[i].fd_err[0] < 0)
            continue;
        char k[MAX_WORD_BYTES + 32];
        snprintf(k, sizeof k, "%s 오류 통로", a->segs[i].name);
        snprintf(v, sizeof v, "%d / %d", r->proc[i].fd_err[0], r->proc[i].fd_err[1]);
        kv(d, ST_NORMAL, 4, k, v);
    }
    if (r->fd_link[0] >= 0) {
        snprintf(v, sizeof v, "%d / %d", r->fd_link[0], r->fd_link[1]);
        kv(d, ST_NORMAL, 4, "명령 연결 파이프", v);
    }
    for (int i = 0; i < r->ncmds; i++) {
        if (r->proc[i].fd_report[0] < 0)
            continue;
        char k[MAX_WORD_BYTES + 32];
        snprintf(k, sizeof k, "%s exec 보고 통로", a->segs[i].name);
        snprintf(v, sizeof v, "%d / %d", r->proc[i].fd_report[0], r->proc[i].fd_report[1]);
        kv(d, ST_NORMAL, 4, k, v);
    }
    doc_add_ind(d, ST_DIM, 4, "exec 보고 통로는 명령마다 따로 만들고 출력 통로와 함께 감시한 뒤 닫습니다.");

    doc_add_ind(d, ST_LABEL, 2, "fork() 반환값으로 받은 자식 PID");
    for (int i = 0; i < r->ncmds; i++) {
        char k[MAX_WORD_BYTES + 32];
        snprintf(k, sizeof k, "자식 %d (%s)", i + 1, a->segs[i].name);
        if (r->proc[i].pid > 0)
            snprintf(v, sizeof v, "%d", (int)r->proc[i].pid);
        else
            snprintf(v, sizeof v, "만들지 못함");
        kv(d, ST_NORMAL, 4, k, v);
    }

    doc_add_ind(d, ST_LABEL, 2, "exec 확인 (부모가 exec 보고 통로에서 읽은 결과)");
    for (int i = 0; i < r->ncmds; i++) {
        const ProcRecord *p = &r->proc[i];
        const char *msg;
        char buf[256];
        switch (p->exec_check) {
        case EXEC_OK:
            msg = (i == 0 && a->plan.in_file[0]) || (i == r->ncmds - 1 && a->plan.out_file[0])
                      ? "오류 보고 없이 통로가 닫힘 -> 파일 열기, dup2, execvp가 성공했다고 판단"
                      : "오류 보고 없이 통로가 닫힘 -> dup2와 execvp가 성공했다고 판단";
            break;
        case EXEC_FAILED:
            snprintf(buf, sizeof buf, "자식이 %s 실패를 보고함 (%s)",
                     fail_stage_name(p->fail_stage), strerror(p->fail_errno));
            msg = buf;
            break;
        case EXEC_UNCONFIRMED:
            msg = "확인하지 못함 (성공으로 표시하지 않음)";
            break;
        default:
            msg = "시도하지 않음";
            break;
        }
        kv(d, p->exec_check == EXEC_OK ? ST_NORMAL : ST_WARN, 4, a->segs[i].name, msg);
    }

    doc_add_ind(d, ST_LABEL, 2, "waitpid()로 받은 종료 상태");
    for (int i = 0; i < r->ncmds; i++) {
        const ProcRecord *p = &r->proc[i];
        if (!p->reaped)
            snprintf(v, sizeof v, "회수하지 않음");
        else if (p->exited)
            snprintf(v, sizeof v, "정상 종료, 종료 코드 %d", p->exit_code);
        else if (p->signaled)
            snprintf(v, sizeof v, "시그널 %d(%s)로 종료%s", p->signo, signal_name_ko(p->signo),
                     p->killed_by_esr ? " (ESR이 보냄)" : "");
        else
            snprintf(v, sizeof v, "알 수 없음");
        kv(d, ST_NORMAL, 4, a->segs[i].name, v);
    }
    doc_add_ind(d, ST_DIM, 2, "위 fd 번호는 부모 쪽 번호이며, 부모는 실행이 끝나기 전에 모두 닫았습니다.");
    if (a->plan.in_file[0] || a->plan.out_file[0])
        doc_add_ind(d, ST_DIM, 2, "< , > , >> 의 파일은 자식이 fork 후 직접 열기 때문에, 그 fd 번호는 "
                                  "부모(ESR)가 받지 않아 여기에 없습니다.");
    doc_add_ind(d, ST_DIM, 2, "자식 안에서 dup2 후 0, 1, 2번이 된다는 것은 [일반 원리]이고, "
                              "ESR이 자식 내부를 직접 관찰한 값은 아닙니다.");
}

static void add_theory(Doc *d, const Analysis *a)
{
    static const int FN_COLS[] = { 10 };
    doc_add(d, ST_THEORY, "[일반 원리] 각 함수가 하는 일 (이번 실행에서 관찰한 값이 아님)");
    const char *rows[][2] = {
        { "pipe",    "데이터 통로를 만든다. fd 두 개(읽기 끝, 쓰기 끝)를 돌려준다." },
        { "open",    "파일을 열어 fd를 받는다. < 는 읽기 전용, > 는 O_TRUNC(내용 비우기), >> 는 O_APPEND(끝에 쓰기)로 연다." },
        { "fork",    "자기 자신을 복제한 자식 프로세스를 만든다. 부모는 자식 PID를, 자식은 0을 받는다." },
        { "dup2",    "dup2(a, b): b번 fd가 a번과 같은 대상을 가리키게 한다. 표준 입출력을 파이프로 바꿀 때 쓴다." },
        { "close",   "쓰지 않는 fd를 닫는다. 쓰기 끝이 하나라도 열려 있으면 읽는 쪽은 입력 끝(EOF)을 받지 못한다." },
        { "exec",    "현재 프로세스를 다른 프로그램(cat, wc)으로 바꾼다. 성공하면 원래 코드로 돌아오지 않는다." },
        { "waitpid", "지정한 자식이 끝나기를 기다려 회수하고 종료 상태를 받는다. 회수하지 않으면 좀비로 남는다." },
    };
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        const char *cells[2] = { rows[i][0], rows[i][1] };
        doc_add_row(d, ST_NORMAL, 2, FN_COLS, cells, 2);
    }

    doc_blank(d);
    doc_add(d, ST_THEORY, "[ESR 실행 순서] runner.c 가 이 순서로 호출합니다. (자식 안의 단계는 코드상 순서)");
    int two = (a && a->can_run && a->nsegs == 2);
    doc_add_ind(d, ST_NORMAL, 2, "1. 부모: pipe()로 결과 수집 통로, 명령별 오류 통로%s를 만든다.",
                two ? ", 명령 연결 파이프" : "");
    doc_add_ind(d, ST_NORMAL, 2, "2. 부모: 명령마다 exec 보고 통로를 만들고 fork() 한다.");
    if (a && (a->has_in_redir || a->has_out_redir)) {
        char what[160];
        snprintf(what, sizeof what, "%s%s%s",
                 a->has_in_redir ? "첫 명령은 < 파일" : "",
                 (a->has_in_redir && a->has_out_redir) ? ", " : "",
                 a->has_out_redir ? (a->out_append ? "마지막 명령은 >> 파일" : "마지막 명령은 > 파일") : "");
        doc_add_ind(d, ST_NORMAL, 4, "자식: %s을 open 한다. (실패하면 보고 통로로 알리고 종료 코드 1)", what);
    }
    doc_add_ind(d, ST_NORMAL, 4, "자식: dup2로 0, 1, 2번을 연결하고, 원래 fd를 모두 close 한 뒤 execvp.");
    doc_add_ind(d, ST_NORMAL, 2, "3. 부모: 자식에게 넘긴 쓰기 끝%s을 close 한다.",
                two ? "과 명령 연결 파이프 양쪽 끝" : "");
    doc_add_ind(d, ST_NORMAL, 2, "4. 부모: poll()로 exec 보고, 출력과 오류를 함께 읽으며 자식 종료와 시간 제한을 감시한다.");
    doc_add_ind(d, ST_NORMAL, 2, "5. 부모: 자식마다 waitpid()를 불러 회수하고 종료 상태를 확인한다.");
    doc_add_ind(d, ST_DIM, 2, "exec 이후 cat, wc 내부에서 일어나는 일은 ESR이 추적하지 않습니다.");
}

void view_flow(Doc *d, const Analysis *a, const RunResult *r, int detail)
{
    doc_clear(d);
    if (!a || a->fatal || a->nsegs == 0 || a->segs[0].nwords == 0) {
        doc_add(d, ST_TITLE, "연결 원리");
        doc_add(d, ST_NORMAL, "[3 구성/실행] 화면에서 명령을 입력하고 Enter로 분석하면,");
        doc_add(d, ST_NORMAL, "그 명령의 구성을 바탕으로 연결 그림을 보여 줍니다.");
        doc_add(d, ST_DIM, "예: cat input.txt | wc -l");
        doc_blank(d);
        if (detail)
            add_theory(d, a);
        else
            doc_add(d, ST_DIM, "[d] 상세 보기: pipe, fork, dup2, close, exec, waitpid [일반 원리]");
        return;
    }

    doc_add(d, ST_TITLE, "연결 원리   명령: %s", a->input);
    int only_pipes = 1;
    for (int s = 0; s < a->nsegs; s++)
        if (a->segs[s].op_after != TK_NONE && a->segs[s].op_after != TK_PIPE)
            only_pipes = 0;

    doc_add(d, ST_LABEL, "데이터 흐름 (이번 명령의 구성 기준: 명령 %d개, 파이프 %d개)",
            a->nsegs, a->npipes);
    if (!a->can_run)
        doc_add(d, ST_WARN, "이 명령은 실행할 수 없어 아래 그림은 구조 설명일 뿐입니다.");

    if (!only_pipes) {
        doc_add(d, ST_WARN, "파이프가 아닌 연산자(; && || & 등)가 있어 데이터 흐름 그림을 그리지 않습니다.");
    } else {
        doc_blank(d);
        if (a->has_in_redir)
            doc_add_ind(d, ST_CODE, 4, "[ 파일 %s ]  (< : 자식 1이 읽기 전용으로 open)", a->in_target);
        else
            doc_add_ind(d, ST_CODE, 4, "/dev/null (빈 입력)");
        for (int s = 0; s < a->nsegs; s++) {
            const Segment *S = &a->segs[s];
            arrow(d, "표준 입력(0)");
            char label[MAX_INPUT_BYTES + 32];
            snprintf(label, sizeof label, "자식 %d: %s", s + 1, S->nwords ? S->display : "(빈 명령)");
            char side[MAX_WORD_BYTES + 48];
            snprintf(side, sizeof side, "표준 오류(2) -> ESR (%s 오류 통로)", S->name);
            draw_box(d, label, side);
            /* 그림 위, 아래 끝에 그린 리다이렉션이 아닌 것 (위치 규칙 위반 등) */
            for (int k = 0; k < S->nredirs; k++) {
                const Redir *rd = &S->redirs[k];
                int drawn = (rd->op == TK_REDIR_IN)
                                ? (s == 0 && a->has_in_redir && strcmp(rd->target, a->in_target) == 0)
                                : (s == a->nsegs - 1 && a->has_out_redir &&
                                   strcmp(rd->target, a->out_target) == 0);
                if (!drawn)
                    doc_add_ind(d, ST_WARN, 8, "%s %s : 이 위치의 리다이렉션은 실행하지 않습니다",
                                rd->op == TK_REDIR_IN ? "<" : (rd->op == TK_REDIR_APPEND ? ">>" : ">"),
                                rd->target);
            }
            arrow(d, "표준 출력(1)");
            if (s < a->nsegs - 1)
                doc_add_ind(d, ST_CODE, 4, "[ 파이프: 명령 연결 통로 ]");
        }
        if (a->has_out_redir)
            doc_add_ind(d, ST_CODE, 4, "[ 파일 %s ]  (%s : 마지막 자식이 %s로 open)", a->out_target,
                        a->out_append ? ">>" : ">", a->out_append ? "끝에 덧붙이기" : "내용을 비우고 쓰기");
        else
            doc_add_ind(d, ST_CODE, 4, "ESR 화면 (결과 수집 통로)");
        doc_blank(d);
        doc_add_ind(d, ST_DIM, 2, "인자로 준 파일 이름은 명령에 글자로 전달될 뿐이고, 그 파일을 여는 것은 명령(자식) 자신입니다.");
        if (a->has_in_redir || a->has_out_redir)
            doc_add_ind(d, ST_DIM, 2, "< , > , >> 의 파일은 반대로 ESR 코드가 fork 후 자식 안에서(exec 전에) 열어 "
                                      "0번이나 1번에 연결합니다. 명령은 파일 이름을 모르고 0번, 1번만 씁니다.");
        if (a->nsegs == 2)
            doc_add_ind(d, ST_NORMAL, 2, "%s 의 표준 출력이 파이프를 지나 %s 의 표준 입력이 됩니다.",
                        a->segs[0].name, a->segs[1].name);
    }

    doc_blank(d);
    if (r)
        add_runtime_record(d, a, r);
    else if (a->can_run)
        doc_add(d, ST_DIM, "[실행 기록] 아직 이 명령을 실행하지 않았습니다. [3] 화면에서 실행하면 PID와 fd 번호가 나옵니다.");
    else
        doc_add(d, ST_DIM, "[실행 기록] 실행할 수 없는 명령이라 실행 기록이 없습니다.");

    doc_blank(d);
    if (detail)
        add_theory(d, a);
    else
        doc_add(d, ST_DIM, "[d] 상세 보기: pipe, fork, dup2, close, exec, waitpid [일반 원리]");
}

/* ================= 도움말 ================= */

void view_help(Doc *d)
{
    doc_clear(d);
    doc_add(d, ST_TITLE, "도움말 (? 또는 Esc로 닫기)");
    doc_add(d, ST_LABEL, "어디서나");
    doc_add_ind(d, ST_NORMAL, 2, "Tab / Shift+Tab   다음 / 이전 화면");
    doc_add_ind(d, ST_NORMAL, 2, "Ctrl+C            ESR 종료");
    doc_add(d, ST_LABEL, "입력 중일 때 (화면 아래에 [입력 중] 표시)");
    doc_add_ind(d, ST_NORMAL, 2, "글자 입력, Backspace, Delete, 왼쪽/오른쪽, Home/End, Ctrl+U(모두 지우기)");
    doc_add_ind(d, ST_NORMAL, 2, "Enter             찾기 화면: 검색 / 구성 화면: 분석");
    doc_add_ind(d, ST_NORMAL, 2, "Esc               입력 끝내기 (단축키를 쓰려면 먼저 Esc)");
    doc_add(d, ST_LABEL, "입력 중이 아닐 때");
    doc_add_ind(d, ST_NORMAL, 2, "1 2 3 4           찾기 / 설명 / 구성,실행 / 연결 원리 화면");
    doc_add_ind(d, ST_NORMAL, 2, "위/아래, PgUp/PgDn, Home/End   스크롤 (찾기 화면: 결과 선택)");
    doc_add_ind(d, ST_NORMAL, 2, "/ 또는 e          다시 입력");
    doc_add_ind(d, ST_NORMAL, 2, "?                 이 도움말");
    doc_add_ind(d, ST_NORMAL, 2, "q                 ESR 종료");
    doc_add(d, ST_LABEL, "화면별");
    doc_add_ind(d, ST_NORMAL, 2, "1 찾기     Enter: 설명 보기   r: 선택한 명령 줄을 구성/실행 입력창으로");
    doc_add_ind(d, ST_NORMAL, 2, "2 설명     n/p 또는 오른쪽/왼쪽: 다음/이전 명령   r: 예시 명령 가져가기");
    doc_add_ind(d, ST_NORMAL, 2, "3 구성     Enter(입력 중): 분석   Enter(입력 끝): 실행   y/n: 확인 창");
    doc_add_ind(d, ST_NORMAL, 2, "4 원리     d: 상세 보기 [일반 원리] 켜기/끄기");
    doc_blank(d);
    doc_add(d, ST_LABEL, "알아 둘 점");
    doc_add_bullet(d, ST_NORMAL, 2, "한글 입력 상태에서는 단축키(q, r, y ...)가 동작하지 않을 수 있습니다. 영문 상태로 바꾸세요.");
    doc_add_bullet(d, ST_NORMAL, 2, "실행되는 명령의 표준 입력은 /dev/null 입니다 (< 파일 을 쓰면 그 파일). 키보드 입력을 기다리는 사용은 지원하지 않습니다.");
    doc_add_bullet(d, ST_NORMAL, 2, "> 는 파일 내용을 지우고 덮어쓰고, >> 는 끝에 덧붙입니다. 둘 다 실행 전에 확인 창이 뜹니다.");
    doc_add_bullet(d, ST_NORMAL, 2, "실행 시간 제한을 넘으면 ESR이 명령을 강제로 끝냅니다. (기본 10초)");
    doc_add_bullet(d, ST_NORMAL, 2, "실행 중에는 키 입력을 받지 않습니다. (실행 취소 키는 확장 기능)");
}

/* ================= 화면 모드의 간결한 읽기 화면 ================= */
/* CLI 문구와 원본 상세 문서는 유지한다. UI의 자세히 보기에서 원문을 연다. */

void view_tui_home(Doc *d)
{
    doc_clear(d);
    doc_add(d, ST_TITLE, "검색창에 할 일을 입력하세요. 예: 복사, 줄 수");
}

static void tui_search_item(Doc *d, int id, const char *name, const char *cmd,
                            const char *rel, const char *summary, int selected)
{
    doc_add_ind(d, ST_NORMAL, 2, "%s", summary);
    doc_mark_last_selectable(d, id);
    doc_add_ind(d, ST_DIM, 4, "%s | %s", name, rel);
    doc_mark_last_selectable(d, id);
    if (id == selected) {
        doc_add_ind(d, ST_CODE, 4, "%s", cmd);
        doc_mark_last_selectable(d, id);
    }
    doc_blank(d);
}

int view_tui_search(Doc *d, const CommandDB *db, const SearchOutput *so,
                    const char *query, SearchItem *items, int selected)
{
    doc_clear(d);
    int n = 0;
    doc_add(d, ST_TITLE, "검색 결과: %s", query);
    for (int i = 0; i < so->nmatch && n < MAX_SEARCH_ITEMS; i++) {
        const SearchMatch *m = &so->matches[i];
        tui_search_item(d, n, db->cmds[m->cmd_index].name, m->cmdline,
                        m->name_match ? "명령어 이름" : relation_label(m->rel),
                        m->summary, selected);
        items[n++] = (SearchItem){m->cmd_index, m->cmdline};
    }
    if (n == 0) {
        doc_add(d, ST_WARN, "검색 결과가 없습니다.");
        doc_blank(d);
        doc_add(d, ST_NORMAL, "등록된 키워드나 명령어 이름으로 다시 검색해 보세요.");
        doc_add(d, ST_DIM, "예: 복사, 줄 수, ls");
        return 0;
    }
    if (so->keyword && so->keyword->note) {
        doc_blank(d);
        doc_add_bullet(d, ST_WARN, 0, "%s", so->keyword->note);
    }
    return n;
}

void view_tui_command(Doc *d, const CommandDB *db, int cmd_index, const AllowList *al)
{
    const CommandInfo *c = &db->cmds[cmd_index];
    doc_clear(d);
    doc_add(d, ST_TITLE, "명령어 %s", c->name);
    doc_add_ind(d, ST_NORMAL, 2, "%s", c->summary);
    doc_blank(d);
    doc_add(d, ST_LABEL, "사용법");
    doc_add_ind(d, ST_CODE, 2, "%s", c->usage);
    const AllowEntry *e;
    const char *why;
    PolicyVerdict pv = policy_check(al, c->name, &e, &why);
    doc_add_ind(d, pv == POL_ALLOWED ? ST_OK : ST_BAD, 2, "실행 허용: %s",
                pv == POL_ALLOWED ? (e->kind == RUN_CONFIRM ? "파일 변경 전 확인 필요" : "가능") : why);
    if (c->has_example) {
        const ExampleInfo *x = &c->ex;
        doc_blank(d);
        doc_add(d, ST_STATIC, "[고정 예시] 이렇게 사용해 보세요");
        doc_add_ind(d, ST_CODE, 2, "%s", x->cmd);

        if (x->file) {
            doc_add_ind(d, ST_LABEL, 2, "입력 파일: %s", x->file);
            for (int i = 0; i < x->nin; i++)
                doc_add_ind(d, ST_CODE, 4, "%s", x->in[i]);
        }
        doc_add_ind(d, ST_LABEL, 2, "예상 출력");
        if (x->no_output) doc_add_ind(d, ST_DIM, 4, "(출력 없음)");
        for (int i = 0; i < x->nout; i++)
            doc_add_ind(d, ST_CODE, 4, "%s", x->out[i]);
    }
    doc_blank(d);

}

void view_tui_analysis(Doc *d, const Analysis *a)
{
    doc_clear(d);
    doc_add(d, ST_TITLE, "실행할 명령");
    doc_add_ind(d, ST_CODE, 2, "%s", a->input);
    doc_blank(d);
    if (a->fatal) doc_add(d, ST_BAD, "%s", a->fatal_msg);
    if (a->can_run) {
        doc_add(d, a->needs_confirm ? ST_WARN : ST_OK, "%s",
                a->needs_confirm ? "실행할 수 있습니다. 파일 변경 전에 다시 확인합니다." : "실행할 수 있습니다.");
        doc_add(d, ST_DIM, "명령 %d개 / 파이프 %d개", a->nsegs, a->npipes);
    } else {
        doc_add(d, ST_BAD, "이 명령은 실행할 수 없습니다.");
        for (int i = 0; i < a->nreasons; i++)
            doc_add_bullet(d, ST_BAD, 2, "%s", a->reasons[i]);
    }
    for (int i = 0; i < a->nnotes; i++)
        doc_add_bullet(d, ST_WARN, 2, "%s", a->notes[i]);
    doc_blank(d);
    doc_add(d, ST_LABEL, "명령을 나누어 보면");
    for (int i = 0; i < a->nparts; i++) {
        const ExplainPart *p = &a->parts[i];
        doc_add_ind(d, ST_CODE, 2, "%s  [%s]", p->text, p->kind_label);
        doc_add_ind(d, status_style(p->status), 4, "%s%s", status_word(p->status), p->meaning);
        doc_blank(d);
    }
    if (a->parts_truncated) doc_add(d, ST_DIM, "일부 설명을 생략했습니다.");
}

/* Only generated headings delimit sections. Program output may contain identical
 * words (or whole headings) and must never be interpreted as document structure. */
static int tui_heading(const DocLine *line, const char *prefix)
{
    return line->style == ST_LABEL &&
           strncmp(line->text, prefix, strlen(prefix)) == 0;
}

void view_tui_result(Doc *d, const CommandDB *db, const Analysis *a,
                     const RunResult *r, const char *cwd)
{
    Doc full;
    doc_init(&full);
    view_result(&full, db, a, r, cwd);
    if (d->n > 0) doc_blank(d);
    doc_set_anchor(d);
    doc_add(d, ST_REAL, "[실행 결과]");

    int failed = 0, no_match = 0, uncertain = 0;
    for (int i = 0; i < r->ncmds; i++) {
        const ProcRecord *p = &r->proc[i];
        int grep_empty = p->exec_check == EXEC_OK && p->exited &&
                         p->exit_code == 1 && !strcmp(a->segs[i].name, "grep");
        if (grep_empty) no_match = 1;
        else if (proc_failed(p)) failed = 1;
        if (p->pid <= 0 || !p->reaped || p->exec_check != EXEC_OK ||
            (!p->exited && !p->signaled)) uncertain = 1;
    }
    if (r->setup_failed)
        doc_add(d, ST_BAD, "실행 준비 오류: %s", r->setup_error);
    else if (r->timed_out)
        doc_add(d, ST_WARN, "시간 초과로 실행을 중단했습니다. 받은 출력까지 표시합니다.");
    else if (failed)
        doc_add(d, ST_BAD, "명령 실행에 실패했습니다. 아래 안내와 오류를 확인하세요.");
    else if (uncertain)
        doc_add(d, ST_WARN, "실행 상태를 확인하지 못했습니다. 자세히 읽기에서 기록을 확인하세요.");
    else if (no_match)
        doc_add(d, ST_NORMAL, "일치하는 줄이 없습니다. grep 검색을 마쳤습니다.");
    else
        doc_add(d, ST_OK, "실행을 마쳤습니다.");

    int output_start = -1, output_end = full.n, hint_start = -1;
    for (int i = 0; i < full.n; i++) {
        if (output_start < 0 && tui_heading(&full.lines[i], "  표준 출력"))
            output_start = i;
        if (tui_heading(&full.lines[i], "  종료 상태 (waitpid로 확인)"))
            output_end = i;
        if (tui_heading(&full.lines[i], "  안내")) hint_start = i + 1;
    }
    /* Explain recoverable errors before the captured output, preserving every
     * generated hint, including pipeline and timeout warnings. */
    if (hint_start >= 0) {
        for (int i = hint_start; i < full.n; i++) {
            const DocLine *line = &full.lines[i];
            if (line->style == ST_DIM &&
                (strstr(line->text, "(덧붙일 안내 없음)") ||
                 strstr(line->text, "[4 연결 원리] 화면에서"))) continue;
            doc_copy_line(d, line);
        }
    }
    if (output_start >= 0) {
        for (int i = output_start; i < output_end; i++) {
            const DocLine *line = &full.lines[i];
            if (tui_heading(line, "  표준 오류 (") && i + 1 < output_end &&
                full.lines[i + 1].style == ST_DIM &&
                !strcmp(full.lines[i + 1].text, "      (없음)")) {
                i++;
                continue;
            }
            doc_copy_line(d, line);
        }
    }
    doc_add(d, ST_DIM, "종료 상태와 실행 기록은 자세히 읽기에서 확인하세요.");
    doc_free(&full);
}

/* ================= 4 연결 원리 (화면 모드) =================
 *
 * 그림은 입력한 명령의 구성(Analysis)으로 그린다. 실제 출력, 종료 상태, PID, fd는
 * 같은 명령의 실행 기록(RunResult)에 있을 때만 보여 준다.
 * runner는 명령 사이 파이프를 지난 데이터를 수집하지 않는다. 그래서 데이터 예시는
 * 화면을 그리는 시점에 파일 앞부분을 따로 읽은 것이며, 그렇다고 화면에 적는다.
 *
 * 배치 (본문 폭에 따라 자동 선택, 연결 순서는 모두 같다)
 *   아주 넓음: [파일] --> [명령 1] --파이프--> [명령 2], 출력은 명령 2 아래
 *   보통(80칸): 파일은 명령 1 위, 두 명령은 나란히
 *   좁음: 모두 세로 */

#define FLOW_TEXT   (MAX_INPUT_BYTES + 64)
#define FLOW_LINES  8
#define FLOW_INDENT 2
#define FLOW_MIN_W  10
#define FLOW_SRC_W  18   /* 파일 상자 안 내용의 최대 폭 */

static const char FLOW_LINK[] = "파이프";
static const char FLOW_FROM[] = "쓰기 끝";
static const char FLOW_TO[]   = "읽기 끝";

/* ---- 표시 시점의 파일 앞부분 (실행 중 전달된 데이터가 아님) ---- */
#define PEEK_BYTES 1024
#define PEEK_LINES 3
#define PEEK_COLS  40

typedef struct {
    char line[PEEK_LINES][PEEK_COLS * 4 + 16];
    int has_nl[PEEK_LINES];
    int nlines;
    int more;        /* 보여 준 줄 뒤에 내용이 더 있음 */
    int whole;       /* 파일 전체를 읽었음 (newlines가 의미 있음) */
    long newlines;
    int esc_cr, esc_tab, esc_bs;   /* 보여 준 줄에서 기호로 바꾼 문자 */
} FilePeek;

/* s를 maxw 칸 안에 맞춘다. 넘치면 글자 경계에서 자르고 "..."를 붙인다. */
static void fit_width(char *s, size_t size, int maxw)
{
    if (maxw < 4 || size < 4 || display_width(s) <= maxw)
        return;
    mbstate_t st;
    memset(&st, 0, sizeof st);
    size_t len = strlen(s), i = 0;
    int w = 0;
    while (i < len) {
        wchar_t wc;
        size_t r = mbrtowc(&wc, s + i, len - i, &st);
        int cw = 1;
        if (r == (size_t)-1 || r == (size_t)-2 || r == 0) {
            memset(&st, 0, sizeof st);
            r = 1;
        } else {
            cw = wcwidth(wc);
            if (cw < 0)
                cw = 1;
        }
        if (w + cw > maxw - 3)
            break;
        w += cw;
        i += r;
    }
    if (i > size - 4)
        i = size - 4;
    memcpy(s + i, "...", 4);
}

/* 0 = 읽음, -1 = 열 수 없음, -2 = 일반 파일이 아님.
 * FIFO나 장치 파일에서 화면이 멈추지 않도록 일반 파일만, 앞 1KB만 읽는다. */
static int flow_peek_file(const char *path, FilePeek *pk)
{
    memset(pk, 0, sizeof *pk);
    struct stat st;
    if (stat(path, &st) != 0)
        return -1;
    if (!S_ISREG(st.st_mode))
        return -2;
    int fd = open(path, O_RDONLY | O_NOCTTY | O_NONBLOCK);
    if (fd < 0)
        return -1;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        return -2;
    }
    char buf[PEEK_BYTES + 1];
    size_t len = 0;
    while (len < sizeof buf) {
        ssize_t n = read(fd, buf + len, sizeof buf - len);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        len += (size_t)n;
    }
    close(fd);
    pk->whole = len <= PEEK_BYTES;   /* 한 바이트 더 읽혔으면 뒤 내용이 있다 */
    if (!pk->whole)
        len = PEEK_BYTES;
    if (pk->whole)
        for (size_t k = 0; k < len; k++)
            if (buf[k] == '\n')
                pk->newlines++;

    size_t i = 0;
    while (i < len && pk->nlines < PEEK_LINES) {
        char raw[PEEK_COLS * 4 + 16];
        size_t o = 0;
        while (i < len && buf[i] != '\n') {
            unsigned char c = (unsigned char)buf[i];
            const char *esc = c == '\\' ? "\\\\" : c == '\t' ? "\\t" : c == '\r' ? "\\r" : NULL;
            if (o + 4 >= sizeof raw)
                break;
            if (esc) {
                if (c == '\r') pk->esc_cr = 1;
                else if (c == '\t') pk->esc_tab = 1;
                else pk->esc_bs = 1;
                memcpy(raw + o, esc, 2);
                o += 2;
            } else {
                raw[o++] = (char)(c < 0x20 || c == 0x7f ? '?' : c);
            }
            i++;
        }
        raw[o] = '\0';
        /* 줄이 너무 길거나 읽은 범위 끝에서 끊겼으면 "..."로 표시한다 */
        int cut = (i < len && buf[i] != '\n') || (!pk->whole && i == len);
        while (i < len && buf[i] != '\n')
            i++;
        int before = display_width(raw);
        fit_width(raw, sizeof raw, PEEK_COLS);
        if (cut && display_width(raw) == before) {
            size_t rl = strlen(raw);
            if (rl + 4 <= sizeof raw)
                memcpy(raw + rl, "...", 4);
        }
        copy_str(pk->line[pk->nlines], sizeof pk->line[0], raw);
        pk->has_nl[pk->nlines] = i < len && buf[i] == '\n';
        pk->nlines++;
        if (i < len)
            i++;   /* '\n' */
    }
    pk->more = i < len || !pk->whole;
    return 0;
}

/* ---- 그림 구성 ---- */
typedef struct {
    char line[FLOW_LINES][FLOW_TEXT];
    int n;
    int divider;     /* 1이면 첫 줄(제목) 아래에 구분선 */
} FlowBox;

typedef struct {
    int n;                                   /* 명령 상자 수 = 명령 구간 수 */
    FlowBox box[MAX_SEGMENTS];
    int has_src;
    char src[FLOW_TEXT];                     /* 세로/보통 배치의 입력 표시: "파일 input.txt" */
    FlowBox srcbox;                          /* 아주 넓은 배치의 파일 상자 */
    int srcbox_peek;                         /* 파일 상자에 표시 시점 내용을 넣었는가 */
    char src_label[64], src_extra[64];       /* "파일 읽기", "(<)" */
    char pipe_note[64];                      /* "(파일 내용 전달)" */
    char dst[FLOW_TEXT], dst_label[96];      /* 마지막 명령의 출력이 가는 곳 */
    char note[FLOW_TEXT];                    /* 출력 쪽에 붙이는 한 줄 (실제 출력 등) */
    int note_style;
    int fork_tree;                           /* 자세히 읽기: fork() 화살표를 그린다 */
    int fork_failed;                         /* 실행 기록에 만들지 못한 자식이 있음 */
    int peek_rc;                             /* flow_peek_file 결과, 읽지 않았으면 1 */
    FilePeek peek;
} FlowDiagram;

static void box_add(FlowBox *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void box_add(FlowBox *b, const char *fmt, ...)
{
    if (b->n >= FLOW_LINES)
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b->line[b->n], FLOW_TEXT, fmt, ap);
    va_end(ap);
    b->n++;
}

static int box_inner(const FlowBox *b)
{
    int inner = FLOW_MIN_W;
    for (int k = 0; k < b->n; k++) {
        int w = display_width(b->line[k]);
        if (w > inner)
            inner = w;
    }
    return inner;
}

static int box_rows(const FlowBox *b) { return b->n + (b->divider && b->n > 1); }

static void box_fit(FlowBox *b, int inner)
{
    for (int k = 0; k < b->n; k++)
        fit_width(b->line[k], FLOW_TEXT, inner);
}

/* 한 줄을 칸 단위로 쌓는다. 상자와 화살표의 위치를 칸 수로 맞추기 위해 쓴다. */
typedef struct {
    char s[2048];
    size_t n;
    int w;
} Row;

static void row_init(Row *r)
{
    r->s[0] = '\0';
    r->n = 0;
    r->w = 0;
}

static void row_put(Row *r, const char *t)
{
    size_t k = strlen(t);
    if (k > sizeof r->s - 1 - r->n)
        k = sizeof r->s - 1 - r->n;
    memcpy(r->s + r->n, t, k);
    r->n += k;
    r->s[r->n] = '\0';
    r->w += display_width(t);
}

static void row_to(Row *r, int col)
{
    while (r->w < col && r->n + 1 < sizeof r->s) {
        r->s[r->n++] = ' ';
        r->w++;
    }
    r->s[r->n] = '\0';
}

static void row_at(Row *r, int col, const char *t)
{
    row_to(r, col);
    row_put(r, t);
}

static void row_emit(Doc *d, Row *r, int style)
{
    while (r->n > 0 && r->s[r->n - 1] == ' ')
        r->s[--r->n] = '\0';
    doc_add(d, style, "%s", r->s);
    row_init(r);
}

static void row_rule(Row *r, char edge, char fill, int inner)
{
    char e[2] = { edge, '\0' }, f[2] = { fill, '\0' };
    row_put(r, e);
    for (int i = 0; i < inner + 2; i++)
        row_put(r, f);
    row_put(r, e);
}

/* 높이 h(내용 줄 수)인 상자의 idx번째 줄. 0과 h+1은 테두리, 모자란 줄은 빈칸. */
static void row_box(Row *r, const FlowBox *b, int idx, int inner, int h)
{
    int x = r->w;
    if (idx == 0 || idx == h + 1) {
        row_rule(r, '+', '-', inner);
        return;
    }
    int j = idx - 1;
    int div = b->divider && b->n > 1;
    if (div && j == 1) {
        row_rule(r, '|', '-', inner);
        return;
    }
    int k = (div && j > 1) ? j - 1 : j;
    row_put(r, "| ");
    if (k < b->n)
        row_put(r, b->line[k]);
    row_to(r, x + 2 + inner);
    row_put(r, " |");
}

/* 아래로 가는 화살표: "| 라벨" 다음 줄에 "v 라벨2" */
static void emit_down(Doc *d, int x, const char *label, const char *head_label)
{
    Row r;
    row_init(&r);
    row_at(&r, x, "| ");
    row_put(&r, label);
    row_emit(d, &r, ST_CODE);
    row_at(&r, x, "v");
    if (head_label && head_label[0]) {
        row_put(&r, " ");
        row_put(&r, head_label);
    }
    row_emit(d, &r, ST_CODE);
}

/* 두 상자 사이 칸: 가운데 줄 근처에 위, 화살표, 아래 문구를 놓는다. */
static void row_gap(Row *r, int x, int gap, int idx, int mid, const char *top,
                    const char *arrow, const char *bottom)
{
    const char *t = idx == mid - 1 ? top : idx == mid ? arrow : idx == mid + 1 ? bottom : NULL;
    if (t && t[0])
        row_at(r, x + (gap - display_width(t)) / 2, t);
}

static void flow_render(Doc *d, FlowDiagram *g, int width)
{
    const int I = FLOW_INDENT;
    if (width < 40)
        width = 40;
    int inner[MAX_SEGMENTS];
    for (int s = 0; s < g->n; s++)
        inner[s] = box_inner(&g->box[s]);

    char pipe_arrow[64], src_arrow[32] = "--------->", src_full[160];
    snprintf(pipe_arrow, sizeof pipe_arrow, "%s --> %s", FLOW_FROM, FLOW_TO);
    snprintf(src_full, sizeof src_full, "%s%s%s", g->src_label, g->src_extra[0] ? " " : "", g->src_extra);
    int gap = display_width(pipe_arrow);
    if (display_width(g->pipe_note) > gap) gap = display_width(g->pipe_note);
    gap += 2;
    int src_gap = display_width(g->src_label);
    if (display_width(g->src_extra) > src_gap) src_gap = display_width(g->src_extra);
    if (display_width(src_arrow) > src_gap) src_gap = display_width(src_arrow);
    src_gap += 2;

    for (int k = 0; k < g->srcbox.n; k++)
        fit_width(g->srcbox.line[k], FLOW_TEXT, FLOW_SRC_W);
    int sinner = box_inner(&g->srcbox);

    int two = g->n == 2;
    int wide2 = two && I + (inner[0] + 4) + gap + (inner[1] + 4) <= width;
    int wide3 = wide2 && g->has_src &&
                I + (sinner + 4) + src_gap + (inner[0] + 4) + gap + (inner[1] + 4) <= width;
    if (!wide2) {
        int max_inner = width - I - 4;
        for (int s = 0; s < g->n; s++)
            if (inner[s] > max_inner) {
                inner[s] = max_inner;
                box_fit(&g->box[s], max_inner);
            }
    }
    fit_width(g->src, sizeof g->src, width - I - 4);
    fit_width(g->dst, sizeof g->dst, width - I - 4);
    g->srcbox_peek = g->srcbox_peek && wide3;

    Row r;
    row_init(&r);
    int x0 = wide3 ? I + sinner + 4 + src_gap : I;        /* 명령 1 상자 */
    int x1 = x0 + inner[0] + 4 + gap;                      /* 명령 2 상자 (나란히일 때) */
    int arrow_x = I + 4, dst_x = I;

    /* 자세히 읽기: EasySeqRun이 fork()로 두 자식을 만드는 화살표 */
    int tree = g->fork_tree && wide2 && (wide3 || !g->has_src);
    if (tree) {
        int c0 = x0 + 4, c1 = x1 + 4;
        row_at(&r, c0, "EasySeqRun (부모): fork() 2번 호출");
        row_emit(d, &r, ST_CODE);
        row_at(&r, c0, "| fork 1번째");
        row_at(&r, c1, "| fork 2번째");
        row_emit(d, &r, ST_CODE);
        row_at(&r, c0, "v");
        row_at(&r, c1, "v");
        row_emit(d, &r, ST_CODE);
    } else if (g->fork_tree) {
        doc_add_ind(d, ST_CODE, I, "EasySeqRun (부모): fork() %d번 호출 -> 자식 %d개", g->n, g->n);
        doc_blank(d);
    } else if (g->fork_failed) {
        doc_add_ind(d, ST_WARN, I, "EasySeqRun (부모): 실행 기록에 만들지 못한 자식이 있습니다.");
        doc_blank(d);
    }

    if (g->has_src && !wide3) {
        row_at(&r, I, "[ ");
        row_put(&r, g->src);
        row_put(&r, " ]");
        row_emit(d, &r, ST_CODE);
        emit_down(d, arrow_x, src_full, NULL);
    }

    if (wide2) {
        int h = box_rows(&g->box[0]);
        if (box_rows(&g->box[1]) > h) h = box_rows(&g->box[1]);
        if (wide3 && box_rows(&g->srcbox) > h) h = box_rows(&g->srcbox);
        int mid = (h + 2) / 2;
        for (int idx = 0; idx < h + 2; idx++) {
            if (wide3) {
                row_to(&r, I);
                row_box(&r, &g->srcbox, idx, sinner, h);
                row_gap(&r, I + sinner + 4, src_gap, idx, mid, g->src_label, src_arrow, g->src_extra);
            }
            row_to(&r, x0);
            row_box(&r, &g->box[0], idx, inner[0], h);
            row_gap(&r, x0 + inner[0] + 4, gap, idx, mid, FLOW_LINK, pipe_arrow, g->pipe_note);
            row_to(&r, x1);
            row_box(&r, &g->box[1], idx, inner[1], h);
            row_emit(d, &r, ST_CODE);
        }
        arrow_x = x1 + 4;
        dst_x = x1;
    } else {
        for (int s = 0; s < g->n; s++) {
            if (s > 0) {
                /* 앞 명령의 쓰기 끝 -> 파이프 -> 다음 명령의 읽기 끝 */
                row_at(&r, arrow_x, "| ");
                row_put(&r, FLOW_FROM);
                row_emit(d, &r, ST_CODE);
                char mid_label[96];
                snprintf(mid_label, sizeof mid_label, "%s%s%s", FLOW_LINK,
                         g->pipe_note[0] ? " " : "", g->pipe_note);
                emit_down(d, arrow_x, mid_label, FLOW_TO);
            }
            int h = box_rows(&g->box[s]);
            for (int idx = 0; idx < h + 2; idx++) {
                row_to(&r, I);
                row_box(&r, &g->box[s], idx, inner[s], h);
                row_emit(d, &r, ST_CODE);
            }
        }
    }

    emit_down(d, arrow_x, g->dst_label, NULL);
    row_at(&r, dst_x, "[ ");
    row_put(&r, g->dst);
    row_put(&r, " ]");
    if (g->note[0] && r.w + 2 + display_width(g->note) <= width) {
        row_put(&r, "  ");
        row_put(&r, g->note);
        row_emit(d, &r, ST_CODE);
    } else {
        row_emit(d, &r, ST_CODE);
        if (g->note[0]) {
            /* 출력 상자 바로 아래에 두고, 넘치면 오른쪽 끝에 맞춘다 */
            int x = dst_x;
            if (x + display_width(g->note) > width)
                x = width - display_width(g->note);
            if (x < I)
                x = I;
            doc_add_ind(d, g->note_style, x, "%s", g->note);
        }
    }
}

/* 실행할 수 있는 명령에서, 첫 명령이 "cat 파일" 하나로 파일 내용을 그대로 보내는 경우의 파일 */
static const char *flow_cat_file(const Analysis *a)
{
    if (!a->can_run || a->has_in_redir || a->plan.nwords[0] != 2 ||
        strcmp(a->plan.words[0][0], "cat") || a->plan.words[0][1][0] == '-')
        return NULL;
    return a->plan.words[0][1];
}

/* cat 파일 | wc -l : 파일 내용을 보내고, 다음 명령은 줄바꿈 수만 센다. */
static const char *flow_line_count_file(const Analysis *a)
{
    const char *file = flow_cat_file(a);
    if (!file || a->plan.ncmds != 2 || a->has_redirect || a->plan.nwords[1] != 2 ||
        strcmp(a->plan.words[1][0], "wc") || strcmp(a->plan.words[1][1], "-l"))
        return NULL;
    return file;
}

/* 상자 안에 쓸 명령의 짧은 역할. 옵션에 따라 뜻이 바뀌는 wc는 옵션을 확인한다. */
static const char *flow_role(const Analysis *a, int i)
{
    const Segment *S = &a->segs[i];
    const char *name = S->name;
    if (!strcmp(name, "cat")) {
        int has_file = 0;
        if (a->can_run && i < a->plan.ncmds) {
            for (int k = 1; k < a->plan.nwords[i]; k++)
                if (a->plan.words[i][k][0] != '-')
                    has_file = 1;
        } else {
            has_file = S->nwords > 1;
        }
        return has_file ? "파일 내용을 전달합니다" : "받은 입력을 전달합니다";
    }
    if (!strcmp(name, "wc")) {
        if (a->can_run && i < a->plan.ncmds && a->plan.nwords[i] == 2) {
            const char *opt = a->plan.words[i][1];
            if (!strcmp(opt, "-l")) return "줄바꿈 수를 셉니다";
            if (!strcmp(opt, "-w")) return "단어 수를 셉니다";
            if (!strcmp(opt, "-c")) return "바이트 수를 셉니다";
        }
        return "개수를 셉니다";
    }
    static const struct { const char *name, *role; } ROLES[] = {
        { "ls", "목록을 출력합니다" },          { "grep", "찾는 줄만 출력합니다" },
        { "sort", "줄을 정렬합니다" },          { "head", "앞부분만 출력합니다" },
        { "tail", "뒷부분만 출력합니다" },      { "uniq", "이어진 중복 줄을 정리합니다" },
        { "cut", "필요한 부분만 출력합니다" },  { "seq", "숫자를 차례로 출력합니다" },
        { "echo", "인자를 출력합니다" },        { "pwd", "현재 위치를 출력합니다" },
        { "cp", "파일을 복사합니다" },          { "mv", "옮기거나 이름을 바꿉니다" },
        { "mkdir", "디렉터리를 만듭니다" },     { "touch", "파일을 만들거나 시각을 바꿉니다" },
    };
    for (size_t k = 0; k < sizeof ROLES / sizeof ROLES[0]; k++)
        if (!strcmp(name, ROLES[k].name))
            return ROLES[k].role;
    if (a->nsegs > 1)
        return i == 0 ? "출력을 다음 명령에 전달합니다" : "받은 입력을 처리합니다";
    return "명령을 실행합니다";
}

/* 상자에 넣는 짧은 종료 상태. 실행 기록에 있는 값만 쓴다. */
static void flow_short_status(const Analysis *a, const RunResult *r, int i, char *buf, size_t size)
{
    if (!r || i >= r->ncmds) {
        snprintf(buf, size, "실행 전");
        return;
    }
    const ProcRecord *p = &r->proc[i];
    if (p->pid <= 0)
        snprintf(buf, size, "실행하지 않음");
    else if (p->exec_check == EXEC_FAILED)
        snprintf(buf, size, "실행 준비 실패");
    else if (!p->reaped)
        snprintf(buf, size, "상태 확인 못 함");
    else if (p->exited)
        snprintf(buf, size, "종료 코드 %d (%s)", p->exit_code,
                 p->exit_code == 0 ? "성공" :
                 !strcmp(a->segs[i].name, "grep") && p->exit_code == 1 ? "일치 없음" : "실패");
    else if (p->signaled)
        snprintf(buf, size, "시그널 %d로 종료", p->signo);
    else
        snprintf(buf, size, "알 수 없는 상태");
}

/* 마지막 명령의 출력이 숫자 하나인지 확인한다 (wc -l 결과). */
static int flow_parse_count(const RunResult *r, unsigned long long *count)
{
    if (!r->out.data || !r->out.len || r->out.truncated)
        return 0;
    const char *digits = r->out.data + strspn(r->out.data, " \t");
    if (*digits < '0' || *digits > '9')
        return 0;
    char *end;
    errno = 0;
    *count = strtoull(digits, &end, 10);
    return errno != ERANGE && end + strspn(end, " \t\r\n") == r->out.data + r->out.len;
}

/* 출력 쪽에 붙일 한 줄. 실행 전, 실패, 시간 초과에서는 결과를 만들지 않는다. */
static void flow_output_note(const Analysis *a, const RunResult *r, int line_count, FlowDiagram *g)
{
    g->note[0] = '\0';
    g->note_style = ST_DIM;
    if (!a->can_run)
        return;
    if (!r) {
        snprintf(g->note, sizeof g->note, "실행 전: 출력 없음");
        return;
    }
    if (r->setup_failed) {
        g->note_style = ST_BAD;
        snprintf(g->note, sizeof g->note, "실행 준비 실패: 출력이 없습니다");
        return;
    }
    if (r->timed_out) {
        g->note_style = ST_WARN;
        snprintf(g->note, sizeof g->note, "시간 초과로 중단: 최종 출력을 확정하지 않습니다");
        return;
    }
    int failed = 0, uncertain = 0, no_match = 0;
    for (int i = 0; i < r->ncmds; i++) {
        const ProcRecord *p = &r->proc[i];
        if (p->exec_check == EXEC_OK && p->exited && p->exit_code == 1 &&
            !strcmp(a->segs[i].name, "grep"))
            no_match = 1;
        else if (proc_failed(p))
            failed = 1;
        if (p->pid <= 0 || !p->reaped || p->exec_check != EXEC_OK || (!p->exited && !p->signaled))
            uncertain = 1;
    }
    if (failed) {
        g->note_style = ST_BAD;
        snprintf(g->note, sizeof g->note, "명령 실패: [3 구성/실행]의 오류를 확인하세요");
    } else if (uncertain) {
        g->note_style = ST_WARN;
        snprintf(g->note, sizeof g->note, "실행 상태를 확인하지 못했습니다");
    } else if (line_count) {
        unsigned long long count;
        if (flow_parse_count(r, &count)) {
            g->note_style = ST_OK;
            snprintf(g->note, sizeof g->note, "실제 최종 출력: %llu", count);
        } else {
            g->note_style = ST_WARN;
            snprintf(g->note, sizeof g->note, "출력을 숫자로 확인하지 못했습니다");
        }
    } else if (a->has_out_redir) {
        g->note_style = ST_OK;
        snprintf(g->note, sizeof g->note, "실행 완료: 출력을 파일에 썼습니다");
    } else if (no_match) {
        snprintf(g->note, sizeof g->note, "일치하는 줄이 없어 출력이 없습니다");
    } else if (r->out.total == 0) {
        snprintf(g->note, sizeof g->note, "실행 완료: 출력 없음");
    } else {
        g->note_style = ST_OK;
        snprintf(g->note, sizeof g->note, "실행 완료: 출력은 [3 구성/실행]에 있습니다");
    }
}

static void flow_build(FlowDiagram *g, const Analysis *a, const RunResult *r, int detail)
{
    memset(g, 0, sizeof *g);
    g->n = a->nsegs < MAX_SEGMENTS ? a->nsegs : MAX_SEGMENTS;
    g->peek_rc = 1;
    const char *cat_file = flow_cat_file(a);
    const char *line_file = flow_line_count_file(a);
    int forked = detail && a->can_run;
    /* 실행 기록에서 fork()가 실패한 자식이 있으면 "생성"이라고 그리지 않는다 */
    if (forked && r)
        for (int s = 0; s < g->n; s++)
            if (s >= r->ncmds || r->proc[s].pid <= 0)
                g->fork_failed = 1;
    g->fork_tree = forked && !g->fork_failed;

    const char *src_name = a->has_in_redir ? a->in_target : cat_file;
    if (src_name) {
        g->has_src = 1;
        snprintf(g->src, sizeof g->src, "파일 %s", src_name);
        snprintf(g->src_label, sizeof g->src_label, "파일 읽기");
        if (a->has_in_redir)
            snprintf(g->src_extra, sizeof g->src_extra, "(< : 0번 입력)");
        else if (detail)
            snprintf(g->src_extra, sizeof g->src_extra, "(cat이 직접 엶)");
        FlowBox *sb = &g->srcbox;
        sb->divider = 1;
        box_add(sb, "%s", src_name);
        if (line_file) {
            g->peek_rc = flow_peek_file(line_file, &g->peek);
            if (g->peek_rc == 0) {
                g->srcbox_peek = 1;
                for (int k = 0; k < g->peek.nlines; k++)
                    box_add(sb, "%s%s", g->peek.line[k], g->peek.has_nl[k] ? "\\n" : "");
                if (g->peek.nlines == 0)
                    box_add(sb, "(빈 파일)");
                if (g->peek.more)
                    box_add(sb, "...");
                box_add(sb, "(표시 시점 내용)");
            } else {
                box_add(sb, "파일");
            }
        } else {
            box_add(sb, "파일");
        }
    }

    if (g->n == 2 && a->can_run)
        snprintf(g->pipe_note, sizeof g->pipe_note, "%s", line_file ? "파일 내용 전달" : "출력 전달");

    for (int s = 0; s < g->n; s++) {
        FlowBox *b = &g->box[s];
        const Segment *S = &a->segs[s];
        const char *shown = S->nwords ? S->display : "(빈 명령)";
        b->divider = 1;
        if (a->can_run) box_add(b, "자식 %d: %s", s + 1, shown);
        else box_add(b, "%s", shown);
        if (!forked) {
            box_add(b, "%s", flow_role(a, s));
            continue;
        }
        if (r && (s >= r->ncmds || r->proc[s].pid <= 0)) {
            /* 자식이 없으면 execvp, dup2도 일어나지 않았다 */
            box_add(b, "자식을 만들지 못함");
            box_add(b, "execvp, dup2 없음");
            continue;
        }
        if (g->n > 1) box_add(b, "fork() %d번째로 생성", s + 1);
        else box_add(b, "fork()로 생성");
        box_add(b, "execvp()로 %s 실행", S->name);
        if (s == 0 && a->has_in_redir) box_add(b, "dup2: 0번 <- 파일");
        if (s > 0) box_add(b, "dup2: 0번 <- %s", FLOW_TO);
        if (s < g->n - 1) box_add(b, "dup2: 1번 -> %s", FLOW_FROM);
        else if (a->has_out_redir) box_add(b, "dup2: 1번 -> 파일");
        else box_add(b, "dup2: 1번 -> 화면");
        char st[96];
        flow_short_status(a, r, s, st, sizeof st);
        box_add(b, "%s", st);
    }

    if (a->has_out_redir) {
        snprintf(g->dst, sizeof g->dst, "파일 %s", a->out_target);
        snprintf(g->dst_label, sizeof g->dst_label, "%s", a->out_append ? "파일 끝에 덧붙이기 (>>)" : "파일에 쓰기 (>)");
    } else {
        snprintf(g->dst, sizeof g->dst, "%s", detail ? "EasySeqRun 화면" : "화면");
        snprintf(g->dst_label, sizeof g->dst_label, "최종 출력");
    }
    flow_output_note(a, r, line_file != NULL, g);
}

/* 그림의 연결 순서를 한 줄씩 적는다. */
static void flow_steps(Doc *d, const Analysis *a)
{
    const char *cat_file = flow_cat_file(a);
    int line_count = flow_line_count_file(a) != NULL;
    int n = a->nsegs, k = 1;
    const Segment *first = &a->segs[0], *last = &a->segs[n - 1];
    if (a->has_in_redir)
        doc_add_ind(d, ST_NORMAL, 2, "%d. %s -> %s: 파일 내용이 표준 입력(0번)으로 들어갑니다.",
                    k++, a->in_target, first->display);
    else if (cat_file)
        doc_add_ind(d, ST_NORMAL, 2, "%d. %s -> %s: 파일 내용을 읽습니다.", k++, cat_file, first->name);
    for (int s = 0; s + 1 < n; s++)
        doc_add_ind(d, ST_NORMAL, 2, "%d. %s -> 파이프 -> %s: %s", k++, a->segs[s].name,
                    a->segs[s + 1].display,
                    line_count ? "파일 내용이 전달됩니다." : "앞 명령의 출력이 전달됩니다.");
    if (a->has_out_redir)
        doc_add_ind(d, ST_NORMAL, 2, "%d. %s -> 파일 %s: %s", k++, last->display, a->out_target,
                    a->out_append ? "출력을 파일 끝에 덧붙입니다." : "기존 내용을 지우고 출력을 씁니다.");
    else if (line_count)
        doc_add_ind(d, ST_NORMAL, 2, "%d. %s -> 화면: 받은 데이터의 줄바꿈 수를 출력합니다.", k++, last->display);
    else
        doc_add_ind(d, ST_NORMAL, 2, "%d. %s -> 화면: 최종 출력이 화면에 표시됩니다.", k++, last->display);
}

/* 데이터 예시와 EOF. 파일 내용은 cat 파일 | wc -l 에서만 보여 준다. */
static void flow_data_and_eof(Doc *d, const Analysis *a, const FlowDiagram *g)
{
    if (!a->can_run || a->nsegs != 2)
        return;
    const char *file = flow_line_count_file(a);
    if (file) {
        const FilePeek *pk = &g->peek;
        doc_blank(d);
        doc_add(d, ST_LABEL, "전달되는 데이터: %s -> cat -> 파이프 -> wc -l", file);
        if (g->peek_rc == -1) {
            doc_add_ind(d, ST_DIM, 2, "표시 시점에 %s을(를) 열 수 없어 내용 예시를 보여 주지 않습니다.", file);
        } else if (g->peek_rc == -2) {
            doc_add_ind(d, ST_DIM, 2, "%s은(는) 일반 파일이 아니어서 내용 예시를 보여 주지 않습니다.", file);
        } else if (g->peek_rc == 0) {
            if (g->srcbox_peek) {
                doc_add_ind(d, ST_DIM, 2, "파일 상자의 내용은 표시 시점에 읽은 %s의 앞부분입니다. "
                                          "실행 중 파이프를 지난 데이터를 기록한 값은 아닙니다.", file);
            } else {
                doc_add_ind(d, ST_DIM, 2, "표시 시점에 읽은 %s의 앞부분입니다. "
                                          "실행 중 파이프를 지난 데이터를 기록한 값은 아닙니다.", file);
                if (pk->nlines == 0)
                    doc_add_ind(d, ST_CODE, 4, "(빈 파일: 보낼 내용이 없습니다)");
                for (int k = 0; k < pk->nlines; k++)
                    doc_add_ind(d, ST_CODE, 4, "%s%s", pk->line[k], pk->has_nl[k] ? "\\n" : "");
                if (pk->more)
                    doc_add_ind(d, ST_CODE, 4, "... (뒤 내용 생략)");
            }
            doc_add_ind(d, ST_NORMAL, 2, "\\n = 줄바꿈 문자입니다. wc -l은 받은 데이터에서 \\n의 개수를 셉니다.");
            if (!pk->more && pk->nlines > 0 && !pk->has_nl[pk->nlines - 1])
                doc_add_ind(d, ST_NORMAL, 2, "마지막 줄 끝에는 \\n이 없어서 그 줄은 개수에 들어가지 않습니다.");
            if (pk->whole)
                doc_add_ind(d, ST_DIM, 2, "표시 시점의 이 파일에는 \\n이 %ld개 있습니다.", pk->newlines);
            if (pk->esc_cr || pk->esc_tab || pk->esc_bs)
                doc_add_ind(d, ST_DIM, 2, "%s%s%s기호로 바꿔 표시했습니다. 줄바꿈 수에는 \\n만 셉니다.",
                            pk->esc_cr ? "\\r = 줄 맨 앞으로(CR), " : "",
                            pk->esc_tab ? "\\t = 탭, " : "",
                            pk->esc_bs ? "\\\\ = 역슬래시 문자를 " : "문자를 ");
        }
    }

    doc_blank(d);
    doc_add(d, ST_LABEL, "동시 실행과 EOF");
    if (file) {
        doc_add_ind(d, ST_NORMAL, 2, "cat과 wc는 동시에 실행됩니다. wc는 파이프에 들어온 데이터부터 읽습니다.");
        doc_add_ind(d, ST_NORMAL, 2, "cat이 전송을 마치고 파이프의 쓰기 끝이 모두 닫히면, "
                                     "wc가 남은 데이터를 읽은 뒤 EOF를 확인하고 결과를 출력합니다.");
    } else {
        doc_add_ind(d, ST_NORMAL, 2, "두 명령은 동시에 실행됩니다. 뒤 명령(%s)은 파이프에 들어온 데이터부터 읽습니다.",
                    a->segs[1].name);
        doc_add_ind(d, ST_NORMAL, 2, "앞 명령(%s)이 출력을 마치고 파이프의 쓰기 끝이 모두 닫히면, "
                                     "뒤 명령은 남은 데이터를 읽은 뒤 EOF를 확인합니다.", a->segs[0].name);
    }
}

/* 그림을 그릴 수 있는 명령인가. 아니면 안내를 쓰고 0을 돌려준다. */
static int flow_drawable(Doc *d, const Analysis *a)
{
    if (!a || a->fatal || a->nsegs == 0 || a->segs[0].nwords == 0) {
        doc_add(d, ST_NORMAL, "먼저 [3 구성/실행]에서 명령을 확인하세요.");
        doc_add(d, ST_DIM, "예: cat input.txt | wc -l");
        return 0;
    }
    for (int i = 0; i < a->nsegs; i++)
        if (a->segs[i].op_after != TK_NONE && a->segs[i].op_after != TK_PIPE) {
            doc_add(d, ST_LABEL, "입력한 명령: %s", a->input);
            doc_add(d, ST_WARN, "파이프가 아닌 연결(; && || & 등)은 그림으로 표시하지 않습니다.");
            return 0;
        }
    return 1;
}

static void flow_bad_redirs(Doc *d, const Analysis *a)
{
    for (int s = 0; s < a->nsegs; s++) {
        const Segment *S = &a->segs[s];
        for (int k = 0; k < S->nredirs; k++) {
            const Redir *rd = &S->redirs[k];
            int drawn = (rd->op == TK_REDIR_IN)
                            ? (s == 0 && a->has_in_redir && strcmp(rd->target, a->in_target) == 0)
                            : (s == a->nsegs - 1 && a->has_out_redir &&
                               strcmp(rd->target, a->out_target) == 0);
            if (!drawn)
                doc_add_ind(d, ST_WARN, 2, "%s %s (%s): 이 위치의 리다이렉션은 실행하지 않습니다.",
                            rd->op == TK_REDIR_IN ? "<" : (rd->op == TK_REDIR_APPEND ? ">>" : ">"),
                            rd->target, S->name);
        }
    }
}

void view_tui_flow(Doc *d, const Analysis *a, const RunResult *r, int width)
{
    doc_clear(d);
    doc_add(d, ST_TITLE, "데이터는 어디로 이동할까요?");
    doc_blank(d);
    if (!flow_drawable(d, a))
        return;
    doc_add(d, ST_LABEL, "입력한 명령: %s", a->input);
    if (!a->can_run)
        doc_add(d, ST_WARN, "이 명령은 실행할 수 없습니다. 아래 그림은 구성 설명입니다.");

    static FlowDiagram g;   /* 상자 글자 버퍼가 커서 스택 대신 정적 영역을 쓴다 */
    flow_build(&g, a, r, 0);
    flow_render(d, &g, width);
    flow_bad_redirs(d, a);
    doc_blank(d);
    flow_steps(d, a);
    flow_data_and_eof(d, a, &g);
    doc_blank(d);
    doc_add(d, ST_DIM, "그림은 입력한 명령의 연결 구성입니다. 실제 출력은 이번 실행 기록에서 가져옵니다.");
    doc_add(d, ST_DIM, "fork(), execvp(), dup2()와 명령별 종료 상태, PID, fd는 [자세히 읽기]에서 볼 수 있습니다.");
}

/* PID와 fd 번호는 그림 아래 보조 정보로만 보여 준다. */
static void flow_record_extra(Doc *d, const Analysis *a, const RunResult *r)
{
    doc_blank(d);
    if (!r) {
        doc_add(d, ST_DIM, "%s", a->can_run
                ? "[실행 기록] 아직 이 명령을 실행하지 않았습니다. [3] 화면에서 실행하면 종료 상태, PID, fd가 나옵니다."
                : "[실행 기록] 실행할 수 없는 명령이라 실행 기록이 없습니다.");
        return;
    }
    doc_add(d, ST_REAL, "[실행 기록] 보조 정보 (EasySeqRun이 이번 실행에서 받은 값)");
    if (r->setup_failed)
        doc_add_ind(d, ST_BAD, 2, "실행을 준비하지 못했습니다: %s", r->setup_error);
    if (r->timed_out)
        doc_add_ind(d, ST_WARN, 2, "시간 제한(%d초)을 넘겨 실행을 중단했습니다.", r->timeout_sec);
    for (int i = 0; i < r->ncmds; i++) {
        const ProcRecord *p = &r->proc[i];
        if (p->exec_check == EXEC_FAILED)
            doc_add_ind(d, ST_WARN, 2, "%s: %s 단계에서 실패 (%s)", a->segs[i].name,
                        fail_stage_name(p->fail_stage), strerror(p->fail_errno));
        else if (p->reaped && p->signaled)
            doc_add_ind(d, ST_WARN, 2, "%s: 시그널 %d(%s)로 종료%s", a->segs[i].name, p->signo,
                        signal_name_ko(p->signo), p->killed_by_esr ? " (EasySeqRun이 보냄)" : "");
    }
    for (int i = 0; i < r->ncmds; i++) {
        if (r->proc[i].pid > 0)
            doc_add_ind(d, ST_DIM, 2, "%s PID: %d (fork() 반환값)", a->segs[i].name, (int)r->proc[i].pid);
        else
            doc_add_ind(d, ST_DIM, 2, "%s PID: 없음 (자식을 만들지 못함)", a->segs[i].name);
    }
    if (r->fd_link[0] >= 0)
        doc_add_ind(d, ST_DIM, 2, "명령 연결 파이프: 읽기 끝 fd %d / 쓰기 끝 fd %d (부모가 pipe()로 받은 번호)",
                    r->fd_link[0], r->fd_link[1]);
}

void view_tui_flow_detail(Doc *d, const Analysis *a, const RunResult *r, int width)
{
    doc_clear(d);
    doc_add(d, ST_TITLE, "데이터는 어디로 이동할까요?");
    doc_blank(d);
    if (!flow_drawable(d, a))
        return;
    doc_add(d, ST_LABEL, "입력한 명령: %s", a->input);
    if (!a->can_run)
        doc_add(d, ST_WARN, "이 명령은 실행할 수 없어 자식을 만들지 않습니다. 아래 그림은 구성 설명입니다.");

    static FlowDiagram g;
    flow_build(&g, a, r, 1);
    flow_render(d, &g, width);
    flow_bad_redirs(d, a);
    if (a->can_run) {
        doc_blank(d);
        doc_add_ind(d, ST_NORMAL, 2, "%s dup2()로 0번(표준 입력), 1번(표준 출력)을 연결한 뒤 "
                                     "execvp()로 명령을 실행합니다.", a->nsegs == 2 ? "각 자식은" : "자식은");
        if (!a->has_in_redir)
            doc_add_ind(d, ST_DIM, 2, "%s의 0번에는 빈 입력(/dev/null)이 연결됩니다.", a->segs[0].name);
    }
    flow_data_and_eof(d, a, &g);
    flow_record_extra(d, a, r);
}

void view_tui_help(Doc *d, const CommandDB *db)
{
    doc_clear(d);
    doc_add(d, ST_TITLE, "도움말");
    doc_add(d, ST_NORMAL, "마우스로 버튼을 누르거나 키보드 단축키를 사용하세요.");
    doc_blank(d);
    doc_add(d, ST_LABEL, "마우스");
    doc_add_bullet(d, ST_NORMAL, 2, "탭 클릭: 화면 이동 / 입력창 클릭: 입력 재개");
    doc_add_bullet(d, ST_NORMAL, 2, "검색 결과 클릭: 선택 / 더블클릭: 설명 읽기");
    doc_add_bullet(d, ST_NORMAL, 2, "명령 목록: 전체 명령 보기 / 옵션 선택: 체크 후 값과 인자 수정");
    doc_add_bullet(d, ST_NORMAL, 2, "휠: 본문 스크롤 / 파일 변경은 확인 창에서 결정");
    doc_blank(d);
    doc_add(d, ST_LABEL, "키보드");
    doc_add_bullet(d, ST_NORMAL, 2, "Tab: 다음 화면 / Esc: 입력 끝 또는 찾기로");
    doc_add_bullet(d, ST_NORMAL, 2, "Enter: 검색, 명령 확인, 실행 / r: 명령 가져오기");
    doc_add_bullet(d, ST_NORMAL, 2, "F2: 명령 목록 / 설명에서 F3: 옵션 선택");
    doc_add_bullet(d, ST_NORMAL, 2, "옵션 창: Space 선택, v 값 수정, Tab 인자 수정, F10 명령 확인");
    doc_add_bullet(d, ST_NORMAL, 2, "방향키: 선택 또는 스크롤 / PgUp, PgDn: 한 페이지 이동");
    doc_add_bullet(d, ST_NORMAL, 2, "o: 자세히 읽기 / d: 연결 원리 상세 / n, p: 다른 명령 설명");
    doc_add_bullet(d, ST_NORMAL, 2, "Ctrl+U: 입력 지우기 / ?: 도움말 / q: 종료");
    doc_blank(d);
    list_registered_keywords(d, db);
    doc_blank(d);
    doc_add(d, ST_LABEL, "실행할 수 있는 범위");
    doc_add_bullet(d, ST_NORMAL, 2, "단일 명령 또는 파이프 1개 / <, >, >> 파일 연결");
    doc_add_bullet(d, ST_NORMAL, 2, "따옴표, 와일드카드 *, 변수 $, ;, && 등은 지원하지 않습니다.");
    doc_add_bullet(d, ST_NORMAL, 2, "명령 실행 중 키보드 입력을 넘기지 않습니다. 파일을 지정하세요.");
    doc_add_bullet(d, ST_NORMAL, 2, "파일 변경은 되돌릴 수 없습니다. 연습 파일을 사용하세요.");
    doc_blank(d);
    doc_add(d, ST_DIM, "마우스로 터미널 텍스트를 선택하려면 Shift를 누른 채 드래그해 보세요.");
    doc_add(d, ST_DIM, "실제 한글 입력 전환은 Ubuntu의 입력기 설정을 따릅니다.");
}
