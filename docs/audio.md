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
  - `self` mode prepares the DAC first. That code is not written yet: stock's sequence is
    being read from the firmware. Until then `self` opens the PCM with the DAC as it was.
  - On a host it writes a WAV file instead, at the real-time pace.
- **`src/i_sound_disc.c`: doomgeneric's sound module.**
  - A thread mixes up to 16 channels of Doom's 8-bit DMX samples, resampled from 11 kHz with
    linear interpolation, with Doom's volume and stereo separation. Everything is integer
    arithmetic.
  - The mix is scaled by `-sfxgain` (0–100, default 50) and written a period at a time.
  - If there is no output (as in the emulator), the game runs silent.
  - At exit the mixer stops within 300 ms, then the PCM closes, then the DAC.
  - The music module does nothing.
- **`tools/tonetest/tonetest.c`: the first check on a player.** It plays, at −30 dBFS:
  1 s of silence; 1 kHz in the **left** ear for 1 s; 1 kHz in the **right** ear for 1 s;
  500 Hz in **both** for 1 s, with half a second of silence between the tones.
  - The screen shows the state: blue while starting, green while playing, grey when done, red on
    a failure.
  - `tonetest.log` records each step, the PCM's parameters, and how long each part took.
    That shows the device's real pace.

## Checks so far

| Date | What | Result |
|---|---|---|
| 2026-12-19 | `tonetest out.wav` under qemu-user | the parts in order and on the right channels; −30 dBFS peak (sine RMS −33 dB); 5.5 s of audio in 5.5 s |
| 2026-12-19 | Doom's title demo, 25 s, `-wavout` (`scripts/smoke.sh`) | effects from about 6 s, panned left and right; peak −7.9 dBFS at gain 50; SIGTERM closed the file cleanly |
| 2026-12-19 | Emulator (stock V2.73 guest, `18a3473`) | no `/dev/snd` for a static app: `tonetest` red, exit 1; Doom plays silent. A `managed` launch fails before the app: the supervisor "cannot open x2000 mixer" |

Listen to the mix: `scripts/smoke.sh <qemu checkout> -- -iwad /doom/wad/freedoom1.wad -mb 16
-wavout /out/doom.wav` with `TERM_AFTER=25`. Then open `work/smoke/doom.wav`, or print its levels
with `scripts/wavstat.py work/smoke/doom.wav`.

## On the player (the owner)

`make card` gives two folders with the same program in different audio modes:
- **`apps/tonetest/`: `managed`.** The supervisor sets the route and the DAC, and the app only
  writes the PCM. Try this one first.
- **`apps/tonetest-self/`: `self`.** The app would prepare the DAC itself. That code is not
  written yet, so silence is the expected result for now. The log is still useful.

Install each from Browse files, then start it. The level is low (−30 dBFS), but the DAC's
attenuation in `managed` mode is the supervisor's. **Start with the earphones near the ears,
not in them.**

What to report:
- what was heard: left, right, both; clicks or crackle;
- the screen's colours;
- both `tonetest.log` files, read over USB storage.

Doom's `app.json` stays `self` until then. A `managed` app does not start at all if the
supervisor cannot prepare the output, whereas `self` plays silent at worst.

## Next

1. **`self` mode's DAC preparation,** from stock's sequence (mixer `LO3_MUX` = `LI11`, then the
   CS43131 ioctls), written by us from the documented facts.
2. **The mode for Doom,** from the player's results.
3. **Music:** Chocolate Doom's `i_oplmusic.c` and `opl/` (DBOPL, GPL-2+) with the WAD's
   `GENMIDI`, rendered into the same mixer. This comes after a timedemo and the mixer's CPU
   have been measured on the player.
4. **Lower latency:** smaller periods, if the driver accepts them.
