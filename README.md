# snowsky-disc-doom

Doom for the FiiO SNOWSKY DISC: a port of the GPL Doom engine
([doomgeneric](https://github.com/ozkl/doomgeneric)) as a **third-party app** of FiiO's stock
firmware **V2.73**. No flashing: the app is a folder on the microSD card, installed from the
player's own file browser, and the player's own screen comes back when it ends.

**[The page](https://eudj1n.github.io/snowsky-disc-doom/)**: install, controls, a ready
Freedoom package, and a builder that packs your own Doom WAD in the browser.

**Status (2026-12-24, `v0.1.1`): Doom, Doom II and Freedoom play on the player, with sound
effects and OPL music,** 35 fps, keys and touch ([controls](docs/controls.md)); Doom's menu
saves, loads and quits, and Vol± held moves its sliders ([plan](docs/plan.md)). Each game is
its own app with our icon. Commercial WADs are the user's own: never included.

| E1M1 in the emulator | the menu |
|---|---|
| ![E1M1](docs/images/doom-e1m1.png) | ![The main menu](docs/images/doom-menu.png) |

*Freedoom Phase 1; Freedoom is © the Freedoom contributors (BSD-3-Clause).*

Unofficial: not affiliated with or endorsed by FiiO, id Software or Bethesda.

## Install

Download `snowsky-disc-doom-freedoom.zip` from the
[latest release](https://github.com/eudj1n/snowsky-disc-doom/releases/latest), or build a package
from your own WAD on [the page](https://eudj1n.github.io/snowsky-disc-doom/#builder). Copy each
game's folder into `Apps` on the card; on the player, Browse files → the folder → `app.json` →
Install.

## Building

```sh
scripts/fetch-freedoom.sh            # Freedoom 0.13.0 into wad/ (checked SHA-256; never committed)
scripts/toolchain.sh make fbtest     # the player's toolchain in Docker (built on first use)
scripts/toolchain.sh make doom       # the game: doomgeneric + src/
scripts/toolchain.sh make check      # builds, then: static, soft float, no FPU instructions
make test                            # the host tests (tests/host/), with the host's cc
scripts/smoke.sh <snowsky-disc-qemu checkout>   # headless timedemo under qemu-user
make card                            # dist/card/: one app per game in wad/
make card card-checks                # the same, plus the check apps (fbtest, tonetest)
```

In the emulator (a disposable stock V2.73 guest; [details](docs/emulator.md)):

```sh
make card card-checks
python3 scripts/guest.py up --reference <snowsky-disc-qemu checkout> --ota <main_os/ota_v273>
python3 scripts/guest.py power on
python3 scripts/guest.py launch apps/fbtest/fbtest
python3 scripts/guest.py shot fbtest                  # work/shots/fbtest.png
python3 scripts/guest.py key play double              # fbtest ends, stock returns
python3 scripts/guest.py down
```

On the player: copy `dist/card/apps/<name>/` to `apps/<name>/` on the card (USB storage), then
Browse files → `apps/<name>/app.json` → Install; the app appears on the home screen.

The release files and the page: [releases and the page](docs/release.md).

## Layout

| Path | What |
|---|---|
| `src/` | Doom's DISC platform code (`DG_*`): framebuffer, keys, touch, timing, `doom.args`, `doom.log`; the audio output and sound module ([sound](docs/audio.md)) |
| `tests/host/` | Host tests (`make test`): the input mapping, the mixer and the OPL driver, saves, the framebuffer pages |
| `tools/fbtest/` | The pipeline check app, and the reference for the platform code |
| `tools/tonetest/` | The audio check app: left, right and both, in `managed` and `self` mode |
| `third_party/doomgeneric/` | doomgeneric at `e257a09`, with the changes in its [LOCAL-CHANGES.md](third_party/doomgeneric/LOCAL-CHANGES.md) |
| `third_party/chocolate-doom/` | Chocolate Doom 3.1.1's OPL music player and Nuked OPL3, as upstream has them ([README](third_party/chocolate-doom/README.md)) |
| `tools/icon/` | `make_icon.py`, which draws `app/icon.png` (our own artwork) |
| `app/` | The app folders: one per game (Freedoom, Doom, Doom II, …) and the check apps ([README](app/README.md)); `make card` adds the programs and WADs |
| `notices/` | What each game folder gets beside the program: `README.txt` (a template) and musl's licence |
| `site/` | The page and its package builder (`discpack.js`, tested against `make card`) ([release](docs/release.md)) |
| `.github/workflows/` | CI; the release draft on a tag; the page on a published release |
| `toolchain/` | The player's static soft-float toolchain (musl, GCC 11.2.1, pinned) |
| `scripts/` | `toolchain.sh`, `guest.py` (emulator), `smoke.sh` (qemu-user), `wavstat.py` (WAV levels), `fetch-freedoom.sh`, `check-binary.sh`, `site.mjs` (release files and the page) |
| `docs/` | [plan](docs/plan.md), [controls](docs/controls.md), [sound](docs/audio.md), [emulator](docs/emulator.md), [release](docs/release.md), [feasibility](docs/feasibility.md); for v0.2.0: [the plan](docs/v0.2.0.md), [touch-only controls](docs/controls-ux.md), [port and audio review](docs/technical-review.md) |

## Licences

- This repository: **GPL-2.0** ([LICENSE](LICENSE)), the engine's licence. New source files are
  GPL-2.0-or-later, as doomgeneric's are.
- `toolchain/Dockerfile`: MIT ([toolchain/diskos-tooling.MIT](toolchain/diskos-tooling.MIT)).
- Chocolate Doom's files (GPL-2.0-or-later) keep their upstream headers and `COPYING.md`.
- musl libc 1.2.2 is linked into the program: MIT ([notices/musl-COPYRIGHT.txt](notices/musl-COPYRIGHT.txt)).
- Freedoom (BSD-3-Clause) is fetched, not committed; its licence and credits go with the WADs.
  Commercial WADs are the user's own and are never committed or shipped.
- DOOM is a trademark of id Software. This is a port of the GPL source release, not affiliated
  with id Software, Bethesda or FiiO; no logos of theirs are used.
