# AGENTS.md

Instructions for coding agents in this repository. Read this, then [docs/plan.md](docs/plan.md)
(status and the next step), [docs/emulator.md](docs/emulator.md) and, for the reasoning behind
each choice, [docs/feasibility.md](docs/feasibility.md).

## Goal

Doom on the FiiO SNOWSKY DISC as a third-party app of stock firmware V2.73: one app per game
(Freedoom ready, the user's own Doom WADs packed by the page's builder), keys and touch, sound
effects and OPL music, and a clean return to stock. The engine is doomgeneric (GPL-2.0),
vendored. The public side (releases, the page, the builder) is in [docs/release.md](docs/release.md).

## Working with the owner

- Talk to the owner in Russian. Code, comments, commit messages and documents are in English.
- The owner does every physical step. Putting files on the owner's card or player, or asking
  them to run something there, needs their explicit go-ahead each time.
- The repository is `eudj1n/snowsky-disc-doom` (public). Pushing, tagging, publishing a release
  and changing repository settings only on the owner's request, each time. Commit on `main`.
- No names of the owner's private projects in tracked files or commit messages.

## Rules

- **Licences.** The repository is GPL-2.0; new source files carry a GPL-2.0-or-later header.
  `third_party/doomgeneric/` is upstream `e257a09` with the changes listed in its
  `LOCAL-CHANGES.md`. Change it only when the platform layer cannot do the job; mark each
  change `[disc]`, say so in the file's header with the date, and list it there.
  FiiO's example repository (GoldMinerFangFish/snowsky_disc_third_party_application) and the
  linuxct SDK have **no licence**: read them for facts, never copy their code. Never download
  from linuxct's firmware mirror.
- **Game data.** Freedoom only comes from `scripts/fetch-freedoom.sh`. WADs are never
  committed; commercial WADs (`doom1.wad`, `doom.wad`, `doom2.wad`, …) are the user's own and
  are never shipped: not in a release, and not on the page. The icon must be our own artwork:
  no id Software, Bethesda or FiiO logos.
- **Distribution.** Every game folder carries `README.txt` (the source link of its commit), the
  GPL and musl's licence; Freedoom's folders also its licence and credits. The page loads
  nothing from other sites and uploads nothing (its CSP says so); keep it that way.
  `site/discpack.js` must produce exactly what `make card` does: change both together and run
  `site/test/`. Add a WAD to `TESTED` only with a recorded run.
- **Firmware.** Never commit firmware or anything derived from it: rootfs files, stock binaries,
  disassembly dumps, screenshots of FiiO's UI. Never write a firmware download URL into a file
  or a log. The OTA folder (`main_os/ota_v273`) is the owner's local input.
- **Privacy.** No serial numbers, MAC addresses, tokens or account details in files or output.
- **Emulator.** Use `scripts/guest.py` only: each guest is a disposable Compose project.
  - Never touch the interactive volume `snowsky-disc-work`.
  - Never touch other sessions' containers (`docker ps` shows them).
  - Take down the guests you started (`guest.py down`).
  - **Never** run `qemu-binfmt --reset` or `multiarch/qemu-user-static --reset`: it breaks
    Docker on the host.
  - Each guest's setup re-registers the shared `qemu-mipsel` binfmt entry with its own qemu
    build. This is expected (snowsky-disc-qemu `emulator/docs/stock-init.md`).
- **Evidence.** qemu timing and memory are not evidence; the player is. Record what ran, where
  and when in `docs/plan.md`. Keep firmware facts separate from inferences.

## Build and checks

```sh
scripts/toolchain.sh make [engine|fbtest|doom]   # build/mips/
scripts/toolchain.sh make check                  # builds, then: static, soft float, no FPU instructions
make test                                        # host tests (tests/host/), sanitizers on
(cd ../snowsky-disc-qemu && python3 -m emulator.runtime.abi check ../disc-doom/build/mips/doom)
make card                                        # dist/card/ (card-checks: the check apps)
node --test site/test/pack.test.mjs              # the page's builder against dist/card/
```

- **ABI:** static, soft float, o32 little-endian, built with musl. The result is legacy-NaN
  (flags `0x70001007`), as `disc-menu` and FiiO's own example executable are, and that runs.
- **Never build hard float.** The player's 4.4 kernel kills it on a taken FPU branch.
- **musl has a 64-bit `time_t`.** Read input as 16-byte records (`struct event32` in
  `tools/fbtest/fbtest.c`), not `struct input_event`.

