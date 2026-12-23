/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * src/save.c: a save replaces its slot only when complete (G_DoSaveGame's end, as changed in
 * third_party/doomgeneric/LOCAL-CHANGES.md), in a temporary folder.
 */
#include <sys/stat.h>
#include <unistd.h>

#include "../../src/save.c"
#include "test.h"

static char dir[256], temp[300], slot[300];

static void write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    fputs(text, f);
    fclose(f);
}

static int has(const char *path, const char *text)
{
    char got[64] = "";
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    size_t n = fread(got, 1, sizeof got - 1, f);
    fclose(f);
    got[n] = '\0';
    return strcmp(got, text) == 0;
}

static int exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

/* The new save in temp.dsg, written and closed as G_DoSaveGame does. */
static int save_new(int write_error)
{
    FILE *f = fopen(temp, "wb");
    fputs("new", f);
    return disc_close_save(f, write_error);
}

static void a_save_replaces_its_slot(void)
{
    write_file(slot, "old");
    CHECK(disc_replace_save(temp, slot, save_new(0)));
    CHECK(has(slot, "new"));
    CHECK(!exists(temp));
}

static void a_first_save_makes_its_slot(void)
{
    remove(slot);
    CHECK(disc_replace_save(temp, slot, save_new(0)));
    CHECK(has(slot, "new"));
}

static void a_failed_write_keeps_the_old_slot(void)
{
    write_file(slot, "old");
    int written = save_new(1);
    CHECK(!written);
    CHECK(!disc_replace_save(temp, slot, written));
    CHECK(has(slot, "old"));
    CHECK(!exists(temp));
}

static void a_failed_rename_keeps_the_old_slot(void)
{
    /* A folder in the slot's place, with a file in it: rename() cannot replace it. */
    char inside[320];
    remove(slot);
    mkdir(slot, 0755);
    snprintf(inside, sizeof inside, "%s/old", slot);
    write_file(inside, "old");
    CHECK(!disc_replace_save(temp, slot, save_new(0)));
    CHECK(has(inside, "old"));
    CHECK(!exists(temp));
    remove(inside);
    rmdir(slot);
}

static void a_failed_close_keeps_the_old_slot(void)
{
    /* /dev/full takes the buffered write, then fails the flush: Linux only. */
    FILE *f = fopen("/dev/full", "wb");
    if (!f)
        return;
    fputs("new", f);
    CHECK(!disc_close_save(f, 0));
}

int main(void)
{
    const char *tmp = getenv("TMPDIR");
    snprintf(dir, sizeof dir, "%s/disc-doom-test-save-XXXXXX", tmp && *tmp ? tmp : "/tmp");
    if (!mkdtemp(dir)) {
        perror("mkdtemp");
        return EXIT_FAILURE;
    }
    snprintf(temp, sizeof temp, "%s/temp.dsg", dir);
    snprintf(slot, sizeof slot, "%s/doomsav0.dsg", dir);
    RUN(a_save_replaces_its_slot);
    RUN(a_first_save_makes_its_slot);
    RUN(a_failed_write_keeps_the_old_slot);
    RUN(a_failed_rename_keeps_the_old_slot);
    RUN(a_failed_close_keeps_the_old_slot);
    remove(slot);
    remove(temp);
    rmdir(dir);
    return test_report("test_save");
}
