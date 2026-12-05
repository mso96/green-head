#!/usr/bin/env bash
# Pack firmware/songs/ into the SPIFFS image and flash ONLY the storage partition.
# Much faster than a full flash when you just want to change the music.
#
# Usage: scripts/upload-songs.sh [PORT]
#
# Songs: MP3 or PCM WAV, short names (max 31 chars), about 12.9 MB in total.
# 96-128 kbps mono MP3 is about 1 MB per minute.
set -euo pipefail
source "$(dirname "$0")/common.sh"

# Must match the "storage" row in firmware/partitions.csv.
STORAGE_OFFSET=0x310000

if ! command -v idf.py >/dev/null 2>&1; then
  echo "idf.py not found. Run '. \$IDF_PATH/export.sh' first (ESP-IDF 5.5.x)." >&2
  exit 1
fi

count=$(find "$FIRMWARE_DIR/songs" -maxdepth 1 -type f \( -iname '*.mp3' -o -iname '*.wav' \) | wc -l | tr -d ' ')
echo "Songs in firmware/songs: $count"
if [ "$count" = "0" ]; then
  echo "Add some MP3/WAV files to firmware/songs/ first (or run firmware/tools/generate_demos.py)." >&2
  exit 1
fi

# The build regenerates build/storage.bin from firmware/songs/.
(cd "$FIRMWARE_DIR" && idf.py build)

PORT="$(resolve_port "${1:-}")"
ESPTOOL="$(find_esptool)"
echo "Board: $PORT"
retry_flash $ESPTOOL --chip esp32s3 --port "$PORT" -b 460800 \
  --before default_reset --after hard_reset write_flash "$STORAGE_OFFSET" "$BUILD_DIR/storage.bin"

echo
echo "Reading the boot log for 12 s..."
sleep 1
PORT="$(resolve_port "${1:-}")"
python3 "$REPO_ROOT/scripts/serial_log.py" "$PORT" 12 "$REPO_ROOT/board-log.txt"
echo
echo "Done. Look for 'Library ready: N tracks' above. Log saved to board-log.txt"