Choose checks by impact:
- **Documentation changes:** no build.
- **The page or the builder:** `make card`, `node --test site/test/pack.test.mjs`, then the
  page in a browser ([release](docs/release.md#checks)).
- **Code changes:** `make test`, `make check`, then the focused emulator run. Code that the
  host tests can reach (`src/input.c`, the mixer, the OPL driver) gets a test with the change.
- **Before the player:** the whole emulator sequence in [docs/plan.md](docs/plan.md).

## Platform facts the code relies on

Verified unless marked otherwise; sources are in [docs/feasibility.md](docs/feasibility.md).

- **Screen:**
  - `/dev/fb0` is 360×360, 32 bpp, BGRX (red at bit 16), `yres_virtual` 1080. Use pages 0 and 1.
  - The panel is mounted upside down: logical (x, y) goes to `fb[(359−y)·360 + (359−x)]`.
  - Draw into the page that is not shown, then `FBIOPAN_DISPLAY`. Never use `FBIOBLANK`.
  - On exit, restore the pan offset found at start.
- **Touch:** `/dev/input/event1` (`cst816t`), single point. Raw coordinates are the
  framebuffer's, so the user sees (359 − x, 359 − y).
- **Keys:** `/dev/input/event0` (`x2000_key`). Play `0xfa` / double `0x10d` / hold `0x10c`;
  Vol+ `0xfb` / `0x10a` / `0x107`; Vol− `0xfc` / `0x10b` / `0x106`. Single and double presses
  arrive after release; holds arrive in real time. Power hold `0x108` belongs to the supervisor:
  never act on it, and never `EVIOCGRAB` `event0`.
- **The supervisor** (`mq_player --app`):
  - starts the app with **no arguments**, in its own folder (so `@doom.args`);
  - on Power hold, sends SIGTERM and then, after about 1 s, SIGKILL (inferred from
    disassembly);
  - its stderr goes to `/usr/data/fiio/log/process_failed.txt`, so log to a file in the app
    folder instead.
- **Input reads:** drain both devices after opening them. Treat `read()` returning 0 like
  EAGAIN: the emulator's devices are plain files.

## Where things are

- `tools/fbtest/fbtest.c` is the working reference for the framebuffer, input, signals and
  logging; Doom's `src/doomgeneric_disc.c` follows it.
- doomgeneric compiles out three things under `ORIGCODE`: the `@file` response loader (so
  `main()` reads `doom.args` itself), loading and saving the configuration (`m_config.c`), and
  `I_Quit`'s own `exit(0)`. Its exit functions still run, and `D_Endoom` exits 0 among them.
- `third_party/chocolate-doom/` is Chocolate Doom 3.1.1's OPL music player, MIDI reader, OPL
  library and Nuked OPL3, as upstream has them (same rule; [README](third_party/chocolate-doom/README.md)).
  `src/compat/choco3.h` (force-included into its `src/` files) and `src/compat/SDL.h` supply
  what they expect from Chocolate Doom 3's headers and SDL. `src/opl_disc.c` is the OPL
  driver, rendered by the mixer thread.
- The icon is `app/icon.png`, shared by every game app and drawn by `tools/icon/make_icon.py` (Pillow): change the
  script, then run it; never use id's or Bethesda's logos.
- doomgeneric's `TryRunTics` (an older Chocolate Doom) returns before running the tic its wait
  loop has just built, which drew every tic twice. `main()` therefore starts each
  `doomgeneric_Tick()` in a new tic period (`wait_for_tic`, skipped for `-timedemo`); keep it.
  `doom.log` gets frame, tic and CPU figures every 10 s, and the mixer's CPU share.
- Sound ([docs/audio.md](docs/audio.md)): `src/disc_audio.c` is the output (raw ALSA ioctls to
  `hw:0,3`, or a WAV file with `-wavout`), `src/i_sound_disc.c` doomgeneric's sound and music
  modules (a mixer thread that also renders the OPL), `tools/tonetest` the player check. Rules:
  no `STATUS`/`SYNC_PTR` ioctls (time64 layouts); after an underrun reopen the PCM, never
  restart it on the same handle; close the PCM before the DAC; integer arithmetic in our code
  (upstream's rare float, such as a tempo change, runs in soft float). `scripts/wavstat.py` prints a WAV's levels.
- `scripts/guest.py` drives a stock V2.73 guest (`up`, `power`, `card`, `launch`, `key`, `term`,
  `tap`, `shot`, `read`, `log`, `view`, `down`); `scripts/smoke.sh` runs `doom` headless under
  qemu-user, with no guest. It needs a clean snowsky-disc-qemu checkout at or
  after `18a3473` and that revision's image (`snowsky-disc-qemu-ci:<rev7>`).
- Sibling repositories under `~/IdeaProjects`:
  - `snowsky-disc-qemu` is the emulator. Its docs: `emulator/docs/{keys,touch,stock-init,limits}.md`,
    `research/docs/reports/third-party-apps.md` and `firmware/docs/reports/2.73.md`.
  - `snowsky-disc-boot`: `device/menu/menu.c`, a static framebuffer and evdev program that runs
    on the player; the toolchain comes from here.
