# Changes to doomgeneric

This folder is doomgeneric at upstream commit `e257a09` (`ozkl/doomgeneric`). The platform
layer in `src/` does what it can; what it cannot is changed here and listed below. Each
changed file says so in its header, and each change in it is marked `[disc]`.

| Date | File | What and why |
|---|---|---|
| 2026-12-23 | `doomgeneric/g_game.c`, `G_DoSaveGame` | A save replaces its slot only when every write, the file's flush, sync and close, and the rename succeed; "game saved." only then, "game not saved." otherwise. Upstream removed the old slot before an unchecked rename and always said "game saved.", so a full card or a kill between the two lost the old save ([review §3](../../docs/technical-review.md#3-p2-a-failed-save-replacement-loses-the-old-slot)). The checks are `disc_close_save` and `disc_replace_save` in `src/save.c`, tested in `tests/host/test_save.c`. |
