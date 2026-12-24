# The MVP plan

**The MVP:** Freedoom's E1M1 on the player, as a stock V2.73 app. It needs:
- an upright picture;
- touch to move and turn, keys to fire, use and open the menu;
- New Game, Quit and Power hold, each ending back in stock.

Sound, music, saves and an icon come later. The reasoning is in [feasibility.md](feasibility.md);
the emulator's use and its gaps are in [emulator.md](emulator.md).

## Status

| Date | What | Where | Result |
|---|---|---|---|
| 2026-12-19 | Repository, toolchain, doomgeneric `e257a09`, Freedoom 0.13.0 (SHA-256 checked) | host | done |
| 2026-12-19 | The engine built for the player (`make engine`): 81 objects, soft float | toolchain image | built, no errors (warnings off for upstream) |
| 2026-12-19 | `fbtest`: static, soft float, 63 KB, flags `0x70001007` | `make check`, the emulator's `abi check` | both pass |
| 2026-12-19 | `fbtest` launched by stock's own `fiio_init.sh` | stock V2.73 guest, emulator `97a070c` | upright card; Play and two touches seen in the right places; Play double ended it (exit 0); stock's UI and player came back |
| 2026-12-19 | `power_manage y` and `long_press_exit y` | the same guest | both fail in the emulator, which lacks two pieces; launched with `n` (fixed later the same day, below) |
| 2026-12-19 | Step 1: `src/doomgeneric_disc.c`, keys only; `doom` 581 KB, flags `0x70001007` | `make doom check`, `abi check` | both pass, no warnings |
| 2026-12-19 | Step 2: `scripts/smoke.sh`, `-timedemo demo1`, `freedoom1.wad` | qemu-user, emulator `97a070c` | "timed 7117 gametics in 310 realtics", then Doom's usual `I_Error` exit (255); last frame upright; `TERM_AFTER=20` ends it through `I_Quit` |
| 2026-12-19 | Step 3: Doom launched by stock | stock V2.73 guest, emulator `97a070c` | `doom.args` read (Phase 1, 16 MB zone); title demo upright and centred; Play ×4 started E1M1; Vol+ walked, Play double fired (ammo 50 → 49) |
| 2026-12-19 | Step 5: menu Quit, SIGTERM (`guest.py term doom`) | the same guest | both: "disc: exit" in `doom.log`, "Third-party app exited (0)", stock home screen back |
| 2026-12-19 | Step 5: a crash (SIGSEGV to `doom` mid-game) | the same guest | "Third-party app exited (139)"; stock's UI and player back on the home screen |

