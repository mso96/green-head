#!/usr/bin/env bash
# Build (if ESP-IDF is available) and flash the whole Green Head firmware:
# bootloader, partition table, app and the songs storage partition.
# Then reset the board and save its boot log to board-log.txt.
#
# Usage: scripts/flash.sh [PORT]
set -euo pipefail
source "$(dirname "$0")/common.sh"

if command -v idf.py >/dev/null 2>&1; then
  (cd "$FIRMWARE_DIR" && idf.py build)
elif [ ! -f "$BUILD_DIR/flash_args" ]; then
  echo "No build found and idf.py is not on PATH." >&2
  echo "Install ESP-IDF 5.5.x, run '. \$IDF_PATH/export.sh', then run this again." >&2
  exit 1
fi

PORT="$(resolve_port "${1:-}")"
ESPTOOL="$(find_esptool)"
echo "Board: $PORT"

cd "$BUILD_DIR"
# flash_args is written by the ESP-IDF build and lists every image with its offset.
retry_flash $ESPTOOL --chip esp32s3 --port "$PORT" -b 460800 \
  --before default_reset --after hard_reset write_flash @flash_args

echo
echo "Reading the boot log for 12 s..."
sleep 1
PORT="$(resolve_port "${1:-}")"
python3 "$REPO_ROOT/scripts/serial_log.py" "$PORT" 12 "$REPO_ROOT/board-log.txt"
echo
echo "Done. Log saved to board-log.txt"
