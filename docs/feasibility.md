# Doom on the SNOWSKY DISC as a V2.73 third-party app: feasibility

Date: 2026-12-19. Analysis only, written before this repository existed: nothing was built or
run, and no player was touched. What has run since is in [plan.md](plan.md#status); where
they differ, the status there wins. Paths without a repository name are snowsky-disc-qemu's.
The vendor material was read for facts only: FiiO's example repository and the
unofficial linuxct SDK have no licence, so none of their code is reused here.

**Tags.** **[V: source]** means verified in a file, a binary (by `readelf`/`objdump`) or a
document read for this report. **[I]** means inferred. "FiiO repo" is
<https://github.com/GoldMinerFangFish/snowsky_disc_third_party_application> (pushed
2026-12-09, no licence). "V2.73 tree" is the read-only copy of the stock V2.73 rootfs that
snowsky-disc-boot's image review leaves in `work/<run>/verified-tree` (never committed). Its
`usr/bin/mq_player` matches the pinned SHA-256 `6e26f341…`, and its
`usr/lib/libdisc_hw.so.1` is `5355c720…`.

## 1. Recommendation in brief

- **Feasible.** The CPU, RAM, display and the app mechanism all fit Doom with room to
  spare. The real constraints are the input (four gesture-coded keys and single-point
  touch), the round 360×360 panel, and audio that the emulator cannot test for a static
  build.
- **Engine:** **doomgeneric** (GPL-2.0, derived from Chocolate Doom). The port adds one
  platform file and a small sound module, as a fork in its own GPL repository, not in
  this MIT repository.
- **Build:** a **static, soft-float, musl** binary from snowsky-disc-boot's
  `disc-native-toolchain` image, used as-is. This ABI already runs on the player.
  Display and input go directly to `/dev/fb0` and `/dev/input/event*`, without
  `libdisc_hw`.
- **Scope:** iteration 1 is video plus input with `-nosound`. Iteration 2 adds sound
  effects at 48 kHz. Iteration 3 adds OPL music after CPU has been measured on a player.
- **Data:** Freedoom (BSD-3-Clause) can ship with the app. `doom1.wad`, `doom.wad` and
  `doom2.wad` are supplied by the user and are never redistributed.
- **Testing:** the emulator's stock-init boot can test install, launch, frames,
  touch/keys, exit and the return to stock. It cannot test audio for a static build,
  timing, real memory or real key-gesture timing.

## 2. Platform facts that drive the design

