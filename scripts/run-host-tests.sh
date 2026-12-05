#!/usr/bin/env bash
# Compile and run the firmware unit tests on your computer (no board needed).
set -euo pipefail
source "$(dirname "$0")/common.sh"

OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
CC="${CC:-cc}"

"$CC" -Wall -Wextra -Werror -I "$FIRMWARE_DIR/main" \
  "$FIRMWARE_DIR/main/library.c" "$FIRMWARE_DIR/tests/library_test.c" -o "$OUT/library_test"
"$OUT/library_test"

"$CC" -Wall -Wextra -Werror -I "$FIRMWARE_DIR/main" \
  "$FIRMWARE_DIR/tests/pcm_test.c" -o "$OUT/pcm_test"
"$OUT/pcm_test"
