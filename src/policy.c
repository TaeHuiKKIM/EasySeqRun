/*
 * policy.c - 실행 허용 목록 읽기와 판정
 */
#include "policy.h"
#include "util.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 화면 전체를 쓰거나 키 입력을 기다리는 대화형 프로그램.
 * ESR은 자식의 표준 입출력을 파이프와 /dev/null로 바꾸기 때문에
 * 이런 프로그램은 제대로 동작할 수 없다. */
static const char *const INTERACTIVE[] = {
    "vim", "vi", "nano", "emacs", "less", "more", "top", "htop",
    "man", "watch", NULL
};

/* 허용 목록 파일에 적혀 있어도 실행하지 않는 명령.
 *  - 삭제/권한 변경: 확인 창만으로는 위험을 막기 어렵다 (기획안: rm 제외)
 *  - 다른 프로그램을 실행할 수 있는 명령: 허용 목록을 우회할 수 있다
 *    (예: find -exec, xargs, env, sh -c) */
static const struct { const char *name; const char *why; } BLOCKED[] = {
    { "rm",     "삭제 명령은 실행 목록에서 뺐습니다 (기획안)" },
    { "rmdir",  "삭제 명령은 실행 목록에서 뺐습니다 (기획안)" },
    { "shred",  "파일을 지우는 명령입니다" },
    { "dd",     "장치나 파일을 덮어쓸 수 있는 명령입니다" },
    { "chmod",  "권한을 바꾸는 명령입니다" },
    { "chown",  "소유자를 바꾸는 명령입니다" },
    { "sudo",   "관리자 권한으로 실행하는 명령입니다" },
    { "su",     "다른 사용자로 바꾸는 명령입니다" },
    { "sh",     "셸은 문자열을 해석해 다른 명령을 실행할 수 있습니다" },
    { "bash",   "셸은 문자열을 해석해 다른 명령을 실행할 수 있습니다" },
    { "dash",   "셸은 문자열을 해석해 다른 명령을 실행할 수 있습니다" },
    { "zsh",    "셸은 문자열을 해석해 다른 명령을 실행할 수 있습니다" },
    { "find",   "find -exec 로 다른 명령을 실행할 수 있어 허용 목록을 우회합니다" },
    { "xargs",  "다른 명령을 실행할 수 있어 허용 목록을 우회합니다" },
    { "env",    "다른 명령을 실행할 수 있어 허용 목록을 우회합니다" },
    { "nohup",  "다른 명령을 실행할 수 있어 허용 목록을 우회합니다" },
    { "nice",   "다른 명령을 실행할 수 있어 허용 목록을 우회합니다" },
    { "timeout","다른 명령을 실행할 수 있어 허용 목록을 우회합니다" },
    { "kill",   "다른 프로세스에 시그널을 보내는 명령입니다" },
    { NULL, NULL }
};

static int in_list(const char *const *list, const char *name)
{
    for (int i = 0; list[i]; i++)
        if (strcmp(list[i], name) == 0)
            return 1;
    return 0;
}

static const char *blocked_reason(const char *name)
{
    for (int i = 0; BLOCKED[i].name; i++)
        if (strcmp(BLOCKED[i].name, name) == 0)
            return BLOCKED[i].why;
    return NULL;
}

int policy_load(AllowList *al, const char *path, char *err, size_t errlen)
{
    memset(al, 0, sizeof *al);
    char *text = NULL;
    if (read_whole_file(path, &text, NULL, err, errlen) != 0)
        return -1;

    int lineno = 0;
    char *next = text;
    while (next && *next) {
        char *raw = next;
        char *nl = strchr(raw, '\n');
        if (nl) {
            *nl = '\0';
            next = nl + 1;
        } else {
            next = NULL;
        }
        lineno++;
        char *line = trim_in_place(raw);
        if (*line == '\0' || *line == '#')
            continue;

        /* 이름, 종류, (나머지는 설명) */
        char *name = line;
        char *p = name;
        while (*p && !isspace((unsigned char)*p))
            p++;
        if (*p)
            *p++ = '\0';
        char *kind = trim_in_place(p);
        char *note = kind;
        while (*note && !isspace((unsigned char)*note))
            note++;
        if (*note)
            *note++ = '\0';
        note = trim_in_place(note);

        if (strlen(name) >= MAX_ALLOW_NAME || strchr(name, '/')) {
            snprintf(err, errlen, "%s:%d: 명령 이름이 너무 길거나 경로가 들어 있습니다", path, lineno);
            free(text);
            return -1;
        }
        RunKind rk;
        if (strcmp(kind, "safe") == 0)
            rk = RUN_SAFE;
        else if (strcmp(kind, "confirm") == 0)
            rk = RUN_CONFIRM;
        else {
            snprintf(err, errlen, "%s:%d: 종류는 safe 또는 confirm 이어야 합니다", path, lineno);
            free(text);
            return -1;
        }
        if (blocked_reason(name) || in_list(INTERACTIVE, name)) {
            /* 목록에 적혀 있어도 코드에서 막은 명령은 무시하고 기록만 한다 */
            size_t used = strlen(al->ignored);
            snprintf(al->ignored + used, sizeof al->ignored - used, "%s%s",
                     used ? ", " : "", name);
            continue;
        }
        if (al->n >= MAX_ALLOW) {
            snprintf(err, errlen, "%s:%d: 허용 목록은 최대 %d개입니다", path, lineno, MAX_ALLOW);
            free(text);
            return -1;
        }
        AllowEntry *e = &al->entries[al->n++];
        copy_str(e->name, sizeof e->name, name);
        e->kind = rk;
        copy_str(e->note, sizeof e->note, note);
    }
    free(text);
    return 0;
}

PolicyVerdict policy_check(const AllowList *al, const char *name,
                           const AllowEntry **entry_out, const char **reason_out)
{
    *entry_out = NULL;
    *reason_out = NULL;
    if (strchr(name, '/')) {
        *reason_out = "경로(/)로 지정한 명령은 실행하지 않습니다. 명령 이름만 입력하세요.";
        return POL_HAS_PATH;
    }
    if (in_list(INTERACTIVE, name)) {
        *reason_out = "대화형 프로그램은 ESR 안에서 실행할 수 없습니다. 터미널에서 직접 실행하세요.";
        return POL_INTERACTIVE;
    }
    const char *why = blocked_reason(name);
    if (why) {
        *reason_out = why;
        return POL_BLOCKED;
    }
    for (int i = 0; i < al->n; i++) {
        if (strcmp(al->entries[i].name, name) == 0) {
            *entry_out = &al->entries[i];
            return POL_ALLOWED;
        }
    }
    *reason_out = "실행 허용 목록에 없는 명령입니다.";
    return POL_NOT_LISTED;
}
