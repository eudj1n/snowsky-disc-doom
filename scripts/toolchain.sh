#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Run a command in the player's toolchain image, with this repository at /src.
#   scripts/toolchain.sh make            the default target (build/mips/...)
#   scripts/toolchain.sh make fbtest
# The image is built from toolchain/Dockerfile on first use (linux/amd64: emulated on Apple silicon).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
IMAGE="${TOOLCHAIN_IMAGE:-disc-doom-toolchain}"
if ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
  docker build --platform linux/amd64 -t "$IMAGE" "$ROOT/toolchain" >&2
fi
exec docker run --rm --platform linux/amd64 --network none -u "$(id -u):$(id -g)" \
  -v "$ROOT:/src" -w /src "$IMAGE" "$@"
