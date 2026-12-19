# Sound

Doom's sound effects play through the player's own output path, at 48 kHz. Music is not
played yet. The reasoning behind this design is in [feasibility §7](feasibility.md#7-audio-q5).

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
    arithmetic.
  - The mix is scaled by `-sfxgain` (0–100, default 50) and written a period at a time.
  - If there is no output (as in the emulator), the game runs silent.
  - At exit the mixer stops within 300 ms, then the PCM closes, then the DAC.
  - The music module does nothing.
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
| 2026-12-19 | `self` preparation without devices (qemu-user) | stops at `/dev/snd/controlC0` and reports it; `managed` goes straight to the PCM. The ioctl numbers match stock's at compile time. The sequence itself has run only on paper so far |

Listen to the mix: `scripts/smoke.sh <qemu checkout> -- -iwad /doom/wad/freedoom1.wad -mb 16
-wavout /out/doom.wav` with `TERM_AFTER=25`. Then open `work/smoke/doom.wav`, or print its levels
with `scripts/wavstat.py work/smoke/doom.wav`.

## On the player (the owner)

`make card` gives two folders with the same program in different audio modes:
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

Doom's `app.json` is `self`: if the preparation fails, the game still starts, silent, whereas
a `managed` app does not start at all. The player's results will show whether that holds.

## Next

1. **`tonetest` on the player,** in both modes; then Doom with sound.
2. **Music:** Chocolate Doom's `i_oplmusic.c` and `opl/` (DBOPL, GPL-2+) with the WAD's
   `GENMIDI`, rendered into the same mixer. This comes after a timedemo and the mixer's CPU
   have been measured on the player.
3. **Lower latency:** smaller periods, if the driver accepts them.
4. **The emulator:** a static app gets no sound there, and a `managed` app does not start
   without `/dev/snd/controlC0`. Modelling both would belong in snowsky-disc-qemu.
