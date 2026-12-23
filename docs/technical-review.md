# Port and audio review

Date: 2026-12-23. Source: `b459d48`. Scope: the platform layer, saves, the effects mixer, PCM
output and the OPL driver. The fixes are planned in [v0.2.0](v0.2.0.md); the control findings
are in [controls-ux](controls-ux.md).

**How it was checked.** On the host only: reading the code and the vendored call paths, and
isolated probes that run the real functions (`mix()`, the OPL driver, `Init`) or their unchanged
bodies with mocks (`G_DoSaveGame`, `DG_DrawFrame`). `make check` and the emulator's `abi check`
(`518edd1`) passed on the existing binaries. Nothing was built for the player and no guest or
player ran. A probe shows a defect in the code, not how often or how audibly it happens on the
player. The probes and their build commands are in the ignored `work/audit/2026-12-23/`.

**Priorities.** P1: fix before the next release. P2: a defect a user can meet. P3: cleanup or
hardening.

## Summary

| # | Finding | Priority | Shown by |
|---|---|---|---|
| 1 | Effects longer than 65 536 samples never end | P1 | probe on `mix()` |
| 2 | Menu sliders only go up: the volume can be raised, not lowered | P2 | code |
| 3 | A failed save replacement removes the old slot and still says "game saved." | P2 | probe on `G_DoSaveGame` |
| 4 | Music register writes from the game thread can interleave with the mixer's | P2 | interleaving probe |
| 5 | A failed mixer thread start leaves the music waiting forever | P2 | probe on `Init` |
| 6 | Without `doom.log`, output goes to the supervisor's log on internal flash | P2 | code |
| 7 | A tempo change after a music pause uses the wrong clock | P3 | probe on the OPL driver |
| 8 | A framebuffer handed over on page 2 makes the app draw to page 3 | P3 | probe on `DG_DrawFrame` |
| 9 | A negative sample is shifted left (undefined in ISO C) | P3 | UBSan on `mix()` |
| 10 | Incremental builds miss header changes; `make check` checks what is on disk | P3 | `Makefile` |

## 1. P1: long effects never end

`src/i_sound_disc.c`, `struct channel` and `mix()`. The sample cursor `position` is an
unsigned 32-bit 16.16 value: its integer part stops at 65 535 and wraps to 0, so the end test
`i + 1 >= s->length` is never reached for a longer sample. The sound repeats until its channel
is reused (the same source's next sound) or stopped.

**Probe** (the real `mix()`, OPL stubbed out): a 1000-sample sound ends. A 110 448-sample sound
at 44 100 Hz, 2.5 s long, still played after 10 s of output, its cursor wrapped to 47 782.
Re-run on 2026-12-23 with the same result.

Effects over 65 536 samples in the local WADs, after the mixer's DMX padding:

| WAD | Effects |
|---|---|
| Freedoom Phase 1 | 1: `DSBRSSIT` (110 448 at 44 100 Hz) |
| Freedoom Phase 2 | 6: `DSBRSSIT`, `DSBOSSIT`, `DSBOSPN`, `DSBOSDTH`, `DSBOSPIT`, `DSSKEACT` |
| The owner's Doom and Doom II | none |

Freedoom is the ready package of `v0.1.0`, so released games are affected.

**Fix:** a 64-bit cursor, or separate integer and fraction fields. Test the 65 536 boundary and
the real lengths with synthetic samples.

## 2. P2: menu sliders only go up

In menus the platform sends up, down, Enter, use and `y`, never left or right. In `m_menu.c`
Enter on a slider calls its routine with 1 (right); only `key_menu_left` lowers it. So the
effects and music volume, the screen size and the mouse sensitivity can be raised but not
lowered. The page's answer "Doom's *Options → Sound volume* works" holds only upward. Raising
the mouse sensitivity also speeds up touch turning: the turn is posted as mouse movement,
which Doom scales by `(mouseSensitivity + 5) / 10`.

**Fix:** left and right in menus, from keys and from touch. The values are not kept between
runs: doomgeneric compiles its configuration out.

## 3. P2: a failed save replacement loses the old slot

`third_party/doomgeneric/doomgeneric/g_game.c`, `G_DoSaveGame` (about lines 1660–1681). The
temporary file's `fclose` result is ignored, and so is `savegame_error`, which `saveg_write8`
sets when a write fails. The old slot is removed before the rename, the rename's result is
ignored, and "game saved." is shown in any case. Nothing calls `fsync`.

This is Chocolate Doom's own sequence. It needs a failed write or rename (a full or read-only
card) or the app being killed between the remove and the rename.

**Probe** (the unchanged body, serialization mocked, `rename` failing with `EIO`): the old slot
was removed, the temporary file stayed, and the message said "game saved.".

**Fix:** drop the `remove` (on Linux `rename` replaces the target; confirm on the card's
filesystem), check the writes, the close and the rename, and show the message only after
success; consider `fsync` of the file and its folder. This changes upstream code: it would be
the first entry of `third_party/doomgeneric/LOCAL-CHANGES.md`, which does not exist yet.

## 4. P2: music register writes can interleave

Upstream's `OPL_WriteRegister` selects a register and writes its value in two port calls. Our
`disc_write_port` (`src/opl_disc.c`) locks each call separately, and our music wrappers in
`src/i_sound_disc.c` (`MusicVolume`, `MusicPlay`, `MusicPause`, `MusicResume`) call the music
module without `OPL_Lock`; only upstream's `StopSong` locks. The mixer can therefore render,
and run callbacks that select other registers, between the two calls.

