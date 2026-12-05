# songs/

Everything in this folder is packed into the internal `storage` partition
(about 12.9 MB) when you build the firmware, and flashed with it.

- Put your own MP3 or PCM WAV files here. No music ships with this repo.
- Keep file names short and flat (no subfolders): SPIFFS names are limited to
  31 characters including the leading `/`, e.g. `01_My_Song.mp3`.
- 96–128 kbps mono MP3 is about 1 MB per minute, so 3–4 songs fit.
- No music handy? `python3 firmware/tools/generate_demos.py` writes three short,
  original synthesized demo tracks and a 440 Hz test tone here.
- Then run `scripts/upload-songs.sh` (or `scripts/flash.sh`).

For more music, use a FAT32 microSD card with a `/Music` folder instead. If the
card has music, it takes priority over the internal songs.

Audio files in this folder are ignored by git (see `.gitignore`).
