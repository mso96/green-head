#include "pcm.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    assert(pcm_clamp_volume(-1)==0 && pcm_clamp_volume(101)==100);
    assert(pcm_mix_scale(32767,32767,32768)==32767);
    assert(pcm_mix_scale(-32768,-32768,32768)==-32768);
    assert(pcm_mix_scale(32767,-32767,32768)==0);
    assert(pcm_mix_scale(12345,12345,0)==0);
    assert(pcm_mix_scale(10000,10000,60*32768/100)==5999);
    assert(pcm_mix_scale(10000,0,32768)==5000);
    puts("PASS: volume clamps, full-scale bounds, mono mix, mute, 60% scaling");
}
