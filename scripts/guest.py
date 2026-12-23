#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""A disposable stock V2.73 guest of snowsky-disc-qemu for trying apps.

The stock-init boot runs FiiO's own fiio_init.sh, the only boot mode that launches
third-party apps. Each guest is its own Compose project, container and work volume, with
no ports but the viewer's: the interactive emulator (volume snowsky-disc-work) is never
touched. The card is dist/card/ (make card) as the guest's microSD.

  guest.py up --reference QEMU --ota OTA     a clean snowsky-disc-qemu checkout (>= 18a3473)
                                             and the firmware's main_os/ota_v273 folder
  guest.py power on|off|reboot|cut|status    the guest's power (on = first boot too)
  guest.py card                              guest off: dist/card/ becomes the card again
  guest.py launch apps/fbtest/fbtest         ask stock to run an app, as its UI does
  guest.py key play single|double            a key: play, volume_up, volume_down; power single
  guest.py key volume_down hold --seconds S  a hold as the player sends it: 1, a repeat every 40 ms, 0
  guest.py term doom                         SIGTERM to the app, as the supervisor's Power hold
  guest.py power-hold doom                   Power hold (0x108) while the app runs: the supervisor ends it
  guest.py tap X Y [--hold S]                a touch, as seen on the screen (0..359); 0.3 s
  guest.py drag X0 Y0 X1 Y1 [--hold S]       a drag over ~0.3 s, then held S s (0.5) at its end
  guest.py shot NAME                         the live screen -> work/shots/NAME.png
  guest.py read apps/fbtest/fbtest.log       a file of the card
  guest.py log                               stock's process_failed.txt (app exits, restarts)
  guest.py view                              the live viewer, http://localhost:<--view-port>
  guest.py shell | down

State lives in work/guest.json (one guest at a time per state file; --state for more).
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
# 97a070c: input devices start at their end; 18a3473: V2.73's app supervisor (power, Power hold).
FIX = '18a3473fb5f07f9190509407c26c8b1240feaed1'
GUEST = '/work/rootfs'
CARD = '/tmp/sdcard'


def compose(state, *args, capture=False, check=True):
    reference = Path(state['reference'])
    env = {k: v for k, v in os.environ.items() if k not in ('COMPOSE_PROFILES', 'DEVICE_BOOT_SCRIPT')}
    env.update(OTA_DIR=state['ota'], FW_VERSION='2.73', EMU_IMAGE=state['image'],
               EMU_CONTAINER_NAME=state['id'] + '-emu', WORK_VOLUME=state['id'] + '-work', SD_DIR=state['sd'],
               BOOT_MODE='init', GUEST_TTL='0', SETTINGS_PROFILE='always-on', SETTINGS='POWER_SAVE=0')
    return subprocess.run(['docker', 'compose', '--project-directory', str(reference), '--env-file', '/dev/null',
                           '-p', state['id'], '-f', str(reference/'emulator/compose.yaml'),
                           '-f', str(reference/'ci/compose.yml'), '-f', state['overlay'], *args],
                          env=env, check=check, text=True, capture_output=capture)


# Writes one touch to the guest's event1 from a single process, so its timing holds: a press at
# the first point, a frame every 30 ms through the rest, `hold` seconds, then the release.
# Raw coordinates are the framebuffer's: the user sees (359 - x, 359 - y) (snowsky-disc-qemu
# emulator/docs/touch.md); the frames are the ones emulator.runtime.inject writes.
TOUCH = '''
import struct, sys, time
path, hold = sys.argv[1], float(sys.argv[2])
points = [tuple(int(v) for v in p.split(',')) for p in sys.argv[3:]]
ev = lambda t, c, v: struct.pack('<iiHHi', 0, 0, t, c, v)
def write(data):
    with open(path, 'ab') as f:
        f.write(data)
for i, (x, y) in enumerate(points):
    if i:
        time.sleep(0.03)
    frame = ev(3, 0x35, x) + ev(3, 0x36, y) + ev(3, 0, x) + ev(3, 1, y)
    write((ev(3, 0x39, 0) + frame + ev(1, 0x14a, 1) if i == 0 else frame) + ev(0, 0, 0))
time.sleep(hold)
write(ev(3, 0x39, -1) + ev(1, 0x14a, 0) + ev(0, 0, 0))
'''


