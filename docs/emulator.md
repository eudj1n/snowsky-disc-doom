# Trying apps in the emulator

snowsky-disc-qemu (the sibling checkout `~/IdeaProjects/snowsky-disc-qemu`) runs FiiO's V2.73 firmware under qemu-user.
Only its **stock-init boot** runs FiiO's own `fiio_init.sh`, the script that launches
third-party apps. `scripts/guest.py` gives a disposable guest of that kind:
- its own Compose project, container and work volume;
- no ports except the viewer's (`127.0.0.1:18080` by default);
- `dist/card/` as its microSD.

## What it needs

- **A clean snowsky-disc-qemu checkout at or after `97a070c`.** Earlier revisions replayed old
  keys to a restarted player, and V2.73's player crashed in a loop after an app. A git worktree
  keeps it apart from your working copy:
  `git -C ../snowsky-disc-qemu worktree add --detach /some/dir 97a070c`.
- **Its image, under that revision's tag:**
  `docker build -t snowsky-disc-qemu-ci:97a070c /some/dir/emulator/docker`.
- **The firmware's `main_os/ota_v273` folder,** which the owner supplies. It is never
  committed, and its download link is never written down.

## A session

```sh
python3 scripts/guest.py up --reference /some/dir --ota <…/main_os/ota_v273>   # extract + set up
python3 scripts/guest.py power on                 # stock boots to the home screen (~30 s)
python3 scripts/guest.py launch apps/fbtest/fbtest
python3 scripts/guest.py shot fbtest              # work/shots/fbtest.png, the live buffer
python3 scripts/guest.py key play single          # play, volume_up, volume_down; single, double; power single
python3 scripts/guest.py term doom                # SIGTERM to the app, the first step of a Power hold
python3 scripts/guest.py tap 60 60                # where it is seen on the screen, 0..359; --hold S
python3 scripts/guest.py drag 180 200 180 130 --hold 1.5   # a drag, then held at its end
python3 scripts/guest.py read apps/fbtest/fbtest.log
python3 scripts/guest.py log                      # stock's process_failed.txt: exits, restarts
python3 scripts/guest.py view                     # live viewer at http://localhost:18080
python3 scripts/guest.py power off && make card && python3 scripts/guest.py card   # new card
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

The install flow through the UI (Browse files → `app.json` → Install → home screen) has not
been tried here. It uses `app.json`'s flags, so in the emulator it needs a manifest with `"n"`
for both (see the gaps below). Never ship such a manifest.

## Gaps

### Found 2026-12-19, with `fbtest`

Both are emulator gaps: the fix belongs in snowsky-disc-qemu, not here. `guest.py launch`
therefore defaults to `--power-manage n --long-press-exit n`.

1. **`power_manage: y`.** Before starting the app, the supervisor sets the charger with
   `ioctl(/dev/sgm41513, 0x20004928)`. The emulator does not model it, so the call returns
   ENOSYS. The supervisor prints "App power: switch USB-C to sink and disable OTG: No such file
   or directory" and exits 1 without starting the app. Seen with `QEMU_STRACE=1` on a manual
   `mq_player --app`.
2. **`long_press_exit: y`.** The supervisor's Power listener polls `event0` non-blocking.
   In the emulator `event0` is a plain file, so `read()` returns 0 where evdev returns EAGAIN.
   The supervisor takes that as a failure ("App session: power key listener failed"): it sends
   SIGTERM to the app's group, sends SIGKILL after about 1 s, and exits 1.

### Known before

From [feasibility §10](feasibility.md#10-testing-before-a-player-q8):
- **vsync:** a static program gets no timestamp from `FBIO_WAITFORVSYNC`, so use pan-only
  flips.
- **Audio:** a static program has none.
- **Power hold:** the viewer turns it into a guest power-off, so test SIGTERM instead
  (`guest.py term <exe>`).
- **Backlight:** `/sys/class/backlight` is not stubbed.

The emulator also cannot show:
- speed, memory or panel tearing;
- real key-gesture timing (the viewer's thresholds are its own).
