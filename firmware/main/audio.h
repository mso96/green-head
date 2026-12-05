#pragma once
#include "esp_err.h"
esp_err_t retro_audio_init(void);
void retro_audio_volume(int value);
unsigned retro_audio_elapsed(void);
unsigned retro_audio_peak(void);
void retro_audio_reset_clock(void);
#define RETRO_BANDS 16
void retro_audio_spectrum(unsigned char out[RETRO_BANDS]);
void retro_audio_spectrum_clear(void);
#include <stdbool.h>
#include <stdint.h>
#define RETRO_EQ_BANDS 10
void retro_eq_set(bool on, int preamp_db, const int8_t gains[RETRO_EQ_BANDS]);