# A button's hold as the player's kernel reports it: value 1, value 2 about every 40 ms, then 0.
HOLD = '''
import struct, sys, time
path, code, seconds = sys.argv[1], int(sys.argv[2], 16), float(sys.argv[3])
ev = lambda t, c, v: struct.pack('<iiHHi', 0, 0, t, c, v)
def write(value):
    with open(path, 'ab') as f:
        f.write(ev(1, code, value) + ev(0, 0, 0))
write(1)
end = time.monotonic() + seconds
while time.monotonic() < end:
    time.sleep(0.04)
    write(2)
write(0)
'''
HOLD_CODES = {'play': 0x10c, 'volume_up': 0x107, 'volume_down': 0x106}


def touch(state, points, hold):
    inside(state, 'python3', '-c', TOUCH, f'{GUEST}/dev/input/event1', str(hold),
           *(f'{359 - x},{359 - y}' for x, y in points))


def inside(state, *command, capture=False, check=True):
    return compose(state, 'exec', '-T', 'emulator', *command, capture=capture, check=check)


def in_guest(state, script, capture=False, check=True):
    """A shell command inside the guest (its namespaces and root), as stock's own processes see it."""
    wrapper = 'cd /repo && . emulator/scripts/lib.sh && guest_run 60 sh -c "$1"'
    return inside(state, 'bash', '-c', wrapper, 'guest', script, capture=capture, check=check)


def card_path(path):
    if not re.fullmatch(r'[A-Za-z0-9._-]+(/[A-Za-z0-9._-]+)*', path) or '..' in path.split('/'):
        raise SystemExit(f'{path}: a path on the card, relative to its root (letters, digits, . _ -)')
    return f'{CARD}/{path}'


def power_state(state):
    out = inside(state, 'bash', '/repo/emulator/scripts/25_power.sh', 'status', capture=True, check=False).stdout
    try:
        return json.loads(out).get('state')
    except json.JSONDecodeError:
        return None


def sync_card(state):
    # Empty the folder but keep it: the container's bind mount holds this very directory, and
    # a new one at the same path would stay invisible to it.
    sd = Path(state['sd'])
    sd.mkdir(parents=True, exist_ok=True)
    for child in sd.iterdir():
        if child.is_dir() and not child.is_symlink():
            shutil.rmtree(child)
        else:
            child.unlink()
    source = ROOT/'dist/card'
    if source.is_dir():
        shutil.copytree(source, sd, dirs_exist_ok=True)
    else:
        print('No dist/card/ (make card): the card is empty', file=sys.stderr)


