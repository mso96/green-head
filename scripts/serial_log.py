#!/usr/bin/env python3
"""Reset the board and print its serial log for a few seconds.

Usage: python3 scripts/serial_log.py PORT [SECONDS] [OUTFILE]
Needs pyserial (`python3 -m pip install pyserial`; it comes with esptool).
"""
import sys
import time

import serial


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    port = sys.argv[1]
    seconds = float(sys.argv[2]) if len(sys.argv) > 2 else 12
    out = open(sys.argv[3], "w", encoding="utf-8") if len(sys.argv) > 3 else None

    s = serial.Serial(port, 115200, timeout=0.2)
    # Pulse RTS to reset the ESP32-S3 so the log starts from boot.
    s.dtr = False
    s.rts = True
    time.sleep(0.1)
    s.rts = False
    time.sleep(0.05)

    end = time.time() + seconds
    while time.time() < end:
        data = s.read(4096)
        if data:
            text = data.decode("utf-8", "replace")
            sys.stdout.write(text)
            sys.stdout.flush()
            if out:
                out.write(text)
    s.close()
    if out:
        out.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
