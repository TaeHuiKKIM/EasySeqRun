/* Single-command option construction. Execution remains in parser/runner. */
#ifndef ESR_BUILDER_H
#define ESR_BUILDER_H
#include "cmddb.h"
#include "common.h"
typedef struct {
    const CommandInfo *cmd;
    int on[MAX_OPTIONS];
    int order[MAX_OPTIONS], norder;
    char values[MAX_OPTIONS][MAX_WORD_BYTES];
    char args[MAX_INPUT_BYTES + 1];
} CommandBuilder;
void builder_select(CommandBuilder *b, int index, int on);
int builder_init(CommandBuilder *b, const CommandInfo *cmd, const char *base);
int builder_build(const CommandBuilder *b, char *out, size_t size, char *err, size_t errsize);
#endif
