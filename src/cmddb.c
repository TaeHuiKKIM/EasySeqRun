/*
 * cmddb.c - 명령어 설명 데이터 읽기와 검색
 *
 * 데이터 형식은 data/commands.txt 맨 위의 주석과 README를 참고.
 * 데이터는 우리가 직접 쓰는 파일이므로, 형식이 틀리면 조용히 넘어가지 않고
 * "파일:줄 번호: 이유"를 알려 주고 프로그램을 시작하지 않는다.
 */
#include "cmddb.h"
#include "common.h"
#include "util.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef enum { BLOCK_NONE, BLOCK_COMMAND, BLOCK_KEYWORD } BlockType;

/* 내부에서 쓰는 "아직 이름만 아는" 키워드 결과 명령 */
typedef struct {
    int kw, res;
    int line;
    char *name;
} PendingRef;

#define MAX_PENDING (MAX_KEYWORDS * MAX_RESULTS)

/* value를 '|'로 최대 maxf 칸까지 나눈다. 마지막 칸은 나머지 전체(| 포함).
 * 각 칸의 앞뒤 공백은 잘라 낸다. 나눈 칸 수를 돌려준다. */
static int split_fields(char *value, char **fields, int maxf)
{
    int n = 0;
    char *p = value;
    while (n < maxf - 1) {
        char *bar = strchr(p, '|');
        if (!bar)
            break;
        *bar = '\0';
        fields[n++] = trim_in_place(p);
        p = bar + 1;
    }
    fields[n++] = trim_in_place(p);
    return n;
}

static int valid_option_name(const char *s)
{
    if (s[0] != '-')
        return 0;
    if (s[1] == '-') { /* 긴 옵션 --word */
        if (!isalnum((unsigned char)s[2]))
            return 0;
        for (const char *q = s + 2; *q; q++)
            if (!isalnum((unsigned char)*q) && *q != '-')
                return 0;
        return 1;
    }
    /* 짧은 옵션은 정확히 한 글자 */
    return isalnum((unsigned char)s[1]) && s[2] == '\0';
}

/* 검색어 정규화: 공백 제거 + 영문 소문자. 한글은 그대로 둔다. */
static void normalize(const char *in, char *out, size_t outsize)
{
    size_t o = 0;
    for (const char *p = in; *p && o + 1 < outsize; p++) {
        unsigned char c = (unsigned char)*p;
        if (isspace(c))
            continue;
        out[o++] = (char)tolower(c); /* tolower는 ASCII만 바꾼다 */
    }
    out[o] = '\0';
}

#define ERR(...) do { \
        char _m[256]; snprintf(_m, sizeof _m, __VA_ARGS__); \
        snprintf(err, errlen, "%s:%d: %s", path, lineno, _m); \
        goto fail; } while (0)

