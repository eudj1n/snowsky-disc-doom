# Sound

Doom's sound effects and its music play through the player's own output path, at 48 kHz. The
music is an emulated OPL (AdLib) chip, as most players heard Doom in 1993. The reasoning behind
this design is in [feasibility §7](feasibility.md#7-audio-q5).

## How it works

- **`src/disc_audio.c`: the output.**
  - It is a minimal ALSA writer on raw ioctls to `/dev/snd/pcmC0D3p` (`hw:0,3`, I2S3): S32_LE,
    2 channels, 48 kHz, two 1920-frame periods (stock's own, 80 ms).
  - It uses only `HW_PARAMS`, `SW_PARAMS`, `PREPARE`, `WRITEI_FRAMES` and `DROP`. None of them
    carries a time type, so musl's 64-bit `time_t` does not change their layout on the
    4.4 kernel.
  - After an underrun it closes the PCM and opens it again: stock's kernel must not restart
    a stopped PCM on the same handle.
  - **`self` mode prepares the output first,** in the same order as stock's supervisor does
    for `managed` apps. The sequence comes from snowsky-disc-qemu's
    [third-party apps report](https://github.com/eudj1n/snowsky-disc-qemu/blob/2.x/research/docs/reports/third-party-apps.md#audio-preparation--static-2026-12-19),
    `e52b3e2`, and the code is our own:
    1. the mixer: `LO3_MUX` = `LI11` (item 12, DMA3 → I2S3), by raw control ioctls; the
       control is found by name, else from the list, and item 12 must be named `LI11`;
    2. both DACs open: `/dev/cs43131` (left; opening it powers both up) and `/dev/cs43131c`;
    3. 14 ioctls: power up, mode 3 then 0 on each, rate code 2 (48 kHz), width 0 (32-bit),
       four attenuation writes, unmute.

    The left descriptor stays open until the PCM has closed, because closing it powers both
    DACs down.
  - **Attenuation:** stock's `managed` value is 72, which is −36 dB at 0.5 dB a step
    (inferred). `self` mode uses 72 unless Doom's `-dacatt <0..255>` says otherwise (lower is
    louder).
  - The ioctl numbers are checked at compile time against the ones stock's tinyalsa sends, so
    a header with another layout fails the build.
  - On a host it writes a WAV file instead, at the real-time pace.
- **`src/i_sound_disc.c`: doomgeneric's sound module.**
  - A thread mixes up to 16 channels of Doom's 8-bit DMX samples, resampled from 11 kHz with
    linear interpolation, with Doom's volume and stereo separation. Everything is integer
    arithmetic. The cursor is 64-bit 16.16, so effects longer than 65 536 samples end (Freedoom's
    two games have six; before v0.1.1 they repeated until their channel was reused).
  - The effects are scaled by `-sfxgain` (0–100, default 50), the music by `-musicgain`
    (0–400, default 100), and the mix is written a period at a time.
  - If there is no output (as in the emulator), the game runs silent, music included.
  - If the output fails later, the thread goes on without it: the effects end, and the music's
    clock runs silently, so nothing waits for it ("effects and music go silent" in `doom.log`).
  - At exit the mixer stops within 300 ms, then the PCM closes, then the DAC.
- **Music: Chocolate Doom 3.1.1's OPL player** ([third_party/chocolate-doom](../third_party/chocolate-doom/README.md)).
  - `i_oplmusic.c` turns the WAD's MUS lumps (through MIDI) into OPL register writes with the
    WAD's `GENMIDI` instruments, copying DMX's quirks. Nuked OPL3 emulates the chip.
  - `src/opl_disc.c` is the OPL driver: the mixer thread renders the chip at 48 kHz into each
    period and runs the music's timed events at their exact sample. Each music operation from
    the game thread (a song's start or stop, a volume change, a pause) holds the chip's lock
    throughout, so a render never lands between a register's selection and its value.
  - Doom's music module (`DG_music_module` in `src/i_sound_disc.c`) passes everything to it.
    doomgeneric calls that module even after a failed start, so each entry checks first.
  - The music needs the effects' mixer: with no output, or `-nosfx`, there is no music
    ("music: none" in `doom.log`). `-nomusic` turns it off.
  - Each song is written to `/tmp/doom.mid` for the MIDI reader, then removed (upstream's way).
- **`tools/tonetest/tonetest.c`: the first check on a player.** It plays at −18 dBFS, and
  the DACs then attenuate by 36 dB in both modes:
  1 s of silence; 1 kHz in the **left** ear for 1 s; 1 kHz in the **right** ear for 1 s;
  500 Hz in **both** for 1 s, with half a second of silence between the tones.
  - The screen shows the state: blue while starting, green while playing, grey when done, red on
    a failure.
  - `tonetest.log` records each step, the PCM's parameters, and how long each part took.
    That shows the device's real pace.

## Checks so far

| Date | What | Result |
|---|---|---|
| 2026-12-19 | `tonetest out.wav` under qemu-user | the parts in order and on the right channels; −18 dBFS peak (sine RMS −21 dB); 5.5 s of audio in 5.5 s |
| 2026-12-19 | Doom's title demo, 25 s, `-wavout` (`scripts/smoke.sh`) | effects from about 6 s, panned left and right; peak −7.9 dBFS at gain 50; SIGTERM closed the file cleanly |
| 2026-12-19 | Emulator (stock V2.73 guest, `18a3473`) | no `/dev/snd` for a static app: `tonetest` red, exit 1; Doom plays silent. A `managed` launch fails before the app: the supervisor "cannot open x2000 mixer" |
| 2026-12-19 | `self` preparation without devices (qemu-user) | stops at `/dev/snd/controlC0` and reports it; `managed` goes straight to the PCM. The ioctl numbers match stock's at compile time |
| 2026-12-19 | **`tonetest` on the player, `managed`** | heard as written, per the owner: 1 kHz left, then right, then 500 Hz in both. `FIIO_APP_AUDIO_MODE=managed`; hw_params 48000 Hz, 2 ch, period 1920, buffer 3840; each 1 s part took 1.000 s; closed cleanly |
| 2026-12-19 | **`tonetest-self` on the player, `self`** | the same sound. `FIIO_APP_AUDIO_MODE` unset; `LO3_MUX` (numid 20) set to `LI11`; the 14 DAC ioctls passed ("DACs ready: 48 kHz, 32-bit, attenuation 72"); the same timings; closed cleanly |
| 2026-12-19 | Doom's mixer and frame statistics, 30 s title demo with `-wavout` (qemu-user) | a line from each every 10 s; up to 8 channels at once; the mix as before (peak −8.0 dBFS). Host figures only: the player's are what count |
| 2026-12-19 | **Doom with sound on the player** (`self`, gain 50, attenuation 72) | works, per the owner. The mixer took 0.3–0.7% of one core, up to 8 channels; the whole game 12–16% at 35 fps; no underruns; menu Quit closed the audio cleanly |
| 2026-12-19 | Music, 40 s title demo with `-wavout` (qemu-user) | "OPL_Init: Using driver 'disc'"; the title's music, then the demo's level music with the effects over it, no gaps. Music alone at `-musicgain 100`: about −31 dBFS RMS, the effects about −25; peak of the mix −8.1 dBFS. The mixer's CPU went from 0.7% to 15–16% of one core under qemu, so Nuked OPL3 is now most of its work; on the player that may be roughly double (the game thread runs about twice as slow there as under qemu) |
| 2026-12-19 | **Music on the player**, Doom and Doom II (`8f488d7`) | works, per the owner. The mixer took 30% of one core with Nuked OPL3 (0.3–0.7% without music), the whole game 41–44%; 35 fps held; no underruns |
| 2026-12-19 | Music with no output (qemu-user, `-timedemo`) | "music: no mixer running, so no OPL", "music: none"; the timedemo as before (319 realtics) |
| 2026-12-23 | v0.1.1 sound fixes: host tests (`tests/host/test_sound.c`), each fix reverted in turn | the 65 536 boundary and Freedoom's six long effects end on time; a music operation holds the chip; a tempo change after a pause keeps the time left; a failed thread start leaves no mixer and no wait; a failed output keeps the music's clock. Each test fails with its fix reverted; UBSan stops the old negative shift |
| 2026-12-23 | The same 40 s title demo with `-wavout`, before and after the fixes (qemu-user) | the same levels: music alone −31.1 / −31.0 dB RMS, the mix −24.8 / −24.2 dB (L / R) in both, peak −6.9 / −6.8 dBFS; the mixer 15.4 / 16.0% of one core |

Listen to the mix: `scripts/smoke.sh <qemu checkout> -- -iwad /doom/wad/freedoom1.wad -mb 16
-wavout /out/doom.wav` with `TERM_AFTER=25`. Then open `work/smoke/doom.wav`, or print its levels
with `scripts/wavstat.py work/smoke/doom.wav`.

## On the player (the owner)

`make card-checks` adds two folders with the same program in different audio modes:
- **`apps/tonetest/`: `managed`.** The supervisor sets the route and the DAC, and the app only
  writes the PCM. Try this one first.
- **`apps/tonetest-self/`: `self`.** The app sets the route and prepares the DACs itself.
  Both should sound the same.

Install each from Browse files, then start it. The tone is at −18 dBFS and the DACs attenuate
by 36 dB, which should be quiet. That figure is inferred from the datasheet, so **start with
the earphones near the ears, not in them.**

What to report:
- what was heard: left, right, both; clicks or crackle;
- the screen's colours;
- both `tonetest.log` files, read over USB storage.

Both modes work on the player (above). Doom's `app.json` stays `self`: if the preparation ever
fails, the game still starts, silent, whereas a `managed` app does not start at all.

**Doom with sound.** Every 10 s `doom.log` gets two lines:
- `sound: mixer cpu X%, up to N channels`: the mixer thread's CPU time against the audio it
  wrote, and the most channels that played at once;
- `disc: F frames, T tics in W ms: X fps, cpu Y%`: frames shown, game tics run, and the whole
  process's CPU time (all threads; 100% is one core).

`audio: WRITEI_FRAMES: Broken pipe` means an underrun; the mixer reopens the PCM and goes on.
To change the loudness, add `-sfxgain <percent>` (default 50) or `-dacatt <0..255>` (half-dB
steps, default 72; lower is louder) to `doom.args`.

## Next

1. **Music's cost:** Nuked OPL3 takes 30% of one core on the player, which it can spare (35 fps
   held, no underruns). For battery life, Chocolate Doom 2.3's DBOPL is the lighter emulator,
   if the difference turns out to matter.
2. **Lower latency:** smaller periods, if the driver accepts them.
3. **The emulator:** a static app gets no sound there, and a `managed` app does not start
   without `/dev/snd/controlC0`. Modelling both would belong in snowsky-disc-qemu.
