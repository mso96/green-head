#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include "driver/i2s_std.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

// No codec, I2C, RX channel, MCLK or onboard amplifier GPIO is initialized.
#define TONE_SAMPLE_RATE 44100
#define TONE_HZ 440.0
#define TONE_VOLUME_PERCENT 60
#define TONE_SOURCE_PEAK 0.20

static void tone_run(void) {
    i2s_chan_handle_t tx = NULL;
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel.auto_clear = true;
    ESP_ERROR_CHECK(i2s_new_channel(&channel, &tx, NULL));
    i2s_std_config_t cfg = {};
    cfg.clk_cfg = (i2s_std_clk_config_t)I2S_STD_CLK_DEFAULT_CONFIG(TONE_SAMPLE_RATE);
    cfg.slot_cfg = (i2s_std_slot_config_t)I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    cfg.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    // Same pins as the player (see the wiring table in the main README).
    cfg.gpio_cfg.bclk = GPIO_NUM_17;
    cfg.gpio_cfg.ws = GPIO_NUM_40;
    cfg.gpio_cfg.dout = GPIO_NUM_42;
    cfg.gpio_cfg.din = I2S_GPIO_UNUSED;
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx, &cfg));
    ESP_ERROR_CHECK(i2s_channel_enable(tx));
    int16_t samples[256 * 2];
    double phase = 0;
    const double tau = 6.28318530717958647692;
    const double step = tau * TONE_HZ / TONE_SAMPLE_RATE;
    const double amplitude = 32767.0 * TONE_SOURCE_PEAK * TONE_VOLUME_PERCENT / 100.0;
    bool announced = false;
    for (;;) {
        for (unsigned i = 0; i < 256; ++i) {
            const int16_t value = (int16_t)lround(sin(phase) * amplitude);
            samples[2*i] = value;
            samples[2*i+1] = value;
            phase += step;
            if (phase >= tau) phase -= tau;
        }
        size_t offset = 0;
        while (offset < sizeof(samples)) {
            size_t written = 0;
            ESP_ERROR_CHECK(i2s_channel_write(tx, (const uint8_t *)samples + offset,
                                            sizeof(samples) - offset, &written, portMAX_DELAY));
            ESP_ERROR_CHECK(written ? ESP_OK : ESP_FAIL);
            offset += written;
        }
        if (!announced) {
#ifdef ARDUINO
            Serial.println("tone playing");
#else
            puts("tone playing");
#endif
            announced = true;
        }
    }
}