int cmddb_load(CommandDB *db, const char *path, char *err, size_t errlen)
{
    memset(db, 0, sizeof *db);
    char *text = NULL;
    if (read_whole_file(path, &text, NULL, err, errlen) != 0)
        return -1;

    static PendingRef pending[MAX_PENDING];
    int npending = 0;
    BlockType block = BLOCK_NONE;
    CommandInfo *cmd = NULL;
    KeywordEntry *kw = NULL;
    int lineno = 0;

    char *next = text;
    while (next && *next) {
        /* 한 줄씩 잘라 낸다. 다음 줄의 시작을 먼저 정해 두므로
         * 아래에서 continue 해도 다음 줄로 넘어간다. */
        char *raw = next;
        char *nl = strchr(raw, '\n');
        if (nl) {
            *nl = '\0';
            next = nl + 1;
        } else {
            next = NULL;
        }
        lineno++;

        char *cr = strchr(raw, '\r');
        if (cr)
            *cr = '\0';
        char *line = trim_in_place(raw);
        if (*line == '\0' || *line == '#')
            continue;

        if (!utf8_is_valid(line, strlen(line)))
            ERR("UTF-8이 아닌 글자가 있습니다");

        /* ---- 새 블록 시작 ---- */
        if (*line == '[') {
            size_t n = strlen(line);
            if (line[n - 1] != ']')
                ERR("']'로 끝나야 합니다");
            line[n - 1] = '\0';
            char *inside = trim_in_place(line + 1);
            if (strncmp(inside, "command ", 8) == 0) {
                char *name = trim_in_place(inside + 8);
                if (!*name || strchr(name, ' '))
                    ERR("명령어 이름이 비었거나 공백이 있습니다");
                if (cmddb_find_command(db, name))
                    ERR("명령어 %s 가 두 번 등록되었습니다", name);
                if (db->ncmds >= MAX_COMMANDS)
                    ERR("명령어는 최대 %d개까지 등록할 수 있습니다", MAX_COMMANDS);
                cmd = &db->cmds[db->ncmds++];
                cmd->name = xstrdup(name);
                block = BLOCK_COMMAND;
            } else if (strncmp(inside, "keyword ", 8) == 0) {
                char *word = trim_in_place(inside + 8);
                if (!*word)
                    ERR("키워드가 비었습니다");
                if (db->nkws >= MAX_KEYWORDS)
                    ERR("키워드는 최대 %d개까지 등록할 수 있습니다", MAX_KEYWORDS);
                kw = &db->kws[db->nkws++];
                kw->word = xstrdup(word);
                block = BLOCK_KEYWORD;
            } else {
                ERR("[command 이름] 또는 [keyword 검색어] 형식이어야 합니다");
            }
            continue;
        }

        /* ---- 키 = 값 ---- */
        char *eq = strchr(line, '=');
        if (!eq)
            ERR("'키 = 값' 형식이 아닙니다");
        *eq = '\0';
        char *key = trim_in_place(line);
        char *value = trim_in_place(eq + 1);
        if (!*value)
            ERR("%s 의 값이 비었습니다", key);

        if (block == BLOCK_NONE)
            ERR("블록([command ...] 또는 [keyword ...]) 밖에 있는 줄입니다");

        if (block == BLOCK_COMMAND) {
            char *f[4];
            if (strcmp(key, "summary") == 0) {
                cmd->summary = xstrdup(value);
            } else if (strcmp(key, "usage") == 0) {
                cmd->usage = xstrdup(value);
            } else if (strcmp(key, "detail") == 0) {
                if (cmd->ndetails >= MAX_DETAILS) ERR("detail이 너무 많습니다");
                cmd->details[cmd->ndetails++] = xstrdup(value);
            } else if (strcmp(key, "reads_stdin") == 0) {
                if (strcmp(value, "yes") == 0) cmd->reads_stdin = 1;
                else if (strcmp(value, "no") == 0) cmd->reads_stdin = 0;
                else ERR("reads_stdin 은 yes 또는 no 입니다");
            } else if (strcmp(key, "arg_first") == 0 || strcmp(key, "arg_last") == 0 ||
                       strcmp(key, "arg_other") == 0) {
                if (split_fields(value, f, 2) != 2) ERR("%s = 이름 | 설명 형식이어야 합니다", key);
                ArgRole *r = (key[4] == 'f') ? &cmd->arg_first
                           : (key[4] == 'l') ? &cmd->arg_last : &cmd->arg_other;
                r->label = xstrdup(f[0]);
                r->desc = xstrdup(f[1]);
            } else if (strcmp(key, "opt") == 0 || strcmp(key, "optarg") == 0) {
                int want = (key[3] == 'a') ? 3 : 2;
                if (split_fields(value, f, want) != want)
                    ERR("%s 칸 수가 맞지 않습니다", key);
                if (!valid_option_name(f[0]))
                    ERR("옵션 이름 %s 가 올바르지 않습니다 (-x 또는 --word)", f[0]);
                if (cmddb_find_option(cmd, f[0]))
                    ERR("옵션 %s 가 두 번 등록되었습니다", f[0]);
                if (want == 3 && f[0][1] == '-')
                    ERR("값을 받는 긴 옵션은 이 초안에서 지원하지 않습니다");
                if (cmd->nopts >= MAX_OPTIONS) ERR("옵션이 너무 많습니다");
                OptionInfo *o = &cmd->opts[cmd->nopts++];
                o->name = xstrdup(f[0]);
                o->value_name = (want == 3) ? xstrdup(f[1]) : NULL;
                o->meaning = xstrdup(f[want - 1]);
            } else if (strcmp(key, "max_args") == 0) {
                if (split_fields(value, f, 2) != 2) ERR("max_args = 개수 | 이유 형식이어야 합니다");
                char *endp;
                long m = strtol(f[0], &endp, 10);
                if (*endp || m < 0 || m > MAX_WORDS_PER_CMD) ERR("max_args 개수가 올바르지 않습니다");
                cmd->has_max_args = 1;
                cmd->max_args = (int)m;
                cmd->max_args_why = xstrdup(f[1]);
            } else if (strcmp(key, "example.no_output") == 0) {
                if (strcmp(value, "yes") != 0) ERR("example.no_output 은 yes 만 쓸 수 있습니다");
                cmd->ex.no_output = 1;
                cmd->has_example = 1;
            } else if (strcmp(key, "numeric_opt") == 0) {
                cmd->numeric_opt = xstrdup(value);
            } else if (strcmp(key, "exitcode") == 0) {
                if (split_fields(value, f, 2) != 2) ERR("exitcode = 번호 | 뜻 형식이어야 합니다");
                if (cmd->nexits >= MAX_EXITCODES) ERR("exitcode가 너무 많습니다");
                char *endp;
                long code = strtol(f[0], &endp, 10);
                if (*endp || code < 0 || code > 255) ERR("종료 코드는 0~255 숫자입니다");
                cmd->exits[cmd->nexits].code = (int)code;
                cmd->exits[cmd->nexits].meaning = xstrdup(f[1]);
                cmd->nexits++;
            } else if (strcmp(key, "example.cmd") == 0) {
                cmd->ex.cmd = xstrdup(value);
                cmd->has_example = 1;
            } else if (strcmp(key, "example.file") == 0) {
                if (strchr(value, '/') || strcmp(value, ".") == 0 || strcmp(value, "..") == 0)
                    ERR("example.file 은 현재 디렉터리의 단순한 파일 이름이어야 합니다");
                cmd->ex.file = xstrdup(value);
            } else if (strcmp(key, "example.in") == 0) {
                if (cmd->ex.nin >= MAX_EXAMPLE_LINES) ERR("example.in 이 너무 많습니다");
                cmd->ex.in[cmd->ex.nin++] = xstrdup(value);
            } else if (strcmp(key, "example.out") == 0) {
                if (cmd->ex.nout >= MAX_EXAMPLE_LINES) ERR("example.out 이 너무 많습니다");
                cmd->ex.out[cmd->ex.nout++] = xstrdup(value);
            } else if (strcmp(key, "example.note") == 0) {
                if (cmd->ex.nnotes >= MAX_EXAMPLE_NOTES) ERR("example.note 가 너무 많습니다");
                cmd->ex.notes[cmd->ex.nnotes++] = xstrdup(value);
            } else {
                ERR("알 수 없는 키 %s", key);
            }
        } else { /* BLOCK_KEYWORD */
            char *f[4];
            if (strcmp(key, "alias") == 0) {
                if (kw->naliases >= MAX_ALIASES) ERR("alias가 너무 많습니다");
                kw->aliases[kw->naliases++] = xstrdup(value);
            } else if (strcmp(key, "note") == 0) {
                kw->note = xstrdup(value);
            } else if (strcmp(key, "result") == 0) {
                if (split_fields(value, f, 4) != 4)
                    ERR("result = 관계 | 명령 | 한 줄 설명 | 명령 줄 형식이어야 합니다");
                if (kw->nresults >= MAX_RESULTS) ERR("result가 너무 많습니다");
                KeywordResult *r = &kw->results[kw->nresults];
                if (strcmp(f[0], "직접") == 0) r->rel = REL_DIRECT;
                else if (strcmp(f[0], "함께") == 0) r->rel = REL_CONFUSABLE;
                else if (strcmp(f[0], "예") == 0) r->rel = REL_EXAMPLE;
                else ERR("관계는 직접, 함께, 예 중 하나입니다");
                r->short_desc = xstrdup(f[2]);
                r->cmdline = xstrdup(f[3]);
                r->cmd_index = -1;
                /* 명령 블록이 키워드보다 뒤에 있을 수 있으므로 이름은 나중에 확인 */
                pending[npending].kw = (int)(kw - db->kws);
                pending[npending].res = kw->nresults;
                pending[npending].line = lineno;
                pending[npending].name = xstrdup(f[1]);
                npending++;
                kw->nresults++;
            } else {
                ERR("알 수 없는 키 %s", key);
            }
        }
    }

    /* ---- 모두 읽은 뒤 확인 ---- */
    if (db->ncmds == 0)
        ERR("등록된 명령어가 없습니다. [command] 블록이 하나 이상 필요합니다");
    for (int i = 0; i < db->ncmds; i++) {
        CommandInfo *c = &db->cmds[i];
        lineno = 0;
        if (!c->summary || !c->usage)
            ERR("명령어 %s 에 summary 또는 usage가 없습니다", c->name);
        if (c->has_example && !c->ex.cmd)
            ERR("명령어 %s 의 예시에 example.cmd 가 없습니다", c->name);
        if (c->has_example && c->ex.nout == 0 && !c->ex.no_output)
            ERR("명령어 %s 의 예시에 example.out 이 없습니다 (출력이 없으면 example.no_output = yes)", c->name);
        if (c->ex.no_output && c->ex.nout > 0)
            ERR("명령어 %s 의 예시에 example.out 과 example.no_output 이 함께 있습니다", c->name);
        if (c->ex.file && c->ex.nin == 0)
            ERR("명령어 %s 의 example.file 내용(example.in)이 없습니다", c->name);
    }
    for (int i = 0; i < npending; i++) {
        int idx = cmddb_command_index(db, pending[i].name);
        lineno = pending[i].line;
        if (idx < 0)
            ERR("result가 가리키는 명령 %s 가 [command]로 등록되어 있지 않습니다",
                pending[i].name);
        db->kws[pending[i].kw].results[pending[i].res].cmd_index = idx;
    }
    for (int i = 0; i < npending; i++)
        free(pending[i].name);
    free(text);
    return 0;

fail:
    for (int i = 0; i < npending; i++)
        free(pending[i].name);
    free(text);
    cmddb_free(db);
    return -1;
}
#undef ERR

