#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Step 2 of docs/plan.md: run build/mips/doom headless under the emulator's rebuilt qemu-user,
# with a sysroot whose /dev/fb0 and input devices are plain files (as snowsky-disc-qemu's
# emulator/tests/test_devices.py lays them out). Function, not speed.
#   scripts/smoke.sh <snowsky-disc-qemu checkout> [-- doom arguments]
# Default arguments: -iwad freedoom1.wad -timedemo demo1 (Doom ends a timedemo with I_Error,
# "timed N gametics in M realtics"). Writes work/smoke/doom.log and the last frame as PNG.
# TERM_AFTER=<seconds> sends SIGTERM then, as the supervisor does on a Power hold.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
QEMU_REPO="$(cd "${1:?usage: smoke.sh <snowsky-disc-qemu checkout> [-- args]}" && pwd)"; shift
[ "${1:-}" != -- ] || shift
ARGS=("$@"); [ ${#ARGS[@]} -gt 0 ] || ARGS=(-iwad /doom/wad/freedoom1.wad -timedemo demo1)
IMAGE="${QEMU_IMAGE:-snowsky-disc-qemu-ci:$(git -C "$QEMU_REPO" rev-parse --short=7 HEAD)}"
OUT="$ROOT/work/smoke"; rm -rf "$OUT"; mkdir -p "$OUT"
docker run --rm --network none -v "$ROOT:/doom:ro" -v "$QEMU_REPO:/repo:ro" -v "$OUT:/out" \
  -e TERM_AFTER="${TERM_AFTER:-}" "$IMAGE" bash -c '
set -e
R=/tmp/root
mkdir -p $R/dev/input $R/emu $R/sys/class/input/event0/device $R/sys/class/input/event1/device /tmp/app
head -c $((360*1080*4)) /dev/zero > $R/dev/fb0
: > $R/dev/input/event0; : > $R/dev/input/event1
printf "x2000_key\n" > $R/sys/class/input/event0/device/name
printf "cst816t\n" > $R/sys/class/input/event1/device/name
printf 1 > $R/emu/qemu-devices; printf "\377" > $R/emu/fb-live; : > $R/emu/fb-flush
cd /tmp/app
start=$(date +%s)
stop=(timeout 600); [ -z "$TERM_AFTER" ] || stop=(timeout -s TERM "$TERM_AFTER")
set +e; "${stop[@]}" qemu-mipsel-static -L $R /doom/build/mips/doom "$@"; status=$?; set -e
echo "exit $status after $(( $(date +%s) - start )) s" >> doom.log
cp doom.log /out/
cd /repo && python3 -m emulator.runtime.fb2png $R/dev/fb0 /out smoke >/dev/null
' smoke "${ARGS[@]}"
grep -v "^disc: key" "$OUT/doom.log" | tail -12
