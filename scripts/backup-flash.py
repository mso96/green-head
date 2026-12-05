#!/usr/bin/env python3
"""Back up the board's whole 16 MiB flash before you flash Green Head.

Reads in 1 MiB chunks (a single 16 MiB read tends to stall over USB) and never
writes to the device. Output goes to backups/ at the repo root, which git ignores.
Re-running resumes: finished chunks are skipped.

Usage: python3 scripts/backup-flash.py PORT
Restore: python3 -m esptool --chip esp32s3 --port PORT write_flash 0x0 backups/original-flash.bin
"""
import hashlib
import pathlib
import subprocess
import sys

CHUNK = 1024 * 1024
TOTAL = 16 * CHUNK


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    port = sys.argv[1]
    out = pathlib.Path(__file__).resolve().parent.parent / "backups"
    out.mkdir(exist_ok=True)

    for offset in range(0, TOTAL, CHUNK):
        path = out / f"flash-{offset:08x}.bin"
        if path.exists() and path.stat().st_size == CHUNK:
            continue
        with (out / "transfer.log").open("w") as log:
            subprocess.run(
                [sys.executable, "-m", "esptool", "--chip", "esp32s3", "--port", port,
                 "--baud", "460800", "read_flash", hex(offset), hex(CHUNK), str(path)],
                stdout=log, stderr=subprocess.STDOUT, check=True, timeout=60)
        print(f"Backed up {offset // CHUNK + 1}/16 MiB", flush=True)

    whole = out / "original-flash.bin"
    with whole.open("wb") as output:
        for offset in range(0, TOTAL, CHUNK):
            output.write((out / f"flash-{offset:08x}.bin").read_bytes())
    digest = hashlib.sha256(whole.read_bytes()).hexdigest()
    (out / "original-flash.sha256").write_text(f"{digest}  original-flash.bin\n")
    print("Complete:", whole)
    return 0


if __name__ == "__main__":
    sys.exit(main())
