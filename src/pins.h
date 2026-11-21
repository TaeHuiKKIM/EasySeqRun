#ifndef ESR_PINS_H
#define ESR_PINS_H

#include "cmddb.h"

#define MAX_PINNED_COMMANDS 3

typedef struct {
    int command[MAX_PINNED_COMMANDS];
    int count;
} CommandPins;

/* config_dir is the absolute application settings directory.
 * A missing preferences file is an empty list. Returns 0 or -1 on error. */
int pins_load(CommandPins *pins, const CommandDB *db, const char *config_dir);

/* The caller creates config_dir first. Updates pins after saving.
 * Returns 0, -1 on error. Drops the oldest entry when full. */
int pins_toggle(CommandPins *pins, const CommandDB *db,
                const char *config_dir, int cmd_index);

/* Reports the entry displaced by a successful save, or -1.
 * The replacement is determined from the current file while holding its lock. */
int pins_toggle_with_replacement(CommandPins *pins, const CommandDB *db,
                                 const char *config_dir, int cmd_index, int *replaced);

/* Removing an already absent command succeeds without adding it back. */
int pins_remove(CommandPins *pins, const CommandDB *db,
                const char *config_dir, int cmd_index);

#endif
