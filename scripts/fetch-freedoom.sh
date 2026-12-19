#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Fetch Freedoom 0.13.0 (BSD-3-Clause, https://freedoom.github.io) into wad/, checked against
# the SHA-256 that its release's signed CHECKSUM file lists. WADs are never committed.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VERSION=0.13.0
SHA256=3f9b264f3e3ce503b4fb7f6bdcb1f419d93c7b546f4df3e874dd878db9688f59
URL="https://github.com/freedoom/freedoom/releases/download/v$VERSION/freedoom-$VERSION.zip"
TMP="$(mktemp -d)"; trap 'rm -rf "$TMP"' EXIT
curl -fsSL "$URL" -o "$TMP/freedoom.zip"
echo "$SHA256  $TMP/freedoom.zip" | shasum -a 256 -c - >/dev/null
mkdir -p "$ROOT/wad"
unzip -q -j -o "$TMP/freedoom.zip" "freedoom-$VERSION/freedoom1.wad" "freedoom-$VERSION/freedoom2.wad" \
  "freedoom-$VERSION/COPYING.txt" "freedoom-$VERSION/CREDITS.txt" "freedoom-$VERSION/CREDITS-MUSIC.txt" \
  -d "$ROOT/wad"
for f in COPYING CREDITS CREDITS-MUSIC; do mv "$ROOT/wad/$f.txt" "$ROOT/wad/FREEDOOM-$f.txt"; done
ls -l "$ROOT/wad"
