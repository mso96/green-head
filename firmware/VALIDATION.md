# Validation log

Hardware and build checks recorded while developing the firmware, in date order.
Earlier entries mention I2S pins 38/39/40. Those were later moved to **IO17 (BCLK),
IO40 (LRC/WS) and IO42 (DIN)** to avoid solder bridges on the board's edge pads.
The current firmware and the README wiring table use 17/40/42.

## First bring-up (2026-11-18)

- ESP-IDF 5.5.2 cross-compilation for ESP32-S3: passed.
- Host library tests: passed (recursive scan, MP3 extension case, hidden-file exclusion, sorting, bounded capacity, absent directory, next/previous wrap, no immediate repeat in shuffle).
- Device identifies as ESP32-S3 revision 0.2, 8 MiB PSRAM, 16 MiB flash.
- Initial firmware flash: esptool verified written hashes.
- Initial boot: PSRAM memory test passes; CO5300 and CST touch at 0x15 detected; ES8311 codec opens. SD initialization failed (0x107); MP3 playback not yet physically tested.
- Black display on the initial build. BSP 2.0.3 incorrectly registers its QSPI CO5300 through `lvgl_port_add_disp_rgb`. The application now initializes the panel through the BSP but registers it with `lvgl_port_add_disp`, which uses SPI transfer-completion callbacks. Corrected build flashed with hash verification; the player UI became visible.
- Long-filename support is enabled with `CONFIG_FATFS_LFN_HEAP=y`. The BSP checks an obsolete `CONFIG_FATFS_LONG_FILENAMES` option and may print a misleading warning.
- The codec driver logs `channel has not been enabled yet` during its first format setup, then reports a successful codec open.
- Corrected boot: QSPI display/touch registration succeeded; no reset loop in the captured boot.

### Backup note

A full 16 MiB flash read stalled over USB. A 1 MiB prefix backup (bootloader, partition table and app area) was kept locally; it is not part of this repo because it may contain device-specific data. `scripts/backup-flash.py` reads the flash in 1 MiB chunks if you want your own backup.

## Internal demo songs (2026-11-21)

- Three original synthesized PCM16 mono / 22050 Hz WAV demos generated with `tools/generate_demos.py`.
- Firmware build and SPIFFS image generation passed. SD music takes priority; otherwise the player scans the internal `/spiffs` storage.
- Firmware and storage image flashed; esptool reported successful hash verification.

## MAX98357A migration (2026-11-21)

- Standalone 440 Hz test (`tone-test/`) built and flashed; exact `tone playing` serial output observed, and a clean continuous tone was heard before migrating the player.
- Player now uses I2S TX only (at the time BCLK=GPIO38, WS=GPIO39, DOUT=GPIO40); MCLK/RX disconnected. No ES8311 or GPIO46 usage in the audio backend.
- Software volume starts at 60%, slider supports 0–100%; PCM gain ramp and 32-bit mono mixing prevent arithmetic overflow and abrupt gain steps. Native music sample rates are retained.
- PCM unit tests pass: positive/negative full-scale, cancellation, mute, channel averaging, 60% attenuation and volume bounds. Library tests and ESP-IDF build also pass.
- Boot reports `Library ready: 3 tracks` and `MAX98357A ready`.
- Music was audible but crackled, even at 15–20% volume, while the standalone tone was clean. An 8-second clean 44.1 kHz test WAV was added to separate the player path from the synthesized music. After that update the result was reported as good ("okay, that sounds good now"), without saying whether that meant the test WAV or all tracks. The earlier crackle has no confirmed cause.

## Final pins and partition layout (2026-12)

- I2S moved to BCLK=IO17, WS=IO40, DOUT=IO42 (one pad skipped between wires to avoid solder bridges). Boot log: `MAX98357A ready: BCLK=17 WS=40 DOUT=42, software volume=60%`.
- Partition table changed to a 3 MB app and a ~12.9 MB `storage` (SPIFFS) partition for internal songs.
- LVGL moved to PSRAM (`CONFIG_LV_USE_CLIB_MALLOC=y`); the 64 KB internal LVGL heap caused a white, flickering screen once the UI got richer.