void cmddb_free(CommandDB *db)
{
    for (int i = 0; i < db->ncmds; i++) {
        CommandInfo *c = &db->cmds[i];
        free(c->name); free(c->summary); free(c->usage);
        for (int k = 0; k < c->ndetails; k++) free(c->details[k]);
        free(c->arg_first.label); free(c->arg_first.desc);
        free(c->arg_last.label);  free(c->arg_last.desc);
        free(c->arg_other.label); free(c->arg_other.desc);
        free(c->numeric_opt);
        free(c->max_args_why);
        for (int k = 0; k < c->nopts; k++) {
            free(c->opts[k].name); free(c->opts[k].value_name); free(c->opts[k].meaning);
        }
        for (int k = 0; k < c->nexits; k++) free(c->exits[k].meaning);
        free(c->ex.cmd); free(c->ex.file);
        for (int k = 0; k < c->ex.nin; k++) free(c->ex.in[k]);
        for (int k = 0; k < c->ex.nout; k++) free(c->ex.out[k]);
        for (int k = 0; k < c->ex.nnotes; k++) free(c->ex.notes[k]);
    }
    for (int i = 0; i < db->nkws; i++) {
        KeywordEntry *k = &db->kws[i];
        free(k->word); free(k->note);
        for (int a = 0; a < k->naliases; a++) free(k->aliases[a]);
        for (int r = 0; r < k->nresults; r++) {
            free(k->results[r].short_desc); free(k->results[r].cmdline);
        }
    }
    memset(db, 0, sizeof *db);
}

