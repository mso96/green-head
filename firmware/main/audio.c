#include "audio.h"
#include "pcm.h"
#include <stdbool.h>
#include <stdatomic.h>
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "audio_player.h"
#include <math.h>
#include <string.h>

static const char *TAG = "retroamp-max98357";
static i2s_chan_handle_t tx;
static atomic_int volume = 60;
static atomic_bool muted = true, reset_clock;
static atomic_uint elapsed_ms, peak;
static unsigned rate_hz = 44100, channels = 2;
static uint64_t sample_frames;
static int applied_gain;
/* --- 10-band graphic EQ (RBJ peaking biquads) --- */
#include "freertos/FreeRTOS.h"
static const float eq_hz[RETRO_EQ_BANDS]={60,170,310,600,1000,3000,6000,12000,14000,16000};
static portMUX_TYPE eq_mux=portMUX_INITIALIZER_UNLOCKED;
static struct { bool on; int pre; int8_t g[RETRO_EQ_BANDS]; unsigned ver; } eq_req;
static unsigned eq_ver_applied=~0u, eq_rate_applied;
static bool eq_on;
static float eq_pre=1.0f, eq_c[RETRO_EQ_BANDS][5], eq_z[RETRO_EQ_BANDS][2];
static void eq_update(void) {
    bool on; int pre; int8_t g[RETRO_EQ_BANDS]; unsigned ver;
    taskENTER_CRITICAL(&eq_mux);
    on=eq_req.on; pre=eq_req.pre; memcpy(g,eq_req.g,sizeof(g)); ver=eq_req.ver;
    taskEXIT_CRITICAL(&eq_mux);
    if (ver==eq_ver_applied && rate_hz==eq_rate_applied) return;
    eq_ver_applied=ver; eq_rate_applied=rate_hz; eq_on=on;
    eq_pre=powf(10.0f,pre/20.0f);
    for (int b=0;b<RETRO_EQ_BANDS;b++) {
        float f=eq_hz[b];
        if (!on || g[b]==0 || f>=0.45f*rate_hz) { eq_c[b][0]=1; eq_c[b][1]=eq_c[b][2]=eq_c[b][3]=eq_c[b][4]=0; continue; }
        float A=powf(10.0f,g[b]/40.0f), w0=2.0f*(float)M_PI*f/rate_hz, cs=cosf(w0), al=sinf(w0)/(2.0f*1.1f);
        float a0=1+al/A;
        eq_c[b][0]=(1+al*A)/a0; eq_c[b][1]=(-2*cs)/a0; eq_c[b][2]=(1-al*A)/a0;
        eq_c[b][3]=(-2*cs)/a0;  eq_c[b][4]=(1-al/A)/a0;
    }
}
static inline float eq_run(float x) {
    if (!eq_on) return x;
    x*=eq_pre;
    for (int b=0;b<RETRO_EQ_BANDS;b++) {
        float *c=eq_c[b], *z=eq_z[b];
        float y=c[0]*x+z[0];
        z[0]=c[1]*x-c[3]*y+z[1];
        z[1]=c[2]*x-c[4]*y;
        x=y;
    }
    return x;
}
void retro_eq_set(bool on, int preamp_db, const int8_t gains[RETRO_EQ_BANDS]) {
    taskENTER_CRITICAL(&eq_mux);
    eq_req.on=on; eq_req.pre=preamp_db; memcpy(eq_req.g,gains,RETRO_EQ_BANDS); eq_req.ver++;
    taskEXIT_CRITICAL(&eq_mux);
}
/* --- simple 16-band spectrum (Goertzel) for the visualizer --- */
#define SPEC_N 256
static float spec_buf[SPEC_N];
static size_t spec_fill;
static atomic_uchar spec_level[RETRO_BANDS];
static const float spec_hz[RETRO_BANDS]={60,90,140,210,320,480,720,1000,1400,2000,2800,3900,5400,7500,10000,13000};
static float spec_window[SPEC_N];
static bool spec_ready;
static void spectrum_run(void) {
    if (!spec_ready) { for (int i=0;i<SPEC_N;i++) spec_window[i]=0.5f-0.5f*cosf(2*M_PI*i/(SPEC_N-1)); spec_ready=true; }
    for (int b=0;b<RETRO_BANDS;b++) {
        float w=2.0f*M_PI*spec_hz[b]/(float)rate_hz, c=2.0f*cosf(w), s1=0, s2=0;
        for (int i=0;i<SPEC_N;i++) { float s0=spec_buf[i]*spec_window[i]+c*s1-s2; s2=s1; s1=s0; }
        float p=s1*s1+s2*s2-c*s1*s2; if (p<1e-9f) p=1e-9f;
        float db=10.0f*log10f(p);              /* ~0..80 for full-scale input */
        int v=(int)((db-28.0f)*100.0f/50.0f);  /* map 28..78 dB -> 0..100 */
        if (v<0) v=0;
        if (v>100) v=100;
        atomic_store(&spec_level[b],(unsigned char)v);
    }
}

