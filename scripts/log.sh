#!/usr/bin/env bash
# Reset the board and capture its serial log (default 15 s) to board-log.txt.
#
# Usage: scripts/log.sh [PORT] [SECONDS]
set -euo pipefail
source "$(dirname "$0")/common.sh"

PORT="$(resolve_port "${1:-}")"
SECONDS_TO_READ="${2:-15}"
echo "Board: $PORT - reading the log for $SECONDS_TO_READ s..."
python3 "$REPO_ROOT/scripts/serial_log.py" "$PORT" "$SECONDS_TO_READ" "$REPO_ROOT/board-log.txt"
echo
echo "Done. Log saved to board-log.txt"