def up(args, state_path):
    if state_path.exists():
        raise SystemExit(f'A guest is recorded in {state_path}: down it first, or use --state')
    reference, ota = args.reference.resolve(), args.ota.resolve()
    git = ['git', '-C', str(reference)]
    revision = subprocess.check_output(git + ['rev-parse', 'HEAD'], text=True).strip()
    if subprocess.run(git + ['status', '--porcelain'], capture_output=True, text=True).stdout.strip():
        raise SystemExit('The emulator checkout has changes: use a clean checkout (a git worktree)')
    if subprocess.run(git + ['merge-base', '--is-ancestor', FIX, 'HEAD']).returncode:
        raise SystemExit(f'The emulator checkout is older than {FIX[:7]}: apps with power_manage or '
                         'long_press_exit on would not start, and older ones replay keys to stock')
    if not list(ota.glob('rootfs.squashfs.*.enc')):
        raise SystemExit(f'{ota}: not a main_os/ota_v273 folder')
    image = args.image or f'snowsky-disc-qemu-ci:{revision[:7]}'
    if subprocess.run(['docker', 'image', 'inspect', image], capture_output=True).returncode:
        raise SystemExit(f'Build the emulator image first: docker build -t {image} {reference}/emulator/docker')
    ident = f'{args.name}-{time.time_ns()}'
    folder = state_path.parent/'guests'/ident
    folder.mkdir(parents=True)
    overlay = folder/'compose-overlay.json'
    overlay.write_text(json.dumps({'services': {'emulator': {
        'ports': [f'127.0.0.1:{args.view_port}:8080']}}}, indent=2) + '\n')
    state = dict(id=ident, reference=str(reference), revision=revision, ota=str(ota), image=image,
                 sd=str(folder/'sdcard'), overlay=str(overlay), viewPort=args.view_port)
    state_path.write_text(json.dumps(state, indent=2) + '\n')
    print('Disposable guest:', ident, flush=True)
    sync_card(state)
    compose(state, 'up', '-d', '--no-build', '--wait', '--wait-timeout', '60', 'emulator')
    inside(state, 'bash', '-c', f'[ -e {GUEST}/usr/bin/mq_ui ] || /repo/emulator/scripts/00_extract_rootfs.sh /ota')
    inside(state, 'bash', '/repo/emulator/scripts/10_setup_env.sh')
    print('Ready: guest.py power on')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--state', default=str(ROOT/'work/guest.json'))
    sub = p.add_subparsers(dest='action', required=True)
    u = sub.add_parser('up')
    u.add_argument('--reference', type=Path, required=True)
    u.add_argument('--ota', type=Path, required=True)
    u.add_argument('--name', default='disc-doom')
    u.add_argument('--image', help='Default: snowsky-disc-qemu-ci:<the revision\'s first 7 characters>')
    u.add_argument('--view-port', type=int, default=18080)
    w = sub.add_parser('power')
    w.add_argument('event', choices=['on', 'off', 'reboot', 'cut', 'status'])
    sub.add_parser('card')
    la = sub.add_parser('launch')
    la.add_argument('path')
    la.add_argument('--audio', choices=['self', 'managed'], default='self')
    # y, as our app.json files say. The emulator answers the supervisor's charger requests and
    # its non-blocking Power listener from 18a3473 on (before, both made it exit 1).
    la.add_argument('--power-manage', choices=['y', 'n'], default='y')
    la.add_argument('--long-press-exit', choices=['y', 'n'], default='y')
    k = sub.add_parser('key')
    k.add_argument('name', choices=['play', 'volume_up', 'volume_down', 'power'])
    k.add_argument('gesture', choices=['single', 'double', 'hold'])
    k.add_argument('--seconds', type=float, default=1.0, help='a hold\'s length')
    tm = sub.add_parser('term')
    tm.add_argument('program', help='The app\'s executable name, e.g. doom')
    ph = sub.add_parser('power-hold')
    ph.add_argument('program', help='The app\'s executable name, e.g. doom')
    t = sub.add_parser('tap')
    t.add_argument('x', type=int)
    t.add_argument('y', type=int)
    t.add_argument('--hold', type=float, default=0.3, help='seconds; 0.3 opens a stock list item')
    d = sub.add_parser('drag')
    for name in ('x0', 'y0', 'x1', 'y1'):
        d.add_argument(name, type=int)
    d.add_argument('--hold', type=float, default=0.5, help='seconds held at the end')
    s = sub.add_parser('shot')
    s.add_argument('name')
    r = sub.add_parser('read')
    r.add_argument('path')
    for name in ('log', 'view', 'shell', 'down'):
        sub.add_parser(name)
    args = p.parse_args()

    state_path = Path(args.state).resolve()
    state_path.parent.mkdir(parents=True, exist_ok=True)
    if args.action == 'up':
        return up(args, state_path)
    if not state_path.exists():
        raise SystemExit(f'No guest is recorded in {state_path}: guest.py up first')
    state = json.loads(state_path.read_text())

    if args.action == 'power':
        inside(state, 'bash', '/repo/emulator/scripts/25_power.sh', args.event)
    elif args.action == 'card':
        if power_state(state) not in (None, 'off'):
            raise SystemExit('Power the guest off first: the card is rebuilt from dist/card/')
        sync_card(state)
        inside(state, 'bash', '/repo/emulator/scripts/10_setup_env.sh')
    elif args.action == 'launch':
        path = card_path(args.path)
        request = '\n'.join([path, args.audio, args.power_manage, args.long_press_exit]) + '\n'
        # Written aside, then moved: stock reads the request as soon as the file is there.
        in_guest(state, f"mkdir -p /run/fiio-apps && printf '%s' '{request}' > /run/fiio-apps/.launch"
                        f" && mv /run/fiio-apps/.launch /run/fiio-apps/launch")
        print(f'Asked stock to launch {path}; guest.py log shows its exit')
    elif args.action == 'key':
        if args.name == 'power' and args.gesture != 'single':
            raise SystemExit('power: single only (its hold is the supervisor\'s exit; the viewer powers off)')
        if args.gesture == 'hold':
            if not 0 < args.seconds <= 10:
                raise SystemExit('--seconds: up to 10')
            inside(state, 'python3', '-c', HOLD, f'{GUEST}/dev/input/event0', hex(HOLD_CODES[args.name]),
                   str(args.seconds))
            return
        code = f"""
from emulator.runtime.keys import Buttons, CODES
Buttons('{GUEST}', None).pulse(CODES['{'play_pause' if args.name == 'play' else args.name}']['{args.gesture}'])"""
        compose(state, 'exec', '-T', '-w', '/repo', 'emulator', 'python3', '-c', code)
    elif args.action == 'term':
        # What the supervisor does on a Power hold, first step: SIGTERM (then SIGKILL ~1 s later).
        if not re.fullmatch(r'[A-Za-z0-9._-]{1,15}', args.program):
            raise SystemExit('An executable name (at most 15 characters, as the kernel keeps it)')
        inside(state, 'pkill', '-TERM', '-x', args.program)
    elif args.action == 'power-hold':
        # 0x108 is the supervisor's exit while an app runs (needs --long-press-exit y); to
        # stock's UI it is a power-off. So only while the app runs and stock's UI does not.
        # One value-1 event and no release: stock's UI starts afterwards at the device's end.
        if not re.fullmatch(r'[A-Za-z0-9._-]{1,15}', args.program):
            raise SystemExit('An executable name (at most 15 characters, as the kernel keeps it)')
        running = inside(state, 'sh', '-c', f'pgrep -x {args.program} >/dev/null && ! pgrep -x mq_ui >/dev/null',
                         check=False)
        if running.returncode != 0:
            raise SystemExit(f'Refused: {args.program} is not running, or stock\'s UI is (0x108 would power it off)')
        inside(state, 'python3', '-c', '''
import struct, sys
ev = lambda t, c, v: struct.pack('<iiHHi', 0, 0, t, c, v)
with open(sys.argv[1], 'ab') as f:
    f.write(ev(1, 0x108, 1) + ev(0, 0, 0))
''', f'{GUEST}/dev/input/event0')
    elif args.action in ('tap', 'drag'):
        if args.action == 'tap':
            points = [(args.x, args.y)]
        else:
            steps = 10
            points = [(args.x0 + (args.x1 - args.x0) * i // steps, args.y0 + (args.y1 - args.y0) * i // steps)
                      for i in range(steps + 1)]
        if not all(0 <= v <= 359 for point in points for v in point):
            raise SystemExit('Coordinates: 0..359, as seen on the screen')
        if not 0 <= args.hold <= 10:
            raise SystemExit('--hold: 0..10 seconds')
        touch(state, points, args.hold)
    elif args.action == 'shot':
        if not re.fullmatch(r'[A-Za-z0-9._-]+', args.name):
            raise SystemExit('A plain file name')
        inside(state, 'bash', '/repo/emulator/scripts/capture.sh', args.name, capture=True)
        live = inside(state, 'sh', '-c', f'od -An -tu1 -N1 {GUEST}/emu/fb-live', capture=True).stdout.strip() or '0'
        live = live if live in ('0', '1') else '0'
        out = ROOT/'work/shots'
        out.mkdir(parents=True, exist_ok=True)
        compose(state, 'cp', f'emulator:/work/shots/{args.name}-b{live}.png', str(out/f'{args.name}.png'))
        print(out/f'{args.name}.png', f'(buffer {live})')
    elif args.action == 'read':
        sys.stdout.write(in_guest(state, f"cat '{card_path(args.path)}'", capture=True, check=False).stdout)
    elif args.action == 'log':
        inside(state, 'sh', '-c', f'tail -20 {GUEST}/usr/data/fiio/log/process_failed.txt 2>/dev/null || true')
    elif args.action == 'view':
        inside(state, 'bash', '-c', 'nohup /repo/viewer/scripts/40_stream.sh 8080 >/work/stream.log 2>&1 &')
        print(f'Live viewer: http://localhost:{state["viewPort"]} (click = tap; keys on the device)')
    elif args.action == 'shell':
        compose(state, 'exec', 'emulator', 'bash', check=False)
    elif args.action == 'down':
        compose(state, 'down', '--volumes', '--timeout', '5')
        state_path.unlink()
        print('Removed the guest stack and its volume; its card folder stays under', Path(state['sd']).parent)


if __name__ == '__main__':
    main()
