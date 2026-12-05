# MAX98357A tone test (440 Hz)

A tiny standalone firmware that plays a quiet, continuous 440 Hz sine through the
MAX98357A. Use it to check your amp and speaker wiring before flashing the full
player. It does not touch the screen, touch panel, onboard ES8311 codec or GPIO46.

| MAX98357A | Board pad |
|---|---|
| BCLK | IO17 |
| LRC (WS) | IO40 |
| DIN | IO42 |
| Vin | VBUS (5 V) |
| GND | GND |
| SD / GAIN | not connected |

44100 Hz, signed PCM16, stereo, standard Philips I2S, identical left/right samples.
The source sine peaks at 20% and is scaled by a 60% software volume, so the final
peak is 12% of full scale. It is deliberately quiet.

After the first successful I2S write the firmware prints `tone playing` at 115200
baud. That only confirms the samples were queued; you still have to listen for the
tone. It plays until reset or until you flash something else.

## Build with ESP-IDF

```sh
. $IDF_PATH/export.sh
cd firmware/tone-test
idf.py set-target esp32s3
idf.py build
```

If the Green Head player is already on the board, write only the test app at
0x10000. This keeps the partition table and the song storage:

```sh
python -m esptool --chip esp32s3 --port /dev/cu.usbmodem101 write_flash 0x10000 build/max98357_tone.bin
```

To go back to the player, run `scripts/flash.sh` again.

## Arduino

Open `Max98357Tone/Max98357Tone.ino` with Arduino-ESP32 3.x, select
"ESP32S3 Dev Module" and enable "USB CDC On Boot" for the serial console. It uses
the same `tone.h` as the ESP-IDF build.