int cmddb_command_index(const CommandDB *db, const char *name)
{
    for (int i = 0; i < db->ncmds; i++)
        if (strcmp(db->cmds[i].name, name) == 0)
            return i;
    return -1;
}

const CommandInfo *cmddb_find_command(const CommandDB *db, const char *name)
{
    int i = cmddb_command_index(db, name);
    return i < 0 ? NULL : &db->cmds[i];
}

const OptionInfo *cmddb_find_option(const CommandInfo *cmd, const char *opt)
{
    for (int i = 0; i < cmd->nopts; i++)
        if (strcmp(cmd->opts[i].name, opt) == 0)
            return &cmd->opts[i];
    return NULL;
}

const char *cmddb_exit_meaning(const CommandInfo *cmd, int code)
{
    if (!cmd)
        return NULL;
    for (int i = 0; i < cmd->nexits; i++)
        if (cmd->exits[i].code == code)
            return cmd->exits[i].meaning;
    return NULL;
}

const char *relation_label(Relation rel)
{
    switch (rel) {
    case REL_DIRECT:     return "직접 관련";
    case REL_CONFUSABLE: return "함께 알아볼 명령";
    case REL_EXAMPLE:    return "함께 쓰는 예";
    }
    return "?";
}

static void search_add(SearchOutput *out, int index, const char *cmdline,
                       const char *summary, Relation rel, int name_match)
{
    for (int i = 0; i < out->nmatch; i++)
        if (strcmp(out->matches[i].cmdline, cmdline) == 0) return;
    if (out->nmatch < MAX_SEARCH_MATCHES)
        out->matches[out->nmatch++] = (SearchMatch){index, cmdline, summary, rel, name_match};
}

