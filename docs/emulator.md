# Trying apps in the emulator

snowsky-disc-qemu (the sibling checkout `~/IdeaProjects/snowsky-disc-qemu`) runs FiiO's V2.73 firmware under qemu-user.
Only its **stock-init boot** runs FiiO's own `fiio_init.sh`, the script that launches
third-party apps. `scripts/guest.py` gives a disposable guest of that kind:
- its own Compose project, container and work volume;
- no ports except the viewer's (`127.0.0.1:18080` by default);
- `dist/card/` as its microSD.

## What it needs

- **A clean snowsky-disc-qemu checkout at or after `18a3473`.** From `97a070c` an opened input
  device starts at its end (before it, V2.73's player replayed old keys and crashed in a loop
  after an app). From `18a3473` the app supervisor's charger requests and Power-key listener
  work, so apps run with `power_manage` and `long_press_exit` on. A git worktree keeps it
  apart from your working copy: `git -C ../snowsky-disc-qemu worktree add --detach /some/dir 18a3473`.
- **Its image, under that revision's tag:**
  `docker build -t snowsky-disc-qemu-ci:18a3473 /some/dir/emulator/docker`.
- **The firmware's `main_os/ota_v273` folder,** which the owner supplies. It is never
  committed, and its download link is never written down.

## A session

```sh
make card card-checks                             # the games and the check apps, as the card
python3 scripts/guest.py up --reference /some/dir --ota <…/main_os/ota_v273>   # extract + set up
python3 scripts/guest.py power on                 # stock boots to the home screen (~30 s)
python3 scripts/guest.py launch apps/fbtest/fbtest
python3 scripts/guest.py shot fbtest              # work/shots/fbtest.png, the live buffer
python3 scripts/guest.py key play single          # play, volume_up, volume_down; single, double; power single
python3 scripts/guest.py key volume_down hold --seconds 1   # a hold: 1, a repeat every 40 ms, 0 (and play)
python3 scripts/guest.py term doom                # SIGTERM to the app, the first step of a Power hold
python3 scripts/guest.py power-hold doom          # Power hold (0x108): the supervisor ends the app
python3 scripts/guest.py tap 60 60                # where it is seen on the screen, 0..359; --hold S
python3 scripts/guest.py drag 180 200 180 130 --hold 1.5   # a drag, then held at its end
python3 scripts/guest.py read apps/fbtest/fbtest.log
python3 scripts/guest.py log                      # stock's process_failed.txt: exits, restarts
python3 scripts/guest.py view                     # live viewer at http://localhost:18080
python3 scripts/guest.py power off && make card card-checks && python3 scripts/guest.py card   # new card
python3 scripts/guest.py down
```

- **`launch` writes the request stock's UI writes:** `/run/fiio-apps/launch`, four lines
  (executable path on the card, audio mode, power management, long-press exit).
- **Stock checks before it starts the app:** the card is mounted, the folder is canonical, and
  the file is executable.
- **Handover:** stock stops its UI and player, then runs `mq_player --app ./<exe>` in the app's
  folder.
- **When the app ends,** stock logs "Third-party app exited (<status>)" and starts its UI and
  player again.
- **`card` keeps the card folder** and replaces only its contents: the container's bind mount
  holds that directory, and a new one at the same path stays invisible to it (the guest then
  boots with no card).

Without a guest, `scripts/smoke.sh <snowsky-disc-qemu checkout>` runs `build/mips/doom` under
the image's `qemu-mipsel-static`, with plain files for the framebuffer and input devices:
`-timedemo demo1` by default, or `-- <arguments>`; `TERM_AFTER=<s>` sends SIGTERM. It writes
`work/smoke/doom.log` and the framebuffer's pages as PNG.

`launch` defaults to `--power-manage y --long-press-exit y`, as our `app.json` files say. The
install flow through the UI (Browse files → `app.json` → Install → home screen) has not been
tried here.

**`power-hold` writes one `0x108` event** to `event0`, as the player's kernel does on a Power
hold. The supervisor then sends SIGTERM to the app and returns to stock. Stock's own UI takes
`0x108` for a power-off, so the command refuses unless the app runs and stock's UI does not.

## Gaps

### Fixed in snowsky-disc-qemu `18a3473` (#88)

Found 2026-12-19 with `fbtest`; both made the supervisor exit 1:
1. **`power_manage: y`.** Before starting the app, the supervisor turns charging off with
   `ioctl(/dev/sgm41513, 0x20004928)`, which returned ENOSYS. Now the emulator accepts it and
   the matching "charging on" request, and keeps the last one in `emu/charging`.
2. **`long_press_exit: y`.** The supervisor's Power listener reads `event0` non-blocking. It got
   0 at the end of the plain file, where evdev returns EAGAIN, and ended the app. Now a dynamic
   program gets EAGAIN there; a static one still gets 0, which our apps treat as EAGAIN.

Checked with Doom on 2026-12-19 (`self y y`): it played; `emu/charging` was 0; `power-hold`
gave "App session: power key held, returning to stock UI", Doom's SIGTERM exit, "Third-party
app exited (0)" and stock's home screen.

### Known before

From [feasibility §10](feasibility.md#10-testing-before-a-player-q8):
- **vsync:** a static program gets no timestamp from `FBIO_WAITFORVSYNC`, so use pan-only
  flips.
- **Audio:** a static program has none: there is no `/dev/snd`, so `tonetest` fails and Doom
  plays silent. A `managed` launch fails before the app ("Third-party audio: cannot open x2000
  mixer", exit 1); `guest.py launch` uses `self` unless told otherwise.
- **Power hold:** the viewer turns it into a guest power-off; use `guest.py power-hold <exe>`.
  Its real timing (the hold threshold, then about 1 s to SIGKILL) shows only on a player.
- **Backlight:** `/sys/class/backlight` is not stubbed.

The emulator also cannot show:
- speed, memory or panel tearing;
- real key-gesture timing (the viewer's thresholds are its own).
