/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The end of a save, for G_DoSaveGame (third_party/doomgeneric/LOCAL-CHANGES.md).
 *
 * Upstream closed the file without checking it or the writes, removed the old slot, renamed
 * the new file over it without checking, and said "game saved." in any case: a full card, or a
 * kill between the remove and the rename, lost the old save. Here the slot is replaced only
 * by a complete file, by rename() alone (on Linux it replaces the target, on FAT too), and the
 * caller says "game saved." only then.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "save.h"

int disc_close_save(FILE *stream, int write_error)
{
    int ok = 1;
    if (write_error) {
        printf("disc: save: a write failed\n");
        ok = 0;
    } else if (fflush(stream) != 0 || fsync(fileno(stream)) != 0) {
        printf("disc: save: %s\n", strerror(errno));
        ok = 0;
    }
    if (fclose(stream) != 0 && ok) {
        printf("disc: save: close: %s\n", strerror(errno));
        ok = 0;
    }
    return ok;
}

/* The slot's folder, synced so that the rename is on the card too. At best: the file is. */
static void sync_folder(const char *slot)
{
    char dir[1024] = ".";
    const char *slash = strrchr(slot, '/');
    if (slash) {
        size_t n = slash == slot ? 1 : (size_t)(slash - slot);
        if (n >= sizeof dir)
            return;
        memcpy(dir, slot, n);
        dir[n] = '\0';
    }
    int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd >= 0) {
        fsync(fd);
        close(fd);
    }
}

int disc_replace_save(const char *temp, const char *slot, int written)
{
    if (written) {
        if (rename(temp, slot) == 0) {
            sync_folder(slot);
            return 1;
        }
        printf("disc: save: %s to %s: %s\n", temp, slot, strerror(errno));
    }
    remove(temp);
    printf("disc: save: not saved; %s is as it was\n", slot);
    return 0;
}
