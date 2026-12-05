#pragma once
#include <stdint.h>
static inline int pcm_clamp_volume(int volume) {
    return volume < 0 ? 0 : volume > 100 ? 100 : volume;
}
static inline int16_t pcm_mix_scale(int16_t left, int16_t right, int gain_q15) {
    int32_t mono = ((int32_t)left + right) / 2;
    return (int16_t)(mono * gain_q15 / 32768);
}
