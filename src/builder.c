#include "builder.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

static int append_word(char *out, size_t size, const char *word)
{
    size_t len = strlen(out), n = strlen(word);
    if (len + n + (len ? 1 : 0) >= size) return -1;
    if (len) out[len++] = ' ';
    memcpy(out + len, word, n + 1);
    return 0;
}

static int option_index(const CommandInfo *cmd, const char *name)
{
    for (int i = 0; i < cmd->nopts; i++) if (strcmp(cmd->opts[i].name, name) == 0) return i;
    return -1;
}

void builder_select(CommandBuilder *b, int index, int on)
{
    if (index < 0 || index >= b->cmd->nopts) return;
    if (on && !b->on[index]) b->order[b->norder++] = index;
    if (!on && b->on[index]) {
        for (int i = 0; i < b->norder; i++) if (b->order[i] == index) {
            memmove(&b->order[i], &b->order[i + 1], (size_t)(b->norder - i - 1) * sizeof b->order[0]);
            b->norder--; break;
        }
    }
    b->on[index] = on != 0;
}

int builder_init(CommandBuilder *b, const CommandInfo *cmd, const char *base)
{
    memset(b, 0, sizeof *b);
    b->cmd = cmd;
    char copy[MAX_INPUT_BYTES + 1];
    if (strlen(base) > MAX_INPUT_BYTES) return -1;
    strcpy(copy, base);
    char *save, *token = strtok_r(copy, " \t", &save);
    if (!token || strcmp(token, cmd->name)) return -1;
    int operand_seen = 0;
    while ((token = strtok_r(NULL, " \t", &save))) {
        if (!strcmp(cmd->name, "echo") && operand_seen) {
            if (append_word(b->args, sizeof b->args, token) < 0) return -1;
            continue;
        }
        int idx = option_index(cmd, token);
        if (cmd->numeric_opt && token[0] == '-' && token[1] &&
            strspn(token + 1, "0123456789") == strlen(token + 1)) {
            idx = option_index(cmd, "-n");
            if (idx < 0) return -1;
            builder_select(b, idx, 0);
            builder_select(b, idx, 1);
            snprintf(b->values[idx], sizeof b->values[idx], "%s", token + 1);
        } else if (idx >= 0) {
            if (!strcmp(cmd->name, "cut") && b->on[idx]) return -1;
            builder_select(b, idx, 0);
            builder_select(b, idx, 1);
            if (cmd->opts[idx].value_name) {
                char *value = strtok_r(NULL, " \t", &save);
                if (!value) return -1;
                snprintf(b->values[idx], sizeof b->values[idx], "%s", value);
            }
        } else if (token[0] == '-' && token[1] && token[1] != '-') {
            /* Registered short-option clusters and attached values. */
            for (int k = 1; token[k]; k++) {
                char flag[3] = {'-', token[k], 0};
                idx = option_index(cmd, flag);
                if (idx < 0) return -1;
                if (!strcmp(cmd->name, "cut") && b->on[idx]) return -1;
                builder_select(b, idx, 0);
                builder_select(b, idx, 1);
                if (cmd->opts[idx].value_name) {
                    char *value = token[k + 1] ? token + k + 1 : strtok_r(NULL, " \t", &save);
                    if (!value) return -1;
                    snprintf(b->values[idx], sizeof b->values[idx], "%s", value);
                    break;
                }
            }
        } else {
            if (append_word(b->args, sizeof b->args, token) < 0) return -1;
            operand_seen = 1;
        }
    }
    return 0;
}

static int safe_text(const char *s, int allow_spaces)
{
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p < 32 || *p == 127 || (!allow_spaces && isspace(*p))) return 0;
        if (strchr("|&;<>$`\\\"'()*?[]{}", *p)) return 0;
    }
    return 1;
}

int builder_build(const CommandBuilder *b, char *out, size_t size, char *err, size_t errsize)
{
    if (!size) { snprintf(err, errsize, "명령 버퍼가 없습니다."); return -1; }
    out[0] = 0;
    if (!safe_text(b->args, 1)) {
        snprintf(err, errsize, "인자에 연결 기호나 지원하지 않는 문자가 있습니다."); return -1;
    }
    if (append_word(out, size, b->cmd->name) < 0) goto too_long;
    int words = 1;
    for (int pos = 0; pos < b->norder; pos++) {
        int i = b->order[pos];
        if (!b->on[i]) continue;
        words++;
        if (append_word(out, size, b->cmd->opts[i].name) < 0) goto too_long;
        if (b->cmd->opts[i].value_name) {
            const char *v = b->values[i];
            if (!*v || !safe_text(v, 0)) {
                snprintf(err, errsize, "%s 값은 공백 없는 한 단어로 입력하세요.", b->cmd->opts[i].name); return -1;
            }
            if (!strcmp(b->cmd->name, "head") || !strcmp(b->cmd->name, "tail")) {
                const char *number = (*v == '+' || *v == '-') ? v + 1 : v;
                const char *end = number;
                while (isdigit((unsigned char)*end)) end++;
                int suffix_ok = !*end || (strchr("bBkKmMgGtTpPeEzZyYrRqQ", *end) &&
                    (!end[1] || !strcmp(end + 1, "B") || !strcmp(end + 1, "iB")));
                if (end == number || !suffix_ok) {
                    snprintf(err, errsize, "%s 값은 숫자로 시작해야 합니다. 예: 2, +2, -2", b->cmd->opts[i].name);
                    return -1;
                }
            }
            words++;
            if (append_word(out, size, v) < 0) goto too_long;
        }
    }
    int in_word = 0;
    for (const unsigned char *p = (const unsigned char *)b->args; *p; p++) {
        if (isspace(*p)) in_word = 0;
        else if (!in_word) { words++; in_word = 1; }
    }
    if (words > MAX_WORDS_PER_CMD) { snprintf(err, errsize, "명령 단어는 %d개까지입니다.", MAX_WORDS_PER_CMD); return -1; }
    if (*b->args && append_word(out, size, b->args) < 0) goto too_long;
    if (strlen(out) > MAX_INPUT_BYTES) goto too_long;
    err[0] = 0;
    return 0;
too_long:
    snprintf(err, errsize, "명령은 %d바이트까지입니다.", MAX_INPUT_BYTES);
    return -1;
}