The game thread writes registers only on a volume change, a song start, a pause or a resume,
and the result is one wrong register value. How often and how audibly this happens on the
player was not measured.

**Probe** (the original register-write body and our driver, a render injected between the two
calls): the writes `0x41=0x11`, `0x40=0x22` became `0x41=0x11`, `0x41=0x22`.

**Fix:** our wrappers hold `OPL_Lock()` (the recursive `chip_lock`) around each whole music
operation, so the mixer cannot render in between. No upstream change is needed. Initialization
is the exception: its `OPL_Delay` waits for the mixer to run callbacks.

## 5. P2: a failed mixer thread start leaves the music waiting

`src/i_sound_disc.c`, `Init`: `running` is set before `pthread_create`, and the error path does
not reset it. `disc_sound_mixing()` then reports a running mixer, and the music's initialization
waits in `OPL_Delay` for a callback that no thread runs.

**Probe** (output opening mocked, `pthread_create` failing with `EAGAIN`): `Init` returned false
while `disc_sound_mixing()` returned 1. The endless wait follows from the call path; it was not
run.

**Fix:** reset the state on every failure path, use atomics instead of `volatile int` for state
shared between threads, and let the initialization wait notice a dead mixer. A game without
audio must still start silently.

## 6. P2: logging falls back to the supervisor's log

`src/doomgeneric_disc.c`, `main`: if `doom.log` cannot be opened (a full or read-only card),
stdout and stderr stay as inherited, and the supervisor appends stderr to its log on the
player's internal flash.

**Fix:** fall back to `/dev/null` and check the redirections. Also bound the per-event lines
(every key and tap is logged) so a long session does not grow the log without limit.

## 7. P3: a tempo change after a music pause uses the wrong clock

`src/opl_disc.c`: `disc_set_callback` queues callbacks at `current_time - pause_offset + us`, but
`disc_adjust_callbacks` scales the queue around `current_time`. After a pause the remaining
delays come out wrong.

Not reachable today: the controls send no Pause, and Doom's menu does not pause the music. It
becomes reachable if Play pauses the game (a [v0.2.0](v0.2.0.md) question) and a MIDI track
changes tempo.

**Probe** (the real driver, queue and synthesizer): a callback at 200 ms, 100 ms rendered, a
50 ms pause, then tempo ×2. Expected: 50 ms left. Got: 75 ms, and no callback 60 ms later.

**Fix:** adjust around the queue's own clock, `current_time - pause_offset`.

## 8. P3: page 2 at the start makes the app draw to page 3

`src/doomgeneric_disc.c`: `DG_Init` sets `page = yoffset / yres`, and the first `DG_DrawFrame`
flips it with `page ^= 1`. From page 2 that gives page 3, past the three-page buffer.

Stock's UI draws only to pages 0 and 1 (snowsky-disc-qemu: `mq_ui` alternates two buffers, and
the third stays empty), so an app started by stock begins on 0 or 1. This was not checked on
the player. The fix is cheap.

**Probe** (the unchanged draw function, a three-page host buffer): page 0 drew normally; page 2
wrote out of bounds under AddressSanitizer.

**Fix:** pick the back page from 0 and 1 explicitly and keep the original offset only to
restore it at exit. Keep clearing both pages: `DG_DrawFrame` writes only the picture's rows, so
a page left uncleared would keep stock's screen around the picture. (Corrected on 2026-12-23;
this said to clear only the back page.)

## 9. P3: a negative sample is shifted left

`mix()`: `(s->data[i] - 128) << 8` shifts a negative `int` for half the sample range. ISO C
leaves this undefined, and UBSan reports it. GCC, which builds the player's binary, defines
signed left shifts as two's complement, so the program's output is right.

**Fix:** multiply by 256.

## 10. P3: incremental builds can use stale objects

`Makefile`: the platform objects depend on `disc_audio.h` and `opl_disc.h` only, and no
dependency files are generated, so a change to another header can leave stale objects. The link
flags are not in the flags stamp. `make check` does not build: it checks the binaries already on
disk. CI builds first, so CI is not affected.

**Fix:** `-MMD -MP` with the `.d` files included, `LDFLAGS` in the stamp, and a `check` that
either builds first or says it checks what is there.

## Later, after the fixes

- **`-nosfx` silences the music too:** the music needs the effects' mixer. Start the mixer when
  either needs it, and stop it after both.
- **Latency:** a 40 ms period and an 80 ms buffer are sizes, not a measured delay. Try smaller
  periods on the player, keeping the close-and-reopen recovery after underruns.
- **Music CPU:** the mixer with Nuked OPL3 takes about 30% of one core on the player, against
  0.3–0.7% without music. A lighter synthesizer is a battery experiment: compare sound, CPU and
  battery on the player first.
- **Clipping:** count saturated samples before changing gains.
- **PCM and WAV errors:** check write progress and failures (the PCM loop has no zero-progress
  guard) and the WAV header and finalization.

## Validation record

On the host, 2026-12-23:
- `scripts/toolchain.sh make check`: `doom`, `fbtest` and `tonetest` pass; `doom` is 650 660 bytes,
  flags `0x70001007`, static soft-float MIPS o32 little-endian.
- `python3 -m emulator.runtime.abi check ../disc-doom/build/mips/doom` from snowsky-disc-qemu
  `518edd1`: pass.
- The probes reproduced findings 1, 3, 4, 5, 7, 8 and 9, with controls where they apply (a short
  sound, page 0). Finding 1 was re-run the same day.