static int keyword_matches(const KeywordEntry *k, const char *query, int exact)
{
    char norm[128];
    for (int a = -1; a < k->naliases; a++) {
        normalize(a < 0 ? k->word : k->aliases[a], norm, sizeof norm);
        if (exact ? strcmp(norm, query) == 0 : strstr(norm, query) != NULL) return 1;
    }
    return 0;
}

int cmddb_search(const CommandDB *db, const char *query, SearchOutput *out)
{
    memset(out, 0, sizeof *out);
    normalize(query, out->query_norm, sizeof out->query_norm);
    if (!out->query_norm[0]) return 0;
    for (int pass = 0; pass < 2; pass++) {
        /* Exact keyword examples keep their established order. */
        if (pass == 0) {
            for (int i = 0; i < db->nkws; i++) {
                const KeywordEntry *k = &db->kws[i];
                if (!keyword_matches(k, out->query_norm, 1)) continue;
                if (!out->keyword) out->keyword = k;
                for (int r = 0; r < k->nresults; r++)
                    search_add(out, k->results[r].cmd_index, k->results[r].cmdline,
                               k->results[r].short_desc, k->results[r].rel, 0);
            }
        }
        for (int i = 0; i < db->ncmds; i++) {
            char norm[128];
            const CommandInfo *c = &db->cmds[i];
            normalize(c->name, norm, sizeof norm);
            int exact = strcmp(norm, out->query_norm) == 0;
            if (pass == 0 ? exact : (!exact && strstr(norm, out->query_norm))) {
                if (exact) out->command = c;
                search_add(out, i, c->name, c->summary, REL_DIRECT, 1);
            }
        }
        if (pass == 1) {
            for (int i = 0; i < db->nkws; i++) {
                const KeywordEntry *k = &db->kws[i];
                if (keyword_matches(k, out->query_norm, 1) || !keyword_matches(k, out->query_norm, 0)) continue;
                for (int r = 0; r < k->nresults; r++)
                    search_add(out, k->results[r].cmd_index, k->results[r].cmdline,
                               k->results[r].short_desc, k->results[r].rel, 0);
            }
        }
    }
    return out->nmatch > 0;
}


/* Both compatibility consonants (e.g. U+3142) and leading jamo (U+1107)
 * map to the same 19 positions used by precomposed Hangul syllables. */
static int leading_index(wchar_t ch)
{
    static const wchar_t compatibility[] = {
        0x3131, 0x3132, 0x3134, 0x3137, 0x3138, 0x3139, 0x3141,
        0x3142, 0x3143, 0x3145, 0x3146, 0x3147, 0x3148, 0x3149,
        0x314a, 0x314b, 0x314c, 0x314d, 0x314e
    };
    if (ch >= 0x1100 && ch <= 0x1112)
        return (int)(ch - 0x1100);
    for (int i = 0; i < 19; i++)
        if (ch == compatibility[i]) return i;
    return -1;
}

/* Write one ASCII byte per input character so prefix and substring matches
 * can be checked without breaking UTF-8 characters at byte boundaries. */
