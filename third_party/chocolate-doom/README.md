# Chocolate Doom: OPL music

From [Chocolate Doom](https://github.com/chocolate-doom/chocolate-doom) **3.1.1**, tag
`chocolate-doom-3.1.1`, commit `410d96855b5df5410ff591a90efeafa889119224`. The files are as
upstream has them; `COPYING.md` is upstream's GPL-2.0 text. Every file here says "version 2 of
the License, or (at your option) any later version".

| File | What |
|---|---|
| `src/i_oplmusic.c` | The OPL music player: MIDI events to OPL voices with the WAD's `GENMIDI` instruments, as DMX did |
| `src/midifile.c`, `src/midifile.h` | The MIDI file reader |
| `opl/opl.c`, `opl/opl.h`, `opl/opl_internal.h` | The OPL library: drivers, detection, register writes |
| `opl/opl_queue.c`, `opl/opl_queue.h` | Its timed callback queue |
| `opl/opl3.c`, `opl/opl3.h` | Nuked OPL3 1.8 (Alexey Khokholov), the chip's emulation |

Not taken: `opl/opl_sdl.c` and the hardware drivers. `src/opl_disc.c` is our driver in their
place (it defines `opl_sdl_driver`, the name `opl.c` lists). `src/compat/choco3.h` and
`src/compat/SDL.h` supply what these files take from Chocolate Doom 3's headers and from SDL.

Change nothing here; if a change cannot be avoided, list it in a `LOCAL-CHANGES.md` beside this
file, as for doomgeneric.

SHA-256 at import (2026-12-19):

```text
599a3513dbc7f71873f9e1ad2833c776f179d06591c5f6978dcec52ff8ae9ac6  src/i_oplmusic.c
17c83a9b306c919334dda009f966af0f2d6daeb5687419b3099c5cb821ac4609  src/midifile.c
6df63dc0eb22cdb4082caf342ab68bc24d1c8b3e21de22396d8cc806a6d7d13b  src/midifile.h
b13e3b8be9247c8b4d563d8d7fb791464e6d0668af1c2276789000a129ed0fe0  opl/opl_internal.h
6bad487968bec7cd66732cc3751071e57c228a558496c2c0d5d23221b3534664  opl/opl_queue.c
1fdc0259467f6801457ba1adbd5943eb335ee6ba34a7944808deeaf24952ba49  opl/opl_queue.h
f6b798d16a65d2a20cd6eeefd5b214fe919ad709976511ed90e8a4e1cf1c78ea  opl/opl.c
82133cff253a2fcce4feee87e0820bf962e7fced247d9920a2cda74196d68315  opl/opl.h
879237b086d3c6533816f167f81017e3f785f366ef45cb93186475c127d534a7  opl/opl3.c
de85ea1afe034d5461e9bb7518e569c5cbc5da59133f49242916dc68d70f4e11  opl/opl3.h
```