| Fact | Tag |
|---|---|
| Ingenic X2000, XBurst2, **1.2 GHz** (APLL 1200 MHz). The stock kernel has no cpufreq, so the clock stays at 1.2 GHz. Linux sees 2 CPUs. FPU (FP64, NaN2008) and MSA exist. L1 32+32 KiB, L2 512 KiB. | [V: discfw `docs/HARDWARE.md` l.28–34, <https://github.com/olegantonyan/discfw> (GPL-3.0, read for facts); Lumissil X2000 listing: 1.2 GHz, dual-issue, MIPS32 R5] |
| RAM 128 MiB LPDDR3, 117 MiB visible to Linux. At stock idle, 71 MiB is available; `mq_ui` uses 16 MiB RSS and `mq_player` 9 MiB. Another reading found 55 MB available. No swap. | [V: snowsky-disc-boot `docs/dev/boot/contract.md` ~l.150; the owner's player notes of 2026-12-08] |
| Kernel 4.4.94, glibc 2.29, loader `/lib/ld-linux-mipsn8.so.1`. Stock programs are o32, nan2008, MIPS32r2, hard-float. | [V: `firmware/docs/reports/2.73.md` "Static comparison"; V2.73 tree `lib/`] |
| A hard-float program dies on a taken FPU branch unless its stack is executable. | [V: `emulator/docs/limits.md#fpu-guard`] |
| Static, soft-float, **legacy-NaN** binaries run on the player: `disc-menu` (e_flags `0x1007`) and `flacmp4` (`0x50001007`, "FP ABI: Soft float", no `GNU_STACK` X flag). | [V: `readelf` on `snowsky-disc-boot/build/mips/disc-menu` and on `flacmp4`, a static tool from another of the owner's projects; on-player runs in boot commit `a87ae91` and the owner's player notes of 2026-12-08] |
| The panel is an ST77916, 360×360, round, driven over MIPI DSI in video mode by the DPU at about **60 Hz**. It is **mounted upside down**. | [V: discfw `HARDWARE.md` l.16, 89–91] |
| Touch is a CST816T on `event1`, single point as used by stock: MT tracking ID 0/−1 and `BTN_TOUCH`. Raw coordinates are in framebuffer orientation. | [V: `emulator/docs/touch.md`; discfw `HARDWARE.md` l.18. Single-point capability is [I], from the CST816 family notes] |
| Keys are on `event0` (`x2000_key`), and the kernel classifies the gestures itself (table in §6). | [V: discfw `docs/STOCK_KERNEL.md` "Buttons"; table in the V2.73 `libdisc_hw.so.1` `.rodata` at `0x32e0`] |

**The app mechanism, as shipped in V2.73** [V: V2.73 tree `usr/project/fiio_init.sh` l.36–200;
`research/docs/reports/third-party-apps.md`; FiiO repo `README.en.md` and `docs/*.en.md`]:

- `fiio_init.sh` exports `LD_LIBRARY_PATH=/usr/lib:…`. It checks that the card is mounted,
  that the folder is canonical (`pwd -P`) and that the executable is a regular,
  non-symlink, executable file. It then stops `mq_ui`/`mq_player` (TERM, about 0.5 s,
  KILL) and kills Wi-Fi/BT helpers. After that it does
  `cd "$app_dir"; exec mq_player --app ./<exe> <audio> <power> <long-press>`, with stderr
  appended to `/usr/data/fiio/log/process_failed.txt`. It feeds the watchdog every second
  while the app runs, then restarts stock with `third_party_return`.
- The supervisor `mq_player --app` does `setpgid`, `prctl(PR_SET_PDEATHSIG, SIGKILL)` and
  `execl(path, path, NULL)`. **The app gets no arguments**, and its cwd is the app folder
  [I: disassembly at `0x52dd50–0x52ddb4`].
- The supervisor ends the app when it reads `EV_KEY` code **`0x108` (Power hold)** with
  value 1. It sends `SIGTERM` to the group, polls 10 × 100 ms, then sends `SIGKILL`. **The
  app has about 1 s to clean up** [I: disassembly `0x52dc9c–0x52dd10`, `0x52dfb4`;
  string "App session: power key held, returning to stock UI"]. FiiO's documentation
  describes this as "about three seconds" of holding.
- **Managed audio** prepares `pcm_open(0, 3, 0, {channels 2, rate 48000, period 1920,
  count 2, format 7 = S32_LE})` [V: `objdump` of V2.73 `mq_player` at `0x527840–0x52787c`].
  If the preparation fails, the supervisor goes to its exit path and the app is **not**
  started [I: `bltz` after `jal 0x5275b0` at `0x52da1c`].

**Corrections found while preparing this report:**

- `third-party-apps.md` says app binaries must be nan2008. FiiO's shipped `wooden_fish`
  is a legacy-NaN executable (`0x70001007`, hard-float FP64, no `PT_GNU_STACK`) linked to
  a nan2008 `libdisc_hw.so.1` (`0x70001407`), and FiiO reports that it works [V: `readelf`
  on the FiiO repo's `apps/wooden_fish/*`]. The nan2008 rule applies to shared objects that
  the loader maps (`emulator/docs/emulation.md` l.89–90), not to the main executable.
- `libdisc_hw` touch sleep/wake uses `0x2000ef03` and `0x2000ef04`, not `ef03/ef07`
  [V: `objdump` of `disc_hw_touch_set_awake` at `0x2110–0x2134`]. This agrees with FiiO's
  SDK document and discfw.
- The `libdisc_hw.so.1` in the FiiO repo (`0386…`) is **not** the firmware's copy
  (`5355…`).

## 3. Engine choice (Q1)

| Port | Licence [V: GitHub API / files] | Backend and dependencies | Fit |
|---|---|---|---|
| **doomgeneric** (`ozkl/doomgeneric`, HEAD `e257a09`, 2026-10-11) | GPL-2.0; file headers say "version 2 or later" | Six `DG_*` platform functions; pure C; no SDL needed; 32-bit or 8-bit framebuffer output | **Best.** It is Chocolate-derived (vanilla limits, bug-fixed). `FixedDiv` uses `int64_t` [V: `m_fixed.c`]. `-mb`, `@responsefile` and IWAD search in `.` (`freedoom1/2.wad`, `doom1.wad`) are built in [V: `i_system.c`, `doomgeneric.c`, `d_iwad.c`]. Sound needs our own module, because only an SDL module ships. |
| PureDOOM (`Daivuk/PureDOOM`) | GPL-2.0 | Single header, no libc required. Has an SFX mixer (11025 Hz, 16-bit stereo); music is MIDI events only. | Small and self-contained, but it keeps linuxdoom's **`double` `FixedDiv2`** [V: `PureDOOM.h` l.21225], which means soft-float double division in the renderer. Less maintained. A fallback choice. |
| fbDOOM (`maximevince/fbDOOM`) | No licence file. Headers are GPL-2+; the README keeps the 1997 "non-profit" text. | linuxdoom 1.10 with an fbdev/evdev backend | Close fit technically, but the licence paperwork is unclear. doomgeneric is its cleaner successor. |
| Chocolate Doom 3.1.1 | GPL-2.0 | SDL2, SDL2_mixer (SDL2_net) | SDL2 has no plain-fbdev video driver, so this means porting SDL. Too heavy. **Reuse its `opl/` and `i_oplmusic.c` for music (GPL-2+).** |
| PrBoom+ (archived) / dsda-doom | GPL-2.0 (`prboom2/COPYING`) | SDL2 (+GL) | Boom features are not needed: Freedoom must be vanilla-compatible [V: freedoom `README.adoc` l.125–147]. Too heavy. |
| id-Software/DOOM (linuxdoom-1.10) | GPL-2.0 | X11 plus a separate sound server | Historical base only. |

Freedoom 0.13.0 (2024-01-29; the zip is 24 MB with both IWADs) uses a modified **BSD-3-Clause**
licence [V: `COPYING.adoc`]. It may be bundled if its notice is kept.

## 4. Build (Q2)

### Route A, recommended: static musl, soft-float

The toolchain is snowsky-disc-boot `device/Dockerfile.toolchain`, tagged
`disc-native-toolchain`: musl.cc `mipsel-linux-muslsf-cross`, GCC 11.2.1, pinned by
SHA-256, `CROSS=/opt/mipsel-linux-muslsf-cross/bin/mipsel-linux-muslsf-` [V]. **It fits as
is.** Another of the owner's projects already builds `flacmp4` with it this way [V: its Makefiles].
It is a `linux/amd64` image, so it runs under emulation on Apple silicon.

```sh
docker run --rm --platform linux/amd64 --network none -v "$PWD:/src" -w /src disc-native-toolchain sh -c '
  "${CROSS}gcc" -O2 -march=mips32r2 -msoft-float -fcommon -ffunction-sections -fdata-sections \
    -DNORMALUNIX -DLINUX -D_DEFAULT_SOURCE -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 \
    $(SRC_DOOM minus doomgeneric_xlib.c) doomgeneric_disc.c snd_disc.c \
    -static -Wl,--gc-sections -s -o build/doom'
```

- `-march=mips32r2` is optional. The image defaults to `mips1`/`mips32` [V: e_flags of
  `disc-menu`]. Code built for r2 still links against musl's r1 libc [I].
- **Do not add `-mnan=2008`.** It is irrelevant for soft-float, and ld refuses to mix NaN
  modes with the toolchain's legacy-NaN libc objects [I]. Legacy-NaN static programs are
  proven on the player (§2).
- `-fcommon` is a guard against GCC ≥ 10 `-fno-common` link errors in old Doom globals [I].
- The image produces **static-pie** by default [V: `file` on `flacmp4`/`disc-menu`]. That
  is fine.
- **musl 1.2 has a 64-bit `time_t`.** Do not use `<linux/input.h>`'s `struct
  input_event`. Read 16-byte records instead (`int32 sec, usec; u16 type, code; s32
  value`), as `disc-menu` does [V: `snowsky-disc-boot/device/menu/menu.c` l.67]. Avoid ALSA
  ioctls whose structures contain a `timespec` (`STATUS`, `SYNC_PTR`), because their sizes
  differ from the 4.4 kernel's [I] (see §7).

**Verification** (in the image, then once more with the emulator's ABI tool):

```sh
file build/doom                       # ELF 32-bit LSB … MIPS, MIPS32 rel2, static(-pie)
"${CROSS}readelf" -h build/doom | grep Flags        # o32, mips32r2 (no nan2008: expected)
"${CROSS}readelf" -A build/doom | grep "FP ABI"     # FP ABI: Soft float
"${CROSS}readelf" -lW build/doom | grep -c INTERP   # 0
! "${CROSS}objdump" -d build/doom | grep -qE '\s(bc1[ft]|mtc1|mfc1|lwc1|swc1|ldc1|sdc1)\s'
"${CROSS}nm" build/doom | grep -E '__(add|sub|mul|div)[sd]f3'   # soft-FP helpers: audit callers
python3 -m emulator.runtime.abi check build/doom    # FPU guard (snowsky-disc-qemu)
```

**Expected size:** about 0.5–1 MB stripped [I]. For comparison, `disc-menu` is 366 KB
unstripped and FiiO's LVGL+FreeType `wooden_fish` is 1.8 MB.

### Route B, alternative: dynamic glibc, the way FiiO builds

The flags are `-EL -march=mips32r2 -mhard-float -mfp64 -no-pie
-Wl,--dynamic-linker=/lib/ld-linux-mipsn8.so.1`. Use **no** `.note.GNU-stack`, or
`-Wl,-z,execstack`. Link against the firmware's `/usr/lib/libdisc_hw.so.1` and
`libtinyalsa.so.1`, and check that `readelf -V` lists nothing above `GLIBC_2.29`.

FiiO's toolchain is a wrapper around Debian buster's `gcc-mipsel-linux-gnu` 8 with
Debian's legacy-NaN glibc 2.28 [V: the FiiO repo's `toolchain/bin/mips-linux-gnu-gcc` and
README]. The same packages can come from the Debian archive instead of the unlicensed repo.

| Route B advantages | Route B costs |
|---|---|
| Uses the vendor's validated DAC session (at 48 kHz) and screen helpers. In the emulator, `tinyshim` captures PCM and `fbshim` returns vsync timestamps. | The ABI is hard-float, so the FPU-trap guard depends on the stack flag. The Debian buster toolchain is EOL. It links a binary with no licence into a GPL program (the system-library exception is arguable). It has its own emulator gaps (§10). |

Keep Route B as a later option for audio only.

## 5. Display (Q3)

- **Framebuffer:** 360×360, 32 bpp, line length 1440, `yres_virtual` 1080 (three pages),
  BGRX with red at offset 16, green 8, blue 0 [V: device model in `emulator/shims/fbshim.c`
  and `emulator/docker/qemu/snowsky-disc-devices.patch`; FiiO `main.c` requires 32 bpp and
  `yres_virtual ≥ 720`]. doomgeneric's default 32-bit output (`rgba8888`: red<<16,
  green<<8, blue) is already this byte layout [V: `i_video.c`], so no channel swizzle is
  needed.
- **The 180° rotation is physical**, not an artefact of the emulator's capture. Evidence:
  - FiiO's own app sets `LV_DISP_ROT_180` with `sw_rotate`, and its notes say "rotated
    180°" [V: FiiO `examples/wooden_fish/main.c` l.163–164; `docs/wooden_fish.en.md`];
  - discfw: "The panel is upside down in the player" [V];
  - `disc-menu` writes `row[PANEL-1-x]` on line `PANEL-1-y` [V: `menu.c` l.448–451];
  - `fb2png.py` un-rotates for viewing.

  Write logical pixel (x, y) to `fb[(359−y)·360 + (359−x)]`.
- **Layout on the round panel.** The visible area is a circle of radius 180 [V: FiiO
  notes]. At 1:1, 320×200 is placed at logical (20, 80). Its half-diagonal is 188.7 px, so
  the top and bottom 15 rows lose up to 10 px at each corner, which clips the ends of the
  status bar slightly. Rows within ±85 px of the centre are complete. Fitting the whole
  frame in the circle would need a 0.954× downscale (305×191), which is lossy.
  - **Iteration 1:** 1:1, centred.
  - **Later:** compare `screenblocks 11` (full 320×200 view) plus a compact round HUD in
    the free 80-row bands, and a 4:3 stretch to 320×240 (more clipping).
- **Page flipping:** draw into the back page (0 or 1), then `FBIOPAN_DISPLAY` with
  `yoffset = page·360`, then `FBIO_WAITFORVSYNC` (`0x80044620`). On V2.73 the kernel
  writes a **u64 `CLOCK_MONOTONIC` timestamp**. Accept it only when it is later than a
  clock reading taken before the wait, and retry up to 64 times [V: `2.73.md` bring-up
  item 1; FiiO `fbdev.c`]. **Never write the displayed page**: FiiO disables flushing
  rather than fall back to front-page writes [V: FiiO `fbdev.c` comment].
  - If timestamps never advance (the emulator's static path, §10), fall back to pan-only,
    as `disc-menu` does [V: `menu.c` l.452–460].
  - Use only pages 0 and 1, because the viewer tracks only those [V: qemu patch].
  - Compose the full 360×360 frame in RAM and `memcpy` it into the back page: about
    0.5 MB per frame. Under Route B, `fbshim` only notices frames written by `memcpy`
    [V: `fbshim.c` l.160–170].
  - Doom at 35 Hz on a 60 Hz panel shows uneven frame repeats. That is expected.
- **Panel power.** The UI was lit when the user tapped the icon, so the app normally
  needs no wake call. FiiO's app treats backlight 0 at start as "screen off at handover"
  [V: FiiO `screen_control.c`].
  - At start, read `/sys/class/backlight/backlight/brightness` (range 0–40 on the V2.57
    kernel, per discfw). If it reads 0, send sleep-out `_IO(0xEF,2)` to
    `/dev/lcd_st77916`, write the brightness, then wake touch with `_IO(0xEF,4)` on
    `/dev/cst816t`. Under Route B, use `disc_hw_screen_set(n)` and
    `disc_hw_touch_set_awake(1)` instead.
  - **Never use `FBIOBLANK`.** Powerdown does not come back until a restart [V: discfw
    `STOCK_KERNEL.md` "Screen, touch, backlight"].
  - On exit, pan back to page 0 (FiiO restores the original pan) and leave the screen on.

## 6. Input (Q4)

**What the keys report** [V: `libdisc_hw` table; discfw "Buttons"; `emulator/docs/keys.md`]:

| Key | Single | Double | Hold |
|---|---|---|---|
| Play | `0xfa` | `0x10d` | `0x10c` |
| Vol + | `0xfb` | `0x10a` | `0x107` |
| Vol − | `0xfc` | `0x10b` | `0x106` |
| Power | `0x103` / `0x109` (screen-off / screen-on variants) | — | `0x108` (supervisor exit) |

- **Single and double presses arrive only after the gesture ends**, as a press
  immediately followed by a release. They therefore carry the double-press window as
  latency, so they suit discrete actions only.
- **A hold arrives in real time:** value 1 at detection, repeats about every 40 ms, and
  value 0 at the real release. That makes a hold usable for continuous actions after the
  detection delay. The thresholds were not measured.
- **Touch is single point.** Moving and firing therefore cannot both be done by touch:
  one of them goes to a key hold.

**Reading the devices.**
- Use raw evdev for both devices (Route A): `open(O_RDONLY|O_NONBLOCK)` and pick the
  device by `EVIOCGNAME` (`x2000_key`, `cst816t`), falling back to `event0`/`event1`.
- **Never `EVIOCGRAB` `event0`.** The supervisor must still see `0x108` (FiiO: "apps that
  enable the gesture should share the hardware key device").
- **Drain both devices right after opening them,** and ignore events stamped before start.
  On the player this drops the release of the launching tap. In the emulator it also
  drops replayed history (§10).
- Treat `read()==0` like `EAGAIN`: the emulator's input nodes are regular files.
- Ignore `0x108` in the app. Stock's UI uses it to power off; here the supervisor handles
  it.

**Proposed mapping, iteration 1.** "Logical" coordinates are the user's view, which is
`(359−raw_x, 359−raw_y)`.

| Context | Input | Doom action |
|---|---|---|
| Game | Touch-drag in the view, as a stick anchored at touch-down | Vertical offset gives forward/back (keys past a 12 px dead zone). Horizontal offset gives turning: a proportional `ev_mouse` `data2` posted per tic. Post integer deltas and skip `AccelerateMouse`, which uses `float`. |
| Game | Quick tap in the view (< 200 ms, < 10 px) | Fire, once |
| Game | Tap in the bottom band (logical y ≥ 280) | Use (doors, switches) |
| Game | Tap in the top band (logical y < 80) | Automap toggle |
| Game | Play hold | Continuous fire for as long as the hold lasts |
| Game | Play single / Play double | Use / next weapon (`key_nextweapon` exists [V: `m_controls.c`]) |
| Game | Vol− hold / Vol+ hold | Strafe left / right (real time) |
| Game | Vol+ double / Vol− double | Quicksave (F6) / quickload (F9); confirm with Play |
| Any | Power single | Escape (menu; back) |
| Menu | Vol+ / Vol− single, Play single, top/bottom-half taps, centre tap | Up / down, Enter (also 'y' in prompts), up / down, Enter |

Set always-run in the preset `default.cfg` with `joyb_speed 29`, the vanilla trick that
doomgeneric's `joybspeed` keeps [V: `m_controls.c`]. The menu state comes from Doom's
`menuactive`, which the platform file can read [I].

## 7. Audio (Q5)

**Modes** [V: FiiO SDK documentation; supervisor disassembly]:

- **`self`:** the app does everything. FiiO's documented sequence:
  - `LO3_MUX` = `LI11` on card 0;
  - CS43131 `'M'` ioctls on `/dev/cs43131` and `/dev/cs43131c`: power up, mode 3 then 0
    on both, rate code (1–8, 44.1k–384k), width code 0, attenuation, unmute;
  - keep the left-DAC descriptor open, because closing it cuts power;
  - on exit, close the PCM first and the DAC second.

  FiiO's own acceptance so far covers **48 kHz only**.
- **`managed`:** the supervisor sets the route and the DAC, and keeps them (§2:
  48 kHz, S32_LE, 2 channels, 1920×2 frames). The app only opens `hw:0,3`. It is the
  least code, but FiiO's example uses `self`, so `managed` is less exercised on players
  [I], and it fails in the emulator (§10).

**Format.** Use `hw:0,3`, S32_LE, 2 channels, 48000 Hz [V: discfw "Audio"; managed
preparation]. Rules:
- Never restart a stopped PCM on the same handle. Close and reopen it instead, because of
  the stale-DMA-pointer bug [V: discfw `STOCK_KERNEL.md`].
- Keep the stream fed with silence.
- Start from stock's own period configuration of 1920×2 frames (80 ms), then try smaller.
  The driver accepts only some buffer sizes [V: discfw].
- With static musl, write a minimal raw-ALSA writer (`HW_PARAMS`, `SW_PARAMS`, `PREPARE`,
  `WRITEI_FRAMES`) or a carefully checked static tinyalsa (BSD-3). Avoid `STATUS` and
  `SYNC_PTR` (time64 sizes; status mmap is unlikely on MIPS) [I].

**Sound effects.** Doom's samples are 8-bit unsigned, mostly 11025 Hz. The mixer works in
16.16 fixed point: eight channels, upsampled to 48 kHz, stereo separation, software
volume. Its cost is negligible [I]. Implement doomgeneric's `sound_module_t` and set
`FEATURE_SOUND` [V: doomgeneric README].

**Music.** MUS → OPL through Chocolate Doom 3.1.1's `i_oplmusic.c` and `opl/` (DBOPL,
GPL-2+), with the WAD's `GENMIDI`. Doom, `doom1.wad` and Freedoom ship that lump [I]. Write
a small `opl_disc` driver that renders into the mixer thread.
- DBOPL's runtime path is integer arithmetic; doubles appear only in table setup [I].
  That suits soft-float.
- Float-based synthesizers (TinySoundFont, FluidSynth, Timidity) do not suit soft-float.
- Estimated cost: 3–10 % of one logical CPU [I]. Measure before committing.

**Recommended scope.**

| Iteration | Content | Manifest |
|---|---|---|
| 1 | No sound (`-nosound` in the arguments file) | `audio_mode: "self"`, which also keeps the emulator launch working |
| 2 | Sound effects only | On the player, try `managed` with a 1 kHz tone mode first; fall back to `self` with our own ioctl code |
| 3 | OPL music | Only after timedemo and mixer CPU have been measured |

## 8. Performance and memory (Q6)

- **CPU.** One 1.2 GHz in-order dual-issue MIPS32r5 thread renders vanilla Doom's
  320×200 well beyond its 35 Hz tic rate [I]. Original hardware targets were tens of MHz.
  - Rendering and game logic are fixed-point. doomgeneric's `FixedDiv` uses `int64`; on
    MIPS32 that becomes `__divdi3`, which is integer.
  - The only `float` in its video path is the unused mouse acceleration [V: `i_video.c`
    l.117]. Soft-float therefore costs almost nothing, provided the `nm`/`objdump` audit
    (§4) confirms that no `__*df3` call sits in a per-pixel or per-column path.
  - Converting and rotating to 360×360×4 is about 18 MB/s at 35 fps [I].
  - The second logical CPU can run the audio thread.
- **Memory.** In app mode the stock UI and player are gone; only the supervisor remains.
  So more than the 71 MiB idle figure is available [I]. Expected Doom usage:
  - the zone: doomgeneric defaults to **6 MiB** (`DEFAULT_RAM 6` [V]). Use `-mb 16`, or
    `-mb 24` for Freedoom maps;
  - the WAD directory: the directory is held in the zone, and lumps are read on demand
    with `fseek`/`fread` [V: `w_wad.c`, `w_file_stdc.c`], so WAD size does not drive RAM;
  - code (about 1 MiB), the composition buffer (0.5 MiB) and audio buffers.

  Expected RSS is 20–30 MiB [I].
- **Evidence rule.** qemu timing and RSS are not evidence [V: `limits.md`]. Measure on
  the player: `-timedemo demo1` realtics, and `VmRSS` from `/proc/self/status` logged at
  exit.

## 9. Packaging (Q7)

```text
<card>/apps/doom/            -> /tmp/sdcard/apps/doom/ on the player
├── app.json
├── doom                     static executable (name: A–Z a–z 0–9 . _ -, < 128 chars)
├── icon.png                 own artwork, ≤ 180×180 px, ≤ 256 KiB (no id/Bethesda logos)
├── doom.args                our response file: -iwad freedoom1.wad -mb 16 [-nosound]
├── freedoom1.wad            bundled with Freedoom's COPYING; or the user's doom1/doom/doom2.wad
├── default.cfg              preset controls; the engine rewrites it (configdir ".")
├── .savegame/               created by the engine (doomgeneric: configdir + ".savegame/")
├── doom.log                 our log, truncated at each start
└── COPYING, SOURCE.txt      GPL-2 text and the source location of this exact build
```

```json
{
  "schema_version": 1,
  "name": "Doom",
  "executable": "doom",
  "icon": "icon.png",
  "audio_mode": "self",
  "power_manage": "y",
  "long_press_exit": "y"
}
```

[V: field rules in `third-party-apps.md`; icon limits and the `apps/<name>/` convention in
FiiO `docs/wooden_fish.en.md`]

- **Finding the app folder.** cwd is the app folder (§2). `main()` calls `getcwd()`. It
  builds `argv = {"./doom", "@doom.args"}` when that file exists, because the supervisor
  passes no arguments; doomgeneric's `M_FindResponseFile` expands it [V: `doomgeneric.c`].
  IWAD search already includes `.` [V: `d_iwad.c`].
- **Configuration and saves go on the card, in the app folder.** That is doomgeneric's
  default, `configdir "."` [V: `m_config.c`].
  - Not `/usr/data`: it is the stock partition, with about 58 MiB free, and it survives
    uninstall [V: `contract.md`].
  - Call `fsync` after each save and after writing the configuration, because FAT has no
    journal.
- **Logging.** Keep stderr quiet: it is appended to `/usr/data/fiio/log/process_failed.txt`
  on internal flash. Log to `doom.log` on the card instead.
- **Signals.** Handle `SIGTERM` by setting a flag. Within about 1 s, the main loop saves
  `default.cfg`, closes the PCM and DAC, pans back to page 0 and exits 0.
- **Install.** Browse files → `apps/doom/` → `app.json` → *Install this app?*. Reinstall
  from the same path after a manifest change.

## 10. Testing before a player (Q8)

The **direct boot ignores launch requests**, because it has no `fiio_init.sh` loop. Use the
**stock-init boot** with `FW_VERSION=2.73` (the default), which runs the real V2.73
`fiio_init.sh` [V: `2.73.md`, `stock-init` row]. Use a **disposable `WORK_VOLUME`** and
never the interactive volume. Put the app folder in a scratch card source; `SDCARD_MB`
defaults to content + 32 MiB, and `SDCARD_KEEP=1` keeps saves between setups.

There are two ways to launch:
1. The real flow: install and launch through the viewer, on the home carousel.
2. The shortcut: `guest_run` writes the four lines of `/run/fiio-apps/launch` (path,
   `self`, `y`, `y`). The shell checks only the path, the card and the executable bit
   [V: `fiio_init.sh`].

| Area | In the emulator | Tag |
|---|---|---|
| Static binary, framebuffer | Patched qemu answers `FBIOGET_V/FSCREENINFO`. `FBIOPAN_DISPLAY` publishes `emu/fb-live` and `emu/fb-flush`, so the viewer shows the app. | [V: qemu patch l.162–214] |
| **vsync** | For static programs, `FBIO_WAITFORVSYNC` falls into "accepted, returns 0" **without a timestamp**, so FiiO-style waits fail after 64 tries. The Doom port must fall back to pan-only. `fbshim` (dynamic programs) writes the timestamp. | [V: qemu patch l.216; `fbshim.c` l.222–229] |
| Input | Viewer touch and keys append to `event1`/`event0`. Static readers get correct `EVIOCGNAME`. **Under `fbshim`, every `EVIOCGNAME` answers `x2000_key`**, so a dynamic app cannot find `cst816t` by name; fall back to the path. | [V: qemu patch l.235, 271; `fbshim.c` l.211] |
| **Input replay** | Fixed in `97a070c` (snowsky-disc-qemu #87): an opened input device starts at its end. Before it, the player restarted after an app replayed the session's `0xfa` presses and crashed in a loop. `scripts/guest.py` refuses an older emulator. | [V: `2.73.md` "A replayed Play key…"] |
| Long-press exit | The viewer turns a Power hold into a guest power-off, and the raw `0x108` code is blocked in its API. Test the exit by deliberately appending a single `0x108` value-1 event inside the container while only the supervisor and Doom run, or by `kill -TERM` to the app group with `guest_run`. | [V: `keys.md`; `emulator/runtime/keys.py` l.177] |
| Audio, static | **Not testable.** There is no `/dev/snd`, and `tinyshim` is preload-only. Use `-nosound`. | [V: `stock-init.md` "Static programs"] |
| Audio, dynamic (Route B) | `tinyshim` covers `pcm_*` but not `mixer_*`. CS43131 control ioctls pass through to `ENOTTY` (only attenuation is mirrored). `libdisc_hw_audio_open` and **managed preparation are expected to fail**, and managed preparation aborts the launch. | [I, from `tinyshim.c`/`fbshim.c` and `0x52da1c`] |
| Backlight | Only `/sys/bus/platform/drivers/pwm-backlight/…/brightness` is stubbed, not `/sys/class/backlight/backlight/*` (used by `libdisc_hw` and by our wake check). Tolerate its absence. | [V: `15_controls.sh`; grep] |
| ABI checks | `guest_run` refuses hard-float programs with a non-executable stack. Stock-init scans only `/opt` and `/usr/data`, **not the card**, so run `python3 -m emulator.runtime.abi check` in the build. Running FiiO-style legacy-NaN FP64 binaries under the image's qemu is **unverified**. | [V: `limits.md`] |
| Not modelled | CPU speed and timing, real RSS, panel tearing, real key-gesture thresholds (the viewer uses its own 280/650 ms), multi-touch, card speed, power loss on FAT. | [V: `limits.md`, `keys.md`] |

**Firmware-free work that can be done first:**
- host unit tests of the platform logic: rotation and letterbox mapping, the touch-stick
  state machine, the gesture-to-key table, `event32` parsing;
- a headless smoke test: run `-timedemo demo1` under the image's `qemu-mipsel-static`
  with a dummy video backend. This tests function, not timing.

**Proposed scenario `CI_SCENARIO=app`.** It uses a generated tiny app (later Doom with
Freedoom) and checks, in order:
- install;
- launch;
- the first frame comes from the app's PID;
- touch and keys reach it;
- menu Quit and `SIGTERM` both end with `third_party_return` and the stock UI ready;
- a crash also returns to stock.

## 11. Risks and open questions (Q9)

| # | Risk or question | How to settle it |
|---|---|---|
| 1 | The time64 struct mismatch under musl (input events, ALSA `timespec` ioctls) | `event32` for input (proven in `disc-menu`). Audio: a tone test on the player, checking `WRITEI_FRAMES` progress and the absence of `EINVAL`/`ENOTTY` in `doom.log`. |
| 2 | Backlight or panel state at handover | Log the brightness at start on the player; wake only when it is 0. |
| 3 | V2.73 vsync semantics (does the timestamp advance? is the interval about 16.7 ms?) | Log 100 timestamps on the player; check visually for tearing with page flips. |
| 4 | Key thresholds: hold detection, double window, single latency | A key-test overlay that logs `CLOCK_MONOTONIC` per event on the player. Then tune the mapping. |
| 5 | Is touch truly single-point? (`ABS_MT_SLOT` > 0 ever?) | Log the `EVIOCGABS(ABS_MT_SLOT)` range and raw events with two fingers. |
| 6 | The 1 s `SIGTERM` grace | Measure config save time; save the configuration on every menu change as well. |
| 7 | `managed` audio on a player (untested by FiiO's example; abort-on-failure) | Tone mode with `managed`; otherwise `self` with our ioctls or Route B. |
| 8 | Rates other than 48 kHz | Use 48 kHz only. |
| 9 | Zone size for Freedoom (`Z_Malloc` failure) | Run all maps with `-mb 16`, raising to 24, on host and on the player. |
| 10 | Real frame rate and OPL cost | `-timedemo` on the player; profile with and without the mixer and OPL. |
| 11 | Hidden soft-float in hot paths | The `nm`/`objdump` audit and a host profile with `-msoft-float`-like counts. |
| 12 | Unaligned accesses (slow kernel fix-ups on MIPS; qemu may differ) | `-Wcast-align` review of the WAD/`memio` paths; on the player, `dmesg` (if ADB works) after a timedemo. |
| 13 | Save corruption on FAT after power loss | `fsync`; write to a temp file and rename for `default.cfg`. Accept the risk for saves. |
| 14 | `/usr/data` log growth from stderr | Keep stderr quiet; check `process_failed.txt` size after a session. |
| 15 | ADB during an app (the gadget belongs to `mq_ui`, and `power_manage y` switches USB-C to sink) | Owner test: enable ADB, launch an app, check `adb devices`. ADB is not needed for the plan. |
| 16 | No idle power-off and an always-on screen in app mode (battery) | Power single toggles pause plus screen-off via the `0xEF` sleep ioctls in a later iteration. |
| 17 | GPL compliance | Publish the fork's source, ship `COPYING` plus a source note, keep Freedoom's notice, do not bundle `libdisc_hw` or commercial WADs. |
| 18 | USB keyboard over OTG (the kernel has HID/evdev) | Out of scope. It would need `power_manage: "n"` and host-role control [V: discfw "USB host"]. |

## 12. Step plan: first build to first frame on the player (Q10)

Each step lists its check.

1. **Fork and host build.** A new GPL-2 repository with doomgeneric `e257a09`, plus
   `doomgeneric_disc.c`, `Makefile.disc` and a host build of the same platform code with a
   file-backed framebuffer.
   *Check:* the host build loads `freedoom1.wad` and writes a 360×360 BGRX dump. A unit
   test shows that logical (0,0) is stored at `fb[359·360+359]`.
2. **Static MIPS build** in `disc-native-toolchain` (§4).
   *Check:* the §4 verification block passes: soft float, no FPU opcodes, no `INTERP`,
   `abi check` OK, size recorded.
3. **Headless smoke under qemu-user.** `doom -iwad freedoom1.wad -nosound -timedemo demo1`
   with `DISC_HEADLESS=1`.
   *Check:* the timedemo completes, exit code 0, no `I_Error`.
4. **Emulator, stock-init, launch shortcut.** A disposable volume, the app on the card, and
   the launch request written with `guest_run`.
   *Check:* `process_failed.txt` holds only our exit line; the viewer shows the title
   screen **right side up**; `emu/fb-flush` names Doom's PID; the vsync fallback is noted
   in `doom.log`.
5. **Emulator input and exit.** Viewer taps and keys, then menu Quit, then
   `SIGTERM`-to-group.
   *Check:* the controls behave as in §6; `default.cfg` is saved; `third_party_return`
   brings back the stock UI.
6. **Emulator UI flow.** Browse files → `app.json` → Install → home carousel → launch.
   *Check:* the install record is in `/usr/data/fiio/third_party_apps.json`; the icon is
   shown; the launch matches step 4.
7. **Player, first frame** (owner). Copy `apps/doom/` to the card through stock USB
   storage, install, launch.
   *Check:* the title screen is upright and centred; `doom.log` shows the framebuffer
   geometry, advancing vsync timestamps and the backlight value; holding Power returns to
   stock within about 3 s; the menu Quit returns to stock.
8. **Player, measurement.** `doom.args` with `-timedemo demo1`, plus a key and touch log
   mode.
   *Check:* fps and `VmRSS` are recorded; gesture thresholds are measured; the mapping
   is adjusted.
9. **Then, sound effects** (tone mode first), **then OPL music**, each repeated in the
   emulator (silent) and on the player.

## Sources

- snowsky-disc-qemu:
  - `research/docs/reports/third-party-apps.md`;
  - `firmware/docs/reports/2.73.md`;
  - `emulator/docs/{limits,keys,audio,stock-init,touch,emulation,environment,media-library}.md`;
  - `emulator/runtime/{fb2png,keys}.py`;
  - `emulator/shims/{fbshim,tinyshim}.c`;
  - `emulator/docker/qemu/snowsky-disc-devices.patch`;
  - `emulator/scripts/{10_setup_env,15_controls}.sh`;
  - `97a070c` (#87, input devices start at their end).
- snowsky-disc-boot: `device/Dockerfile.toolchain`, `device/menu/menu.c`,
  `docs/dev/boot/contract.md`, `build/mips/disc-menu`, and the V2.73 tree under `work/`
  (read-only).
- FiiO example (facts only): `README.en.md`, `docs/disc_hardware_sdk.en.md`,
  `docs/wooden_fish.en.md`, `include/disc_hw.h` (signatures), `examples/wooden_fish/*`,
  `third_party/lv_drivers/display/fbdev.c`, `toolchain/bin/mips-linux-gnu-gcc`,
  `apps/wooden_fish/*` (`readelf` only).
- linuxct/snowsky-disc-sdk `8bee464` (facts only): hard-float FP64 nan2008 dynamic builds.
  Its Makefile fetches firmware files from a mirror; not used and not recommended.
- discfw (GPL-3.0, facts): `docs/HARDWARE.md`, `docs/STOCK_KERNEL.md`.
- Engines and data:
  - ozkl/doomgeneric (`README.md`, `doomgeneric/*.c`);
  - Daivuk/PureDOOM (`README.md`, `PureDOOM.h`);
  - maximevince/fbDOOM (`README.TXT`, file headers);
  - chocolate-doom/chocolate-doom 3.1.1;
  - coelckers/prboom-plus and dsda-org/dsda-doom (`prboom2/COPYING`);
  - id-Software/DOOM;
  - freedoom/freedoom (`COPYING.adoc`, `README.adoc`, release v0.13.0).
- X2000 specification: [CNX Software](https://www.cnx-software.com/2020/07/12/ingenic-x2000-iot-application-processor-combines-32-bit-mips-xburst-2-cores-with-xburst-0-real-time-core/),
  [DigiKey X2000 listing](https://www.digikey.com/en/products/detail/lumissil-microsystems/X2000/14318930).
- CST816 family: [CST816S datasheet (Waveshare)](https://files.waveshare.com/upload/5/51/CST816S_Datasheet_EN.pdf),
  [RIOT cst816s driver notes](https://doc.riot-os.org/group__drivers__cst816s.html).
- qemu v7.2.0 `linux-user/mips/{target_elf.h,cpu_loop.c}`, `target/mips/cpu-defs.c.inc`:
  for 32r2 the CPU model is always 24Kf, and the NaN-mode check is on the executable's
  e_flags. How the emulator's qemu runs stock nan2008 binaries on that model was not
  traced; it does run them.
