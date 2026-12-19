#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# ABI checks of a built program, run inside the toolchain image (make check):
# MIPS o32 little-endian, soft float, static (no interpreter), no FPU instructions.
# Also run snowsky-disc-qemu's check from its checkout: python3 -m emulator.runtime.abi check FILE
set -eu
[ $# -gt 0 ] || { echo 'nothing built yet' >&2; exit 1; }
status=0
for f in "$@"; do
  fail() { echo "FAIL $f: $1" >&2; status=1; }
  "${CROSS}readelf" -h "$f" | grep -q 'Machine:.*MIPS' || fail 'not MIPS'
  "${CROSS}readelf" -h "$f" | grep -q "little endian" || fail 'not little-endian'
  "${CROSS}readelf" -A "$f" | grep -q 'FP ABI:.*Soft float' || fail 'not soft float'
  ! "${CROSS}readelf" -lW "$f" | grep -q INTERP || fail 'has an interpreter (not static)'
  ! "${CROSS}objdump" -d "$f" | grep -qE '\s(bc1[ft]|bc1eqz|bc1nez|mtc1|mfc1|lwc1|swc1|ldc1|sdc1|cvt\.)' || fail 'FPU instructions'
  echo "ok   $f ($(wc -c < "$f") bytes, flags $("${CROSS}readelf" -h "$f" | sed -n 's/.*Flags: *//p'))"
done
exit $status
