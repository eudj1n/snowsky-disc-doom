# disc-doom

Doom for the FiiO SNOWSKY DISC: a port of the GPL Doom engine
([doomgeneric](https://github.com/ozkl/doomgeneric)) as a **third-party app** of FiiO's stock
firmware **V2.73**. No flashing, no boot layer: the app is a folder on the microSD card, installed
from the player's own file browser, and stock comes back when it ends.

**Status (2026-12-19): Doom, Doom II and Freedoom play on the player, with sound effects and
OPL music.** Each game is its own app with our icon. Stock's own launcher starts it from the
card: upright picture, keys and touch ([controls](docs/controls.md)), 35 fps, and menu Quit
returns to stock ([plan](docs/plan.md)). The commercial WADs are the user's own.

| E1M1 in the emulator | the menu |
|---|---|
| ![E1M1](docs/images/doom-e1m1.png) | ![The main menu](docs/images/doom-menu.png) |

*Freedoom Phase 1; Freedoom is © the Freedoom contributors (BSD-3-Clause).*

| fbtest in the emulator | after Play and two touches |
|---|---|
| ![fbtest](docs/images/fbtest.png) | ![fbtest after input](docs/images/fbtest-touch.png) |

## Quick start

```sh
scripts/fetch-freedoom.sh            # Freedoom 0.13.0 into wad/ (checked SHA-256; never committed)
scripts/toolchain.sh make fbtest     # the player's toolchain in Docker (built on first use)
scripts/toolchain.sh make doom       # the game: doomgeneric + src/
scripts/toolchain.sh make check      # static, soft float, no FPU instructions
scripts/smoke.sh <snowsky-disc-qemu checkout>   # headless timedemo under qemu-user
make card                            # dist/card/: the check apps, and one app per game in wad/
```

In the emulator (a disposable stock V2.73 guest; [details](docs/emulator.md)):

```sh
python3 scripts/guest.py up --reference <snowsky-disc-qemu checkout> --ota <main_os/ota_v273>
python3 scripts/guest.py power on
python3 scripts/guest.py launch apps/fbtest/fbtest
python3 scripts/guest.py shot fbtest                  # work/shots/fbtest.png
python3 scripts/guest.py key play double              # fbtest ends, stock returns
python3 scripts/guest.py down
```

On the player: copy `dist/card/apps/<name>/` to `apps/<name>/` on the card (USB storage), then
Browse files → `apps/<name>/app.json` → Install; the app appears on the home screen. Only with the
owner's go-ahead ([plan](docs/plan.md#on-the-player)).

## Layout

| Path | What |
|---|---|
| `src/` | Doom's DISC platform code (`DG_*`): framebuffer, keys, touch, timing, `doom.args`, `doom.log`; the audio output and sound module ([sound](docs/audio.md)) |
| `tools/fbtest/` | The pipeline check app, and the reference for the platform code |
| `tools/tonetest/` | The audio check app: left, right and both, in `managed` and `self` mode |
| `third_party/doomgeneric/` | doomgeneric at `e257a09`, as upstream has it |
| `third_party/chocolate-doom/` | Chocolate Doom 3.1.1's OPL music player and Nuked OPL3, as upstream has them ([README](third_party/chocolate-doom/README.md)) |
| `tools/icon/` | `make_icon.py`, which draws `app/icon.png` (our own artwork) |
| `app/` | The app folders: one per game (Freedoom, Doom, Doom II, …) and the check apps ([README](app/README.md)); `make card` adds the programs and WADs |
| `toolchain/` | The player's static soft-float toolchain (musl, GCC 11.2.1, pinned) |
| `scripts/` | `toolchain.sh`, `guest.py` (emulator), `smoke.sh` (qemu-user), `wavstat.py` (WAV levels), `fetch-freedoom.sh`, `check-binary.sh` |
| `docs/` | [plan](docs/plan.md), [controls](docs/controls.md), [sound](docs/audio.md), [emulator](docs/emulator.md), [feasibility](docs/feasibility.md) |

## Licences

- This repository: **GPL-2.0** ([LICENSE](LICENSE)), the engine's licence. New source files are
  GPL-2.0-or-later, as doomgeneric's are.
- `toolchain/Dockerfile`: MIT ([toolchain/diskos-tooling.MIT](toolchain/diskos-tooling.MIT)).
- Chocolate Doom's files (GPL-2.0-or-later) keep their upstream headers and `COPYING.md`.
- Freedoom (BSD-3-Clause) is fetched, not committed; its notice goes to the card with the WAD.
  Commercial WADs are the user's own and are never committed or shipped.
- DOOM is a trademark of id Software. This is a port of the GPL source release, not affiliated
  with id Software, Bethesda or FiiO; no logos of theirs are used.
