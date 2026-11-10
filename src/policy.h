/*
 * policy.h - 실행 허용 정책
 *
 * "설명할 수 있는가"(cmddb)와 "실행해도 되는가"(policy)는 별개다.
 * 실행은 허용 목록(data/allow.txt)에 있는 명령만 한다.
 * 허용 목록과 확인 창은 보안 샌드박스가 아니다 (README 참고).
 */
#ifndef ESR_POLICY_H
#define ESR_POLICY_H

#include <stddef.h>

#define MAX_ALLOW 32
#define MAX_ALLOW_NAME 32

typedef enum {
    RUN_SAFE,     /* 바로 실행 */
    RUN_CONFIRM   /* 파일을 바꿀 수 있어 실행 전 확인 */
} RunKind;

typedef struct {
    char name[MAX_ALLOW_NAME];
    RunKind kind;
    char note[256];   /* 확인 창에 보여 줄 설명 */
} AllowEntry;

typedef struct {
    AllowEntry entries[MAX_ALLOW];
    int n;
    char ignored[512]; /* 코드에서 막은 명령이 목록에 있어 무시한 경우의 안내 */
} AllowList;

typedef enum {
    POL_ALLOWED,      /* 허용 (확인 필요 여부는 entry->kind) */
    POL_NOT_LISTED,   /* 허용 목록에 없음 */
    POL_INTERACTIVE,  /* 대화형 프로그램 (vim, less, top ...) */
    POL_BLOCKED,      /* 코드에서 막은 명령 (rm, 셸, find ...) */
    POL_HAS_PATH      /* /bin/ls, ./a.out 처럼 경로로 지정 */
} PolicyVerdict;

int policy_load(AllowList *al, const char *path, char *err, size_t errlen);

/* entry_out: 허용된 경우 해당 항목. reason_out: 거부 이유(한국어). */
PolicyVerdict policy_check(const AllowList *al, const char *name,
                           const AllowEntry **entry_out, const char **reason_out);

#endif