static int initials_key(const char *input, char out[MAX_INPUT_BYTES + 1],
                        int only_initials)
{
    mbstate_t state = {0};
    size_t left = strlen(input);
    size_t len = 0;
    while (left > 0) {
        wchar_t ch;
        size_t bytes = mbrtowc(&ch, input, left, &state);
        if (bytes == (size_t)-1 || bytes == (size_t)-2 || len == MAX_INPUT_BYTES)
            return 0;
        int initial = leading_index(ch);
        if (!only_initials && ch >= 0xac00 && ch <= 0xd7a3)
            initial = (int)(ch - 0xac00) / (21 * 28);
        if (initial < 0 && only_initials)
            return 0;
        out[len++] = initial < 0 ? '.' : (char)('a' + initial);
        input += bytes;
        left -= bytes;
    }
    out[len] = '\0';
    return len > 0;
}

enum { SUGGEST_NO_MATCH = 10 };

static int suggestion_rank(const char *text, const char *query,
                           const char *initials)
{
    char norm[MAX_INPUT_BYTES + 1], key[MAX_INPUT_BYTES + 1];
    normalize(text, norm, sizeof norm);
    if (!strcmp(norm, query)) return 0;
    if (!strncmp(norm, query, strlen(query))) return 1;
    if (strstr(norm, query)) return 2;
    if (*initials && initials_key(norm, key, 0)) {
        if (!strncmp(key, initials, strlen(initials))) return 3;
        if (strstr(key, initials)) return 4;
    }
    return SUGGEST_NO_MATCH;
}

static void suggestion_add(SearchSuggestion out[MAX_SEARCH_SUGGESTIONS],
                           int ranks[MAX_SEARCH_SUGGESTIONS], int *count,
                           const char *query, int cmd_index, int rank)
{
    char norm[MAX_INPUT_BYTES + 1];
    normalize(query, norm, sizeof norm);
    for (int i = 0; i < *count; i++) {
        char existing[MAX_INPUT_BYTES + 1];
        normalize(out[i].query, existing, sizeof existing);
        if (strcmp(norm, existing) != 0)
            continue;
        if (ranks[i] <= rank)
            return;
        /* Keep the better match only, then reinsert at its new rank. */
        for (int j = i; j + 1 < *count; j++) {
            out[j] = out[j + 1];
            ranks[j] = ranks[j + 1];
        }
        (*count)--;
        break;
    }

    int slot = 0;
    while (slot < *count && ranks[slot] <= rank)
        slot++;
    if (slot == MAX_SEARCH_SUGGESTIONS)
        return;
    if (*count < MAX_SEARCH_SUGGESTIONS)
        (*count)++;
    for (int i = *count - 1; i > slot; i--) {
        out[i] = out[i - 1];
        ranks[i] = ranks[i - 1];
    }
    out[slot] = (SearchSuggestion){query, cmd_index};
    ranks[slot] = rank;
}

int cmddb_suggest(const CommandDB *db, const char *query,
                  SearchSuggestion out[MAX_SEARCH_SUGGESTIONS])
{
    if (strlen(query) > MAX_INPUT_BYTES || !utf8_is_valid(query, strlen(query)))
        return 0;
    char norm[MAX_INPUT_BYTES + 1], initials[MAX_INPUT_BYTES + 1];
    normalize(query, norm, sizeof norm);
    if (!norm[0]) return 0;
    if (!initials_key(norm, initials, 1))
        initials[0] = '\0';

    int ranks[MAX_SEARCH_SUGGESTIONS];
    int count = 0;
    for (int i = 0; i < db->nkws; i++) {
        const KeywordEntry *k = &db->kws[i];
        int rank = 2 * suggestion_rank(k->word, norm, initials);
        for (int a = 0; a < k->naliases; a++) {
            int alias = 2 * suggestion_rank(k->aliases[a], norm, initials) + 1;
            if (alias < rank) rank = alias;
        }
        if (rank >= 2 * SUGGEST_NO_MATCH || k->nresults == 0)
            continue;
        int cmd_index = k->results[0].cmd_index;
        for (int r = 0; r < k->nresults; r++) {
            if (k->results[r].rel == REL_DIRECT) {
                cmd_index = k->results[r].cmd_index;
                break;
            }
        }
        suggestion_add(out, ranks, &count, k->word, cmd_index, rank);
    }
    for (int i = 0; i < db->ncmds; i++) {
        const char *name = db->cmds[i].name;
        int rank = suggestion_rank(name, norm, initials);
        if (rank < SUGGEST_NO_MATCH)
            suggestion_add(out, ranks, &count, name, i, 2 * rank);
    }
    return count;
}