| 2026-12-19 | Step 4: touch stick, taps, bands; always-run; next weapon on Play double | the same guest | taps from the title to E1M1; drags walked and turned; a tap fired; the automap and the menu answered to the bands ([controls.md](controls.md#checked)). Use was sent with no door in front |
| 2026-12-19 | Doom with `power_manage y`, `long_press_exit y`; Power hold | stock V2.73 guest, emulator `17834fc` (merged as `18a3473`, #88) | played; charging off; `guest.py power-hold doom` returned to stock through Doom's SIGTERM exit (status 0) ([emulator.md](emulator.md#gaps)) |
| 2026-12-19 | **`fbtest` on the player** | the owner's player, V2.73 | works, per the owner. `fbtest.log`: fb0 360×360, virtual 360×1080, 32 bpp, red at bit 16; `x2000_key` and `cst816t` found; taps and drags logged at the expected flipped coordinates; Play double ended it |
| 2026-12-19 | **`tonetest` on the player**, `managed` and `self` | the same player | both sound as written ([audio.md](audio.md#checks-so-far)) |
| 2026-12-19 | One frame per tic; frame and mixer statistics in `doom.log` every 10 s | qemu-user | the title demo drew 700 frames for 350 tics, every tic twice (doomgeneric's `TryRunTics` returns before running the tic it has just built); `main()` now starts each frame in a new tic period: 350 frames for 350 tics. `-timedemo` is unchanged |
| 2026-12-19 | **Step 6: Doom with sound on the player** (`77c0596`, `self`) | the owner's player, V2.73 | works, per the owner. `doom.log`, about 2.5 min: the route and DACs prepared; 35.0 fps with 350 frames for 350 tics in every 10 s; the whole process 12–16% of one core; the mixer 0.3–0.7%, up to 8 channels in the title demo and 1–2 in play; no underruns. Keys and touch logged (the bottom band, taps to fire). Menu Quit closed the audio and exited ("disc: exit"). Power hold is not in this log |

![E1M1 in the emulator](images/doom-e1m1.png) ![The main menu, Quit Game next](images/doom-menu.png)

*Freedoom Phase 1 in the emulator, launched by stock. Freedoom is © the Freedoom contributors
(BSD-3-Clause, `wad/FREEDOOM-COPYING.txt` after `scripts/fetch-freedoom.sh`).*

| 2026-12-19 | OPL music (Chocolate Doom 3.1.1's player, Nuked OPL3) and our icon | qemu-user, then the player | music in the WAV with the effects ([audio.md](audio.md#checks-so-far)); the icon is ours (`tools/icon/make_icon.py`), 180×180 RGBA, 13 KB. Awaiting the player |
| 2026-12-19 | One app per game: Freedoom, Doom, Doom II (and Plutonia, TNT, the shareware Doom when their WADs are there) | qemu-user | the owner's The Ultimate Doom 1.9 and Doom II 1.9 WADs (in `wad/`, ignored by git): each title demo played 24 s with music and effects in the WAV, picture right, clean SIGTERM exit |
| 2026-12-19 | **Doom and Doom II with music on the player** (`8f488d7`) | the owner's player, V2.73 | both work, music included, per the owner. `doom.log`, about 2 min each: "The Ultimate DOOM" and "DOOM 2: Hell on Earth"; OPL driver 'disc'; 35.0 fps, one frame per tic; the mixer 30% of one core, the whole process 41–44%; no underruns; menu Quit closed the audio ("disc: exit") |
| 2026-12-19 | Touch: fire below the picture (held = continuous), use on it; save and load through the menu | stock V2.73 guest, emulator `18a3473` | fire once and five times, use, walk; "game saved." and a load that restored the ammo ([controls.md](controls.md#checked)). The icon shows on the player's home screen (the owner) |
| 2026-12-19 | The page and its builder; Freedoom 2 | Chrome; stock V2.73 guest, emulator `18a3473`; qemu-user | the builder's packages equal `make card`'s; its Freedoom 2 package installed and played in the guest with its own icon; Freedoom 2's music under qemu-user ([release](release.md#checked)) |
| 2026-12-19 | The new touch layout on the player (`d001ea9`) | the owner's player, V2.73 | works, per the owner; kept as it is ([controls](controls.md#checked)) |
| 2026-12-19 | **The first release, `v0.1.0`**, and the page | GitHub | see [release](release.md#releases) |
| 2026-12-23 | Touch-only controls: the owner's requirements, the current code's problems, a design ([controls-ux](controls-ux.md)) | host: the code and published references | a design; nothing built or played |
| 2026-12-23 | Port and audio review of `b459d48` ([technical-review](technical-review.md)) | host: the code, isolated probes on the real functions; `make check` and the emulator's `abi check` (`518edd1`) on the existing binaries | ten findings, one P1: effects over 65 536 samples never end (one in Freedoom Phase 1, six in Phase 2); no guest or player run |
| 2026-12-23 | v0.1.1 step 1 ([plan](v0.2.0.md#1-build-checks-and-host-tests)): host tests (`make test`, sanitizers, in CI), header dependencies, `make check` builds first; the keys and touch moved to `src/input.c` | host; stock V2.73 guest, emulator `18a3473` | 47 checks of today's mapping pass; `doom` 651 700 bytes, `make check` and `abi check` pass; in the guest the layout behaves as recorded: a short touch below the picture fired once (ammo 50 → 49), a 2 s hold five times (→ 44); drags walked and turned; the top band toggled the map; Power opened the menu, taps moved down |
| 2026-12-23 | v0.1.1 step 2 ([plan](v0.2.0.md#2-sound-review-1-4-5-7-9)): a 64-bit effect cursor; music operations under `OPL_Lock`; the mixer's state reset on a failed start, and a silent music clock after a failed output; the tempo change on the queue's clock; no negative shift | host tests, each fix reverted in turn; qemu-user, 40 s title demo with `-wavout`, before and after | 37 checks pass, and each fails with its fix reverted; the WAV's levels unchanged ([audio](audio.md#checks-so-far)); `make check` and `abi check` pass |
| 2026-12-23 | v0.1.1 step 3 ([plan](v0.2.0.md#3-saves-the-log-and-the-framebuffer-review-3-6-8)): a save replaces its slot only when complete (the first doomgeneric change, [LOCAL-CHANGES](../third_party/doomgeneric/LOCAL-CHANGES.md)); `doom.log` falls back to `/dev/null`, key and tap lines stop after 2000; frames only to pages 0 and 1 (`src/screen.c`) | host tests; qemu-user with `doom.log` a folder; stock V2.73 guest, emulator `18a3473` | 32 new checks pass, and a start on page 2 fails with the old page choice; no output reached the inherited stdout or stderr; in the guest two saves to one slot said "game saved.", a load brought the ammo back (46 → 48), a save over a slot held by a folder said "game not saved." and left it and no `temp.dsg`; Quit returned to stock's home screen (exit 0) |
| 2026-12-23 | v0.1.1 step 4 ([plan](v0.2.0.md#4-the-input-core-the-designs-problem-list-review-2)): each Doom key held while any source holds it; a change of context releases everything and ignores the finger and held buttons until they lift; no tap after a turn; select by context (Enter, `y`, the level's name for a save); Vol± held moves menu sliders; `guest.py key … hold` | host tests; stock V2.73 guest, emulator `18a3473` | 24 input tests (100 checks), the two characterization tests flipped; in the guest the fire stopped when the menu opened, by touch and by Play; Vol− held lowered the music, Vol+ raised the effects; saves named "E1M1", twice; Quit with two Plays ([controls](controls.md#checked)) |
| 2026-12-24 | **`v0.1.1` on the player** (`33d30e4`), a pre-release first | the owner's player, V2.73 | all correct, per the owner; then made the release, and the page deployed from its tag ([release](release.md#releases)) |

**Next:** [v0.2.0](v0.2.0.md): the review's fixes and touch-only controls. Still open from the
MVP, and part of v0.2.0's player step: step 7's timedemo and Freedoom 2 on the player.

## Steps

Each step ends with a check; record the result in the table above.

1. **The platform code**, `src/doomgeneric_disc.c` (GPL-2.0-or-later), built from fbtest's parts.
   - `main()` puts the words of `doom.args` before its own arguments (doomgeneric's
     `@file` loader is compiled out).
   - `DG_Init`: the framebuffer, both input devices, a SIGTERM flag, and `doom.log` in the
     app folder.
   - `DG_DrawFrame`: 320×200 at logical (20, 80), with the 180° rotation, then a page flip.
   - `DG_GetTicksMs`, `DG_SleepMs`: `CLOCK_MONOTONIC`.
   - `DG_GetKey`: a queue fed by the mapping of
     [feasibility §6](feasibility.md#6-input-q4). Start with keys only:
     - Play single: Enter / use;
     - Play double: fire;
     - Vol+ and Vol− single: up and down;
     - Power single: Escape.

   Touch comes in step 4. On SIGTERM: `I_Quit()`, whose `D_Endoom` exits 0; an `atexit`
   handler pans back to stock's page.

   *Check:* `scripts/toolchain.sh make doom check` passes, and qemu's `abi check` passes.
2. **Headless smoke test** under the emulator image's `qemu-mipsel-static`. Use a sysroot with
   a file for `/dev/fb0` and empty `event0`/`event1`, as snowsky-disc-qemu's
   `emulator/tests/test_devices.py` sets one up. Run `-timedemo demo1` with `freedoom1.wad`.

   *Check:* the timedemo finishes with "timed N gametics" (Doom then exits through
   `I_Error`, status 255). This tests function, not speed.
3. **The emulator:** `make card`, `guest.py card`, `power on`, then
   `launch apps/freedoom/doom` (the folders were `apps/doom` before 2026-12-19), then `shot`.

   *Check:* Freedoom's title screen is upright and centred, and `doom.log` shows the
   framebuffer geometry. Then use the keys to start a New Game on E1M1.
4. **Controls:**
   - touch as a stick, a quick tap to fire, and the bottom and top bands
     ([feasibility §6](feasibility.md#6-input-q4));
   - holds for continuous fire and for strafing;
   - always-run, set in code: doomgeneric never loads or saves its configuration.

   *Check, in the emulator:* walk, turn, open E1M1's first door and fire, each confirmed by
   a shot and by `doom.log`.
5. **The ways out:** menu Quit, SIGTERM to the app's process group (from `guest.py shell`),
   and a crash.

   *Check:* each ends with "Third-party app exited" in `guest.py log`, and stock's UI comes
   back.
6. **On the player** (the owner): the same card folder, then Install, then launch.

   *Check:* the picture is upright, the keys work, Power hold returns to stock within about
   3 s, Quit returns to stock, and `doom.log` (read over USB storage) shows no errors.
7. **Measure on the player:** `-timedemo demo1` (fps), `VmRSS` at exit, and the timing of key
   gestures. Then tune the mapping.

After the MVP: sound ([audio.md](audio.md): effects work on the player; OPL music is written),
the icon (on the player), save and load (through the menu), and Freedoom's other maps.

## On the player

Only with the owner's go-ahead. The owner copies `dist/card/apps/<name>/` to `apps/<name>/` on
the card over USB storage, installs it from Browse files → `app.json`, and starts it from the
home screen. There is no flashing, and stock comes back when the app ends.

**Recommended first run: `fbtest`, before Doom.** It is small, and on the real panel and evdev it
settles three questions:
- the rotation (is the arrow up?);
- the keys and touch (see `fbtest.log`);
- whether `power_manage` and `long_press_exit` work as `y` (Power hold should end it).

The emulator now models the last one too, but only the player shows the real hold timing.

**Then `tonetest`, for sound** ([audio.md](audio.md#on-the-player-the-owner)): `apps/tonetest`
(`managed`) first, then `apps/tonetest-self`.
