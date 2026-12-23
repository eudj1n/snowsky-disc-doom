/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The end of a save, for G_DoSaveGame (third_party/doomgeneric/LOCAL-CHANGES.md). g_game.c
 * declares these itself, as the engine's files do not see src/.
 */
#ifndef DISC_SAVE_H
#define DISC_SAVE_H

#include <stdio.h>

/* Flushes, syncs and closes the new file. Returns non-zero only if that and every write
   (`write_error` is the engine's savegame_error) succeeded. */
int disc_close_save(FILE *stream, int write_error);

/* If `written`, renames `temp` over `slot` and returns non-zero. Otherwise, or if the rename
   fails, removes `temp`, leaves `slot` as it was and returns 0. */
int disc_replace_save(const char *temp, const char *slot, int written);

#endif
