#include "pins.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#define PIN_FILE "pinned-commands"
#define PIN_LOCK ".pinned-commands.lock"

static int make_path(char path[PATH_MAX], const char *dir, const char *name)
{
    if (!dir || dir[0] != '/') return -1;
    int n = snprintf(path, PATH_MAX, "%s/%s", dir, name);
    return n < 0 || n >= PATH_MAX ? -1 : 0;
}

static int find_pin(const CommandPins *pins, int cmd_index)
{
    for (int i = 0; i < pins->count; i++)
        if (pins->command[i] == cmd_index) return i;
    return -1;
}

int pins_load(CommandPins *pins, const CommandDB *db, const char *config_dir)
{
    *pins = (CommandPins){0};
    char path[PATH_MAX];
    if (make_path(path, config_dir, PIN_FILE) < 0) return -1;
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return errno == ENOENT ? 0 : -1;
    struct stat st;
    if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        return -1;
    }

    /* The file contains only command names. Bound reads even if the file
     * was edited by hand or interrupted by an external writer. */
    char text[4097];
    size_t used = 0;
    while (used < sizeof text) {
        ssize_t n = read(fd, text + used, sizeof text - used);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) {
            close(fd);
            return -1;
        }
        if (n == 0) break;
        used += (size_t)n;
    }
    close(fd);
    if (used == sizeof text || memchr(text, '\0', used)) return -1;
    text[used] = '\0';

    char *state;
    for (char *name = strtok_r(text, "\r\n", &state);
         name && pins->count < MAX_PINNED_COMMANDS;
         name = strtok_r(NULL, "\r\n", &state)) {
        int cmd_index = cmddb_command_index(db, name);
        if (cmd_index >= 0 && find_pin(pins, cmd_index) < 0)
            pins->command[pins->count++] = cmd_index;
    }
    return 0;
}

static int write_all(int fd, const char *data, size_t len)
{
    while (len > 0) {
        ssize_t n = write(fd, data, len);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        data += n;
        len -= (size_t)n;
    }
    return 0;
}

static int save_pins(const CommandPins *pins, const CommandDB *db,
                     const char *config_dir)
{
    char path[PATH_MAX], temp[PATH_MAX];
    if (make_path(path, config_dir, PIN_FILE) < 0 ||
        make_path(temp, config_dir, ".pinned-commands.XXXXXX") < 0)
        return -1;

    /* mkstemp creates a private temporary file in this same directory.
     * Readers see the old list until the complete new list is renamed. */
    int fd = mkstemp(temp);
    if (fd < 0) return -1;
    int rc = 0;
    for (int i = 0; i < pins->count; i++) {
        const char *name = db->cmds[pins->command[i]].name;
        if (strpbrk(name, "\r\n") || write_all(fd, name, strlen(name)) < 0 ||
            write_all(fd, "\n", 1) < 0) {
            rc = -1;
            break;
        }
    }
    if (rc == 0 && fsync(fd) < 0) rc = -1;
    if (close(fd) < 0) rc = -1;
    if (rc == 0 && rename(temp, path) == 0) {
        int dir = open(config_dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (dir >= 0) {
            /* The rename has already succeeded. Some filesystems do not
             * support directory fsync, so this is a best-effort flush. */
            (void)fsync(dir);
            close(dir);
        }
        return 0;
    }
    (void)unlink(temp);
    return -1;
}

static int update_pins(CommandPins *pins, const CommandDB *db,
                       const char *config_dir, int cmd_index, int remove_only, int *replaced)
{
    if (replaced) *replaced = -1;
    int removed = -1;
    if (cmd_index < 0 || cmd_index >= db->ncmds) return -1;
    char lock_path[PATH_MAX];
    if (make_path(lock_path, config_dir, PIN_LOCK) < 0) return -1;
    int lock = open(lock_path, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
    if (lock < 0) return -1;
    int rc = -1;
    struct stat st;
    if (fstat(lock, &st) < 0 || !S_ISREG(st.st_mode) || flock(lock, LOCK_EX | LOCK_NB) < 0)
        goto done;

    /* Re-read under the lock. Two open windows must not overwrite each
     * other's pins with older in-memory selections. */
    CommandPins next;
    if (pins_load(&next, db, config_dir) < 0) goto done;
    int slot = find_pin(&next, cmd_index);
    if (slot >= 0) {
        for (int i = slot; i + 1 < next.count; i++)
            next.command[i] = next.command[i + 1];
        next.count--;
    } else if (remove_only) {
        *pins = next;
        rc = 0;
        goto done;
    } else {
        if (next.count == MAX_PINNED_COMMANDS) {
            removed = next.command[0];
            memmove(next.command, next.command + 1, sizeof next.command - sizeof *next.command);
            next.count--;
        }
        next.command[next.count++] = cmd_index;
    }
    rc = save_pins(&next, db, config_dir);
    if (rc == 0) {
        *pins = next;
        if (replaced) *replaced = removed;
    }

done:
    close(lock);
    return rc;
}

int pins_toggle(CommandPins *pins, const CommandDB *db,
                const char *config_dir, int cmd_index)
{
    return pins_toggle_with_replacement(pins, db, config_dir, cmd_index, NULL);
}

int pins_remove(CommandPins *pins, const CommandDB *db,
                const char *config_dir, int cmd_index)
{
    return update_pins(pins, db, config_dir, cmd_index, 1, NULL);
}

int pins_toggle_with_replacement(CommandPins *pins, const CommandDB *db,
                                 const char *config_dir, int cmd_index, int *replaced)
{
    return update_pins(pins, db, config_dir, cmd_index, 0, replaced);
}
