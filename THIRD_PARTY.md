# Third-party notices

Green Head's own code, 3D models and docs are MIT-licensed (see `LICENSE`).
The parts below come from, or are based on, other projects and keep their own licenses.

## Waveshare (Apache-2.0)

The first ES8311 audio backend was based on Waveshare's Apache-2.0 example for the
ESP32-S3-Touch-AMOLED-1.8. It has since been replaced with a direct I2S MAX98357A
backend, but `LICENSE-WAVESHARE` is kept alongside the Waveshare BSP attribution
for any code derived from it.
https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.8

## Managed ESP-IDF components

These are downloaded by the ESP-IDF component manager at build time and are not
stored in this repo. They keep their upstream licenses:

- Waveshare ESP32-S3-Touch-AMOLED-1.8 BSP 2.0.3
- chmorgan/esp-audio-player 1.1.0 and its MP3 decoder dependency (esp-libhelix-mp3)
- LVGL 9 and the Espressif codec, LCD, touch and LVGL port components

Exact resolved versions are in `firmware/dependencies.lock`.

## 3D viewer

`hardware/3d-head-viewer.html` loads three.js r128 (MIT) from a CDN at runtime.