static esp_err_t format(uint32_t rate, uint32_t bits, i2s_slot_mode_t ch) {
    if (bits != 16 || rate < 8000 || rate > 96000) return ESP_ERR_NOT_SUPPORTED;
    ESP_RETURN_ON_ERROR(i2s_channel_disable(tx), TAG, "disable TX");
    i2s_std_clk_config_t clock = I2S_STD_CLK_DEFAULT_CONFIG(rate);
    ESP_RETURN_ON_ERROR(i2s_channel_reconfig_std_clock(tx, &clock), TAG, "sample rate");
    ESP_RETURN_ON_ERROR(i2s_channel_enable(tx), TAG, "enable TX");
    rate_hz = rate;
    channels = ch == I2S_SLOT_MODE_STEREO ? 2 : 1;
    ESP_LOGI(TAG,"PCM16 stereo I2S output at %lu Hz",(unsigned long)rate);
    return ESP_OK;
}
static esp_err_t mute(AUDIO_PLAYER_MUTE_SETTING setting) {
    atomic_store(&muted, setting == AUDIO_PLAYER_MUTE);
    if (setting == AUDIO_PLAYER_MUTE) {
        applied_gain = 0;
        atomic_store(&peak, 0);
    }
    return ESP_OK;
}
static esp_err_t write_pcm(void *buffer, size_t len, size_t *written, uint32_t timeout_ms) {
    if (!buffer || !written || len % (2 * channels)) return ESP_ERR_INVALID_ARG;
    *written = 0;
    const int16_t *input = buffer;
    size_t frames = len / (2 * channels);
    int16_t output[512];
    if (atomic_exchange(&reset_clock, false)) sample_frames = 0;
    eq_update();
    unsigned block_peak = 0;
    for (size_t offset = 0; offset < frames;) {
        size_t count = frames-offset > 256 ? 256 : frames-offset;
        int target = atomic_load(&muted) ? 0 : atomic_load(&volume) * 32768 / 100;
        for (size_t i=0; i<count; ++i) {
            // About 23 ms full-range fade at 44.1 kHz avoids hard gain jumps.
            if (applied_gain < target) { applied_gain += 32; if (applied_gain > target) applied_gain=target; }
            if (applied_gain > target) { applied_gain -= 32; if (applied_gain < target) applied_gain=target; }
            int16_t left=input[(offset+i)*channels];
            int16_t right=channels==2 ? input[(offset+i)*2+1] : left;
            float mono=eq_run(((float)left+(float)right)*0.5f);
            float scaled=mono*(applied_gain/32768.0f);
            if (scaled>32767.0f) scaled=32767.0f;
            if (scaled<-32768.0f) scaled=-32768.0f;
            int16_t value=(int16_t)scaled;
            spec_buf[spec_fill++]=scaled*(1.0f/32768.0f);
            if (spec_fill==SPEC_N) { spectrum_run(); spec_fill=0; }
            output[2*i]=value; output[2*i+1]=value;
            unsigned magnitude=value < 0 ? -(int32_t)value : value;
            if (magnitude > block_peak) block_peak=magnitude;
        }
        size_t sent=0;
        while(sent < count * 4) {
            size_t n=0;
            esp_err_t result=i2s_channel_write(tx,(uint8_t *)output+sent,count*4-sent,&n,timeout_ms);
            if (result!=ESP_OK) return result;
            if (!n) return ESP_FAIL;
            sent+=n;
        }
        offset+=count;
        *written+=count*2*channels;
        sample_frames+=count;
    }
    atomic_store(&elapsed_ms,(unsigned)(sample_frames*1000/rate_hz));
    atomic_store(&peak,block_peak*100/32768);
    return ESP_OK;
}
esp_err_t retro_audio_init(void) {
    i2s_chan_config_t channel=I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0,I2S_ROLE_MASTER);
    channel.auto_clear=true;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&channel,&tx,NULL),TAG,"create TX");
    i2s_std_config_t cfg={
        .clk_cfg=I2S_STD_CLK_DEFAULT_CONFIG(44100),
        .slot_cfg=I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,I2S_SLOT_MODE_STEREO),
        .gpio_cfg={.mclk=I2S_GPIO_UNUSED,.bclk=GPIO_NUM_17,.ws=GPIO_NUM_40,
                   .dout=GPIO_NUM_42,.din=I2S_GPIO_UNUSED},
    };
    esp_err_t result=i2s_channel_init_std_mode(tx,&cfg);
    if(result!=ESP_OK) { i2s_del_channel(tx); tx=NULL; return result; }
    result=i2s_channel_enable(tx);
    if(result!=ESP_OK) { i2s_del_channel(tx); tx=NULL; return result; }
    audio_player_config_t player={.mute_fn=mute,.clk_set_fn=format,.write_fn=write_pcm,
                                 .priority=5,.coreID=0,.force_stereo=true};
    result=audio_player_new(player);
    if(result!=ESP_OK) { i2s_channel_disable(tx); i2s_del_channel(tx); tx=NULL; return result; }
    ESP_LOGI(TAG,"MAX98357A ready: BCLK=17 WS=40 DOUT=42, software volume=60%%");
    return ESP_OK;
}
void retro_audio_volume(int value) { atomic_store(&volume,pcm_clamp_volume(value)); }
unsigned retro_audio_elapsed(void) { return atomic_load(&elapsed_ms)/1000; }
void retro_audio_spectrum(unsigned char out[RETRO_BANDS]) { for (int b=0;b<RETRO_BANDS;b++) out[b]=atomic_load(&spec_level[b]); }
void retro_audio_spectrum_clear(void) { for (int b=0;b<RETRO_BANDS;b++) atomic_store(&spec_level[b],0); }
unsigned retro_audio_peak(void) { return atomic_exchange(&peak,0); }
void retro_audio_reset_clock(void) { atomic_store(&reset_clock,true); atomic_store(&elapsed_ms,0); }
