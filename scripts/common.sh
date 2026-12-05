# Shared helpers for the Green Head scripts. Source this file; don't run it.

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
FIRMWARE_DIR="$REPO_ROOT/firmware"
BUILD_DIR="$FIRMWARE_DIR/build"

# First USB serial port that looks like the ESP32-S3's native USB.
find_port() {
  ls /dev/cu.usbmodem* /dev/ttyACM* 2>/dev/null | head -1
}

# Use the port given as $1, or detect one.
resolve_port() {
  local port="${1:-}"
  if [ -z "$port" ]; then port="$(find_port)"; fi
  if [ -z "$port" ]; then
    echo "No board found. Plug in the USB cable and try again." >&2
    echo "Or pass the port explicitly, e.g. $0 /dev/cu.usbmodem101" >&2
    return 1
  fi
  echo "$port"
}

# Prefer the esptool from the ESP-IDF Python env, then a global one.
find_esptool() {
  if command -v esptool.py >/dev/null 2>&1; then echo "esptool.py"; return; fi
  if python3 -m esptool version >/dev/null 2>&1; then echo "python3 -m esptool"; return; fi
  echo "esptool not found. Source ESP-IDF's export.sh or run: python3 -m pip install esptool" >&2
  return 1
}

# Retry a command while the board re-enumerates (it can drop off USB during reset).
retry_flash() {
  local tries=30
  for i in $(seq 1 "$tries"); do
    echo "Attempt $i/$tries..."
    if "$@"; then return 0; fi
    sleep 0.5
  done
  echo
  echo "FLASH FAILED. Put the board in download mode: hold BOOT while you plug in USB" >&2
  echo "(or hold BOOT, tap RESET, release BOOT), then run this script again." >&2
  return 1
}
