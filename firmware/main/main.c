#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "bsp/esp-bsp.h"
#include "lvgl.h"
#include "audio_player.h"
#include "audio.h"
#include "display.h"
#include "library.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_heap_caps.h"
#include "esp_spiffs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static library_t *library;
static QueueHandle_t commands;
static SemaphoreHandle_t state_lock;
typedef enum { PLAY, PAUSE, PREV, NEXT, STOP, SELECT, VOLUME, SHUFFLE, REPEAT, AUDIO_EVENT } action_t;
typedef struct { action_t action; int value; } command_t;
typedef struct {
    int current, volume; bool shuffle, repeat, active;
    unsigned duration, kbps, khz, channels;
    char status[96]; unsigned revision;
} state_t;
static state_t state = {.current=-1,.volume=60};
static lv_obj_t *title, *status_label, *list, *rows[TRACK_LIMIT];
static void status(const char *message) { snprintf(state.status,sizeof(state.status),"%s",message); state.revision++; }

/* ---------- file info (duration / bitrate estimate) ---------- */
static void probe(FILE *f, const char *path) {
    unsigned char h[64]; long size;
    state.duration=0; state.kbps=0; state.khz=44; state.channels=2;
    fseek(f,0,SEEK_END); size=ftell(f); fseek(f,0,SEEK_SET);
    size_t n=fread(h,1,sizeof(h),f);
    const char *dot=strrchr(path,'.');
    if (dot && !strcasecmp(dot,".wav") && n>=44 && !memcmp(h,"RIFF",4)) {
        unsigned ch=h[22]|h[23]<<8, rate=h[24]|h[25]<<8|h[26]<<16|(unsigned)h[27]<<24;
        unsigned byterate=h[28]|h[29]<<8|h[30]<<16|(unsigned)h[31]<<24;
        state.channels=ch; state.khz=(rate+500)/1000; state.kbps=byterate*8/1000;
        if (byterate) state.duration=(unsigned)((size-44)/byterate);
    } else {
        long off=0;
        if (n>=10 && !memcmp(h,"ID3",3)) off=10+((h[6]&0x7f)<<21|(h[7]&0x7f)<<14|(h[8]&0x7f)<<7|(h[9]&0x7f));
        unsigned char fh[4];
        static const unsigned br1[16]={0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0};
        static const unsigned br2[16]={0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0};
        static const unsigned sr[3]={44100,48000,32000};
        for (int tries=0; tries<4096; tries++) {
            fseek(f,off+tries,SEEK_SET);
            if (fread(fh,1,4,f)!=4) break;
            if (fh[0]==0xff && (fh[1]&0xe0)==0xe0) {
                bool mpeg1=(fh[1]&0x18)==0x18; unsigned bi=fh[2]>>4, si=(fh[2]>>2)&3;
                if (bi==0||bi==15||si==3) continue;
                state.kbps=mpeg1?br1[bi]:br2[bi];
                unsigned rate=sr[si]; if(!mpeg1) rate/=((fh[1]&0x18)==0x10)?2:4;
                state.khz=(rate+500)/1000; state.channels=((fh[3]>>6)==3)?1:2;
                if (state.kbps) state.duration=(unsigned)((size-off)*8/(state.kbps*1000));
                break;
            }
        }
    }
    fseek(f,0,SEEK_SET);
}

static void audio_event(audio_player_cb_ctx_t *ctx) {
    command_t cmd={AUDIO_EVENT,ctx->audio_event};
    xQueueSend(commands,&cmd,portMAX_DELAY);
}
static void play_track(int index, bool *pending) {
    if (index<0 || index>=(int)library->count) return;
    FILE *file=fopen(library->tracks[index].path,"rb");
    if (!file) { audio_player_stop(); state.active=false; status("CANNOT OPEN FILE / CHECK SD CARD"); return; }
    probe(file,library->tracks[index].path);
    esp_err_t result=audio_player_play(file);
    if (result!=ESP_OK) { fclose(file); status("PLAYBACK FAILED TO START"); return; }
    state.current=index; state.active=true; *pending=true;
    ESP_LOGI("retroamp", "Playing %s (%us, %ukbps)", library->tracks[index].path, state.duration, state.kbps);
    status("LOADING...");
}
static void player_task(void *unused) {
    (void)unused;
    bool pending=false, ready=retro_audio_init()==ESP_OK;
    if (ready) audio_player_callback_register(audio_event,NULL);
    xSemaphoreTake(state_lock,portMAX_DELAY);
    if (!ready) status("AUDIO INIT FAILED");
    xSemaphoreGive(state_lock);
    command_t cmd;
    for (;;) {
        if (!xQueueReceive(commands,&cmd,portMAX_DELAY)) continue;
        xSemaphoreTake(state_lock,portMAX_DELAY);
        if (!ready) { xSemaphoreGive(state_lock); continue; }
        audio_player_state_t ps=audio_player_get_state();
        switch(cmd.action) {
        case VOLUME: state.volume=cmd.value; retro_audio_volume(cmd.value); break;
        case SHUFFLE: state.shuffle=!state.shuffle; break;
        case REPEAT: state.repeat=!state.repeat; break;
        case SELECT: play_track(cmd.value,&pending); break;
        case PREV: case NEXT:
            play_track(track_next(state.current,library->count,cmd.action==PREV?-1:1,state.shuffle,esp_random()),&pending); break;
        case PLAY:
            if (ps==AUDIO_PLAYER_STATE_PAUSE) audio_player_resume();
            else play_track(state.current<0?0:state.current,&pending);
            break;
        case PAUSE:
            if (ps==AUDIO_PLAYER_STATE_PLAYING) audio_player_pause();
            else if (ps==AUDIO_PLAYER_STATE_PAUSE) audio_player_resume();
            break;
        case STOP: state.active=false; pending=false; audio_player_stop(); status("STOPPED"); break;
        case AUDIO_EVENT:
            if(cmd.value==AUDIO_PLAYER_CALLBACK_EVENT_PLAYING || cmd.value==AUDIO_PLAYER_CALLBACK_EVENT_COMPLETED_PLAYING_NEXT) {
                if (pending) retro_audio_reset_clock();
                pending=false; status("PLAYING");
            } else if(cmd.value==AUDIO_PLAYER_CALLBACK_EVENT_PAUSE) status("PAUSED");
            else if(cmd.value==AUDIO_PLAYER_CALLBACK_EVENT_UNKNOWN_FILE_TYPE) { state.active=false; pending=false; status("UNSUPPORTED / BROKEN FILE"); }
            else if(cmd.value==AUDIO_PLAYER_CALLBACK_EVENT_IDLE && state.active && !pending) {
                if(state.repeat || state.shuffle || state.current+1<(int)library->count)
                    play_track(track_next(state.current,library->count,1,state.shuffle,esp_random()),&pending);
                else { state.active=false; status("END OF PLAYLIST"); }
            }
            break;
        default: break;
        }
        state.revision++;
        xSemaphoreGive(state_lock);
    }
}
static void action(lv_event_t *event) {
    command_t cmd={(action_t)(intptr_t)lv_event_get_user_data(event),0};
    if(cmd.action==VOLUME) cmd.value=lv_slider_get_value(lv_event_get_target(event));
    xQueueSend(commands,&cmd,0);
}
static void select_track(lv_event_t *event) {
    command_t cmd={SELECT,(int)(intptr_t)lv_event_get_user_data(event)};
    xQueueSend(commands,&cmd,0);
}

/* =================== CLASSIC 2.x STYLE SKIN =================== */
#define CH_HI    0xb9bccf
#define CH_LO    0x1e1f2c
#define CH_FACE  0x3c3e56
#define CH_FACE2 0x272839
#define LCD_BK   0x000000
#define LCD_TXT  0x00e400
#define LCD_DIM  0x0a3a0a
#define SEL_BG   0x0000c6
#define PL_TXT   0x00e400
#define PL_CUR   0xffffff
#define BTN_TXT  0x10111a
#define VIS_BARS RETRO_BANDS

static lv_obj_t *bars[VIS_BARS], *caps[VIS_BARS], *seg[4][7], *colon[2], *state_icon;
static lv_obj_t *kbps_lbl, *khz_lbl, *mono_lbl, *stereo_lbl, *pos_thumb, *shuffle_btn, *repeat_btn, *pl_time;
static lv_obj_t *playlist_win, *pl_bottom;
static int bar_val[VIS_BARS], cap_val[VIS_BARS], cap_hold[VIS_BARS];
#define VIS_Y 44
#define VIS_H 30
#define POS_X 10
#define POS_W 428
#define THUMB_W 30
#define PL_Y 206
#define PL_H 162

static lv_obj_t *rect(lv_obj_t *p,int x,int y,int w,int h,uint32_t c1,uint32_t c2) {
    lv_obj_t *o=lv_obj_create(p); lv_obj_remove_style_all(o);
    lv_obj_set_pos(o,x,y); lv_obj_set_size(o,w,h);
    lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);
    lv_obj_set_style_bg_color(o,lv_color_hex(c1),0);
    if (c2!=c1) { lv_obj_set_style_bg_grad_color(o,lv_color_hex(c2),0); lv_obj_set_style_bg_grad_dir(o,LV_GRAD_DIR_VER,0); }
    lv_obj_clear_flag(o,LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_CLICKABLE);
    return o;
}
/* bevelled box as ONE object: light top/left border, dark bottom/right outline-ish */
static lv_obj_t *bevel(lv_obj_t *p,int x,int y,int w,int h,uint32_t face,bool sunken) {
    lv_obj_t *o=rect(p,x,y,w,h,face,face);
    lv_obj_set_style_border_width(o,1,0);
    lv_obj_set_style_border_side(o,LV_BORDER_SIDE_TOP|LV_BORDER_SIDE_LEFT,0);
    lv_obj_set_style_border_color(o,lv_color_hex(sunken?CH_LO:CH_HI),0);
    lv_obj_set_style_outline_width(o,1,0);
    lv_obj_set_style_outline_color(o,lv_color_hex(sunken?CH_HI:CH_LO),0);
    lv_obj_set_style_outline_pad(o,0,0);
    return o;
}
static lv_obj_t *txt(lv_obj_t *p,int x,int y,const char *s,const lv_font_t *f,uint32_t c) {
    lv_obj_t *o=lv_label_create(p); lv_obj_set_pos(o,x,y); lv_label_set_text(o,s);
    lv_obj_set_style_text_font(o,f,0); lv_obj_set_style_text_color(o,lv_color_hex(c),0);
    return o;
}
static void ridges(lv_obj_t *p,int x,int y,int w) {
    for (int i=0;i<4;i++) { rect(p,x,y+i*3,w,1,0x9a9dd0,0x9a9dd0); rect(p,x,y+i*3+1,w,1,0x15162a,0x15162a); }
}
static lv_obj_t *titlebar(lv_obj_t *p,int w,const char *name) {
    lv_obj_t *tb=rect(p,0,0,w,18,0x4b4e86,0x262849);
    int tw=(int)strlen(name)*8+16, tx=(w-tw)/2;
    ridges(tb,8,3,tx-14); ridges(tb,tx+tw+6,3,w-(tx+tw+6)-24);
    txt(tb,tx+8,5,name,&lv_font_unscii_8,0xe8e8ff);
    lv_obj_t *xb=bevel(tb,w-18,3,12,12,0x8a8db0,false);
    txt(xb,2,2,"x",&lv_font_unscii_8,BTN_TXT);
    return tb;
}
static lv_obj_t *tbtn(lv_obj_t *p,int x,int y,int w,int h,const char *sym,lv_event_cb_t cb,void *ud) {
    lv_obj_t *b=lv_button_create(p);
    lv_obj_set_pos(b,x,y); lv_obj_set_size(b,w,h);
    lv_obj_set_style_radius(b,0,0); lv_obj_set_style_shadow_width(b,0,0); lv_obj_set_style_pad_all(b,0,0);
    lv_obj_set_style_bg_color(b,lv_color_hex(0xb3b6cc),0);
    lv_obj_set_style_bg_grad_color(b,lv_color_hex(0x6b6e8a),0);
    lv_obj_set_style_bg_grad_dir(b,LV_GRAD_DIR_VER,0);
    lv_obj_set_style_bg_color(b,lv_color_hex(0x55586e),LV_STATE_PRESSED);
    lv_obj_set_style_bg_grad_color(b,lv_color_hex(0x9598b0),LV_STATE_PRESSED);
    lv_obj_set_style_border_width(b,2,0);
    lv_obj_set_style_border_side(b,LV_BORDER_SIDE_RIGHT|LV_BORDER_SIDE_BOTTOM,0);
    lv_obj_set_style_border_color(b,lv_color_hex(0x25263a),0);
    lv_obj_set_style_border_side(b,LV_BORDER_SIDE_TOP|LV_BORDER_SIDE_LEFT,LV_STATE_PRESSED);
    lv_obj_set_style_outline_width(b,1,0); lv_obj_set_style_outline_color(b,lv_color_hex(0x08080e),0);
    lv_obj_set_style_text_color(b,lv_color_hex(BTN_TXT),0);
    if (cb) lv_obj_add_event_cb(b,cb,LV_EVENT_CLICKED,ud);
    lv_obj_t *l=lv_label_create(b); lv_label_set_text(l,sym); lv_obj_center(l);
    lv_obj_set_style_text_font(l,&lv_font_montserrat_14,0);
    return b;
}
static lv_obj_t *toggle(lv_obj_t *p,int x,int y,int w,int h,const char *name,action_t cmd) {
    lv_obj_t *b=tbtn(p,x,y,w,h,name,action,(void *)(intptr_t)cmd);
    lv_obj_t *l=lv_obj_get_child(b,0);
    lv_obj_set_style_text_font(l,&lv_font_unscii_8,0);
    lv_obj_align(l,LV_ALIGN_CENTER,5,0);
    lv_obj_t *led=rect(b,5,h/2-3,6,6,0x123012,0x123012);
    lv_obj_set_style_bg_color(led,lv_color_hex(0x30ff30),LV_STATE_USER_1);
    return b;
}
static void led_set(lv_obj_t *btn,bool on) {
    lv_obj_t *led=lv_obj_get_child(btn,1);
    if(on) lv_obj_add_state(led,LV_STATE_USER_1); else lv_obj_remove_state(led,LV_STATE_USER_1);
}
/* 7-segment LCD digits */
static const uint8_t SEGS[10]={0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
static void digit_make(lv_obj_t *p,int d,int x,int y) {
    const int W=17,H=30,T=3;
    int pos[7][4]={{x+T,y,W-2*T,T},{x+W-T,y+T,T,H/2-T-1},{x+W-T,y+H/2+1,T,H/2-T-1},{x+T,y+H-T,W-2*T,T},
                   {x,y+H/2+1,T,H/2-T-1},{x,y+T,T,H/2-T-1},{x+T,y+H/2-1,W-2*T,T}};
    for(int s=0;s<7;s++) {
        seg[d][s]=rect(p,pos[s][0],pos[s][1],pos[s][2],pos[s][3],LCD_DIM,LCD_DIM);
        lv_obj_set_style_bg_color(seg[d][s],lv_color_hex(LCD_TXT),LV_STATE_USER_1);
    }
}
static void digit_set(int d,int v) {
    uint8_t m=v<0?0:SEGS[v%10];
    for(int s=0;s<7;s++) { if(m&(1<<s)) lv_obj_add_state(seg[d][s],LV_STATE_USER_1); else lv_obj_remove_state(seg[d][s],LV_STATE_USER_1); }
}
static void big_list(lv_event_t *e) {
    (void)e;
    static bool big=false; big=!big;
    int y=big?0:PL_Y, h=big?368:PL_H;
    lv_obj_set_y(playlist_win,y); lv_obj_set_height(playlist_win,h);
    lv_obj_set_height(list,h-44); lv_obj_set_y(pl_bottom,h-21);
    lv_obj_move_foreground(playlist_win);
}

static void refresh(lv_timer_t *timer) {
    (void)timer;
    state_t snap;
    if(!xSemaphoreTake(state_lock,0)) return;
    snap=state; xSemaphoreGive(state_lock);
    static unsigned revision=UINT32_MAX; static int previous=-1;
    if(revision!=snap.revision) {
        revision=snap.revision;
        lv_label_set_text(status_label,snap.status);
        if(snap.current>=0) {
            char t[220]; unsigned d=snap.duration;
            snprintf(t,sizeof(t),"%d. %s (%u:%02u)  ***  ",snap.current+1,track_name(&library->tracks[snap.current]),d/60,d%60);
            lv_label_set_text(title,t);
            char k[8]; snprintf(k,sizeof(k),"%3u",snap.kbps); lv_label_set_text(kbps_lbl,k);
            snprintf(k,sizeof(k),"%2u",snap.khz); lv_label_set_text(khz_lbl,k);
        }
        lv_obj_set_style_text_color(mono_lbl,lv_color_hex(snap.active&&snap.channels==1?LCD_TXT:LCD_DIM),0);
        lv_obj_set_style_text_color(stereo_lbl,lv_color_hex(snap.active&&snap.channels==2?LCD_TXT:LCD_DIM),0);
        led_set(shuffle_btn,snap.shuffle); led_set(repeat_btn,snap.repeat);
        if(previous!=snap.current) {
            if(previous>=0) { lv_obj_set_style_bg_opa(rows[previous],LV_OPA_TRANSP,0); lv_obj_set_style_text_color(rows[previous],lv_color_hex(PL_TXT),0); }
            if(snap.current>=0) { lv_obj_set_style_bg_opa(rows[snap.current],LV_OPA_COVER,0); lv_obj_set_style_text_color(rows[snap.current],lv_color_hex(PL_CUR),0); lv_obj_scroll_to_view(rows[snap.current],LV_ANIM_OFF); }
            previous=snap.current;
        }
    }
    audio_player_state_t ps=audio_player_get_state();
    bool playing=ps==AUDIO_PLAYER_STATE_PLAYING;
    lv_label_set_text(state_icon,playing?LV_SYMBOL_PLAY:ps==AUDIO_PLAYER_STATE_PAUSE?LV_SYMBOL_PAUSE:LV_SYMBOL_STOP);
    unsigned sec=snap.active?retro_audio_elapsed():0;
    static unsigned blink; blink++;
    bool show=!(ps==AUDIO_PLAYER_STATE_PAUSE && (blink/12)%2);
    int m=sec/60; if(m>99) m=99;
    digit_set(0,show?m/10:-1); digit_set(1,show?m%10:-1); digit_set(2,show?(int)(sec%60)/10:-1); digit_set(3,show?(int)sec%10:-1);
    for(int i=0;i<2;i++) lv_obj_set_style_bg_color(colon[i],lv_color_hex(show?LCD_TXT:LCD_DIM),0);
    int range=POS_W-THUMB_W-4;
    int px=(snap.active&&snap.duration)?(int)((sec>snap.duration?snap.duration:sec)*range/snap.duration):0;
    lv_obj_set_x(pos_thumb,POS_X+2+px);
    char pt[24]; snprintf(pt,sizeof(pt),"%u:%02u/%u:%02u",sec/60,sec%60,snap.duration/60,snap.duration%60);
    lv_label_set_text(pl_time,pt);
    unsigned char spec[VIS_BARS]; if(playing) retro_audio_spectrum(spec); else memset(spec,0,sizeof(spec));
    for(int i=0;i<VIS_BARS;i++) {
        int target=spec[i]*VIS_H/100;
        if(target>bar_val[i]) bar_val[i]=target; else bar_val[i]-=(bar_val[i]-target)/3+1;
        if(bar_val[i]<0) bar_val[i]=0;
        if(bar_val[i]>=cap_val[i]) { cap_val[i]=bar_val[i]; cap_hold[i]=10; }
        else if(cap_hold[i]>0) cap_hold[i]--; else if(cap_val[i]>0) cap_val[i]--;
        int h=bar_val[i]?bar_val[i]:1;
        lv_obj_set_height(bars[i],h); lv_obj_set_y(bars[i],VIS_Y+VIS_H-h);
        lv_obj_set_style_opa(bars[i],bar_val[i]?LV_OPA_COVER:LV_OPA_TRANSP,0);
        lv_obj_set_y(caps[i],VIS_Y+VIS_H-cap_val[i]-1);
        lv_obj_set_style_opa(caps[i],cap_val[i]?LV_OPA_COVER:LV_OPA_TRANSP,0);
    }
}


static void create_ui(void) {
    lv_obj_t *scr=lv_screen_active();
    lv_obj_set_style_bg_color(scr,lv_color_hex(0x000000),0);
    lv_obj_clear_flag(scr,LV_OBJ_FLAG_SCROLLABLE);

    /* ===== MAIN WINDOW ===== */
    lv_obj_t *page_main=rect(scr,0,0,448,368,0x000000,0x000000);
    lv_obj_t *mw=rect(page_main,0,0,448,204,CH_FACE,CH_FACE2);
    lv_obj_set_style_border_width(mw,1,0); lv_obj_set_style_border_color(mw,lv_color_hex(0x7d80a0),0);
    titlebar(mw,448,"GREEN HEAD AMP");
    bevel(mw,2,22,6,84,0x262838,true);                     /* clutterbar */

    /* display box */
    lv_obj_t *disp=bevel(mw,10,22,176,84,LCD_BK,true);
    state_icon=txt(disp,8,10,LV_SYMBOL_STOP,&lv_font_montserrat_14,LCD_TXT);
    digit_make(disp,0,36,6); digit_make(disp,1,59,6);
    colon[0]=rect(disp,82,13,3,3,LCD_TXT,LCD_TXT); colon[1]=rect(disp,82,25,3,3,LCD_TXT,LCD_TXT);
    digit_make(disp,2,90,6); digit_make(disp,3,113,6);
    for(int i=0;i<VIS_BARS;i++) {
        int x=8+i*10;
        bars[i]=rect(disp,x,VIS_Y+VIS_H-1,8,1,0xff3010,0x18c818);
        caps[i]=rect(disp,x,VIS_Y+VIS_H-1,8,1,0xbdbdbd,0xbdbdbd);
        lv_obj_set_style_opa(caps[i],LV_OPA_TRANSP,0);
    }

    /* song title marquee */
    lv_obj_t *tt=bevel(mw,192,22,248,22,LCD_BK,true);
    title=txt(tt,5,3,"GREEN HEAD AMP  ***  PICK A TRACK  ***  ",&lv_font_unscii_16,LCD_TXT);
    lv_obj_set_width(title,238); lv_label_set_long_mode(title,LV_LABEL_LONG_SCROLL_CIRCULAR);

    /* kbps / khz / mono stereo */
    lv_obj_t *kb=bevel(mw,192,50,30,16,LCD_BK,true);
    kbps_lbl=txt(kb,3,4,"---",&lv_font_unscii_8,LCD_TXT);
    txt(mw,226,54,"kbps",&lv_font_unscii_8,0xd0d0e0);
    lv_obj_t *kh=bevel(mw,266,50,22,16,LCD_BK,true);
    khz_lbl=txt(kh,3,4,"--",&lv_font_unscii_8,LCD_TXT);
    txt(mw,292,54,"kHz",&lv_font_unscii_8,0xd0d0e0);
    mono_lbl=txt(mw,340,54,"mono",&lv_font_unscii_8,LCD_DIM);
    stereo_lbl=txt(mw,384,54,"stereo",&lv_font_unscii_8,LCD_DIM);

    /* volume + balance + EQ/PL */
    lv_obj_t *vol=lv_slider_create(mw);
    lv_obj_set_pos(vol,196,80); lv_obj_set_size(vol,140,9);
    lv_slider_set_range(vol,0,100); lv_slider_set_value(vol,60,LV_ANIM_OFF);
    lv_obj_set_style_radius(vol,0,LV_PART_MAIN); lv_obj_set_style_radius(vol,0,LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(vol,lv_color_hex(0x101018),LV_PART_MAIN); lv_obj_set_style_bg_opa(vol,LV_OPA_COVER,LV_PART_MAIN);
    lv_obj_set_style_border_width(vol,1,LV_PART_MAIN); lv_obj_set_style_border_color(vol,lv_color_hex(CH_LO),LV_PART_MAIN);
    lv_obj_set_style_bg_color(vol,lv_color_hex(0x1fb51f),LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_color(vol,lv_color_hex(0xe0c000),LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_dir(vol,LV_GRAD_DIR_HOR,LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(vol,lv_color_hex(0xc8cbe0),LV_PART_KNOB);
    lv_obj_set_style_radius(vol,0,LV_PART_KNOB);
    lv_obj_set_style_border_width(vol,1,LV_PART_KNOB); lv_obj_set_style_border_color(vol,lv_color_hex(0x15151f),LV_PART_KNOB);
    lv_obj_set_style_pad_hor(vol,6,LV_PART_KNOB); lv_obj_set_style_pad_ver(vol,5,LV_PART_KNOB);
    lv_obj_add_event_cb(vol,action,LV_EVENT_VALUE_CHANGED,(void *)(intptr_t)VOLUME);
    lv_obj_remove_flag(vol,LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_t *bal=bevel(mw,346,80,44,9,0x101018,true);
    rect(bal,17,0,9,8,0xc8cbe0,0x8a8db0);
    lv_obj_t *eq=tbtn(mw,396,77,22,15,"",NULL,NULL);
    txt(eq,3,3,"EQ",&lv_font_unscii_8,BTN_TXT);
    lv_obj_t *pl=tbtn(mw,418,77,22,15,"",big_list,NULL);
    txt(pl,3,3,"PL",&lv_font_unscii_8,BTN_TXT);

    /* position bar */
    bevel(mw,POS_X,112,POS_W,14,0x14141e,true);
    pos_thumb=rect(mw,POS_X+2,114,THUMB_W,10,0xc8cbe0,0x6b6e8a);
    lv_obj_set_style_border_width(pos_thumb,1,0); lv_obj_set_style_border_color(pos_thumb,lv_color_hex(0x15151f),0);

    /* transport (big buttons) */
    int bx=10, by=132, bw=54, bh=64;
    tbtn(mw,bx,by,bw,bh,LV_SYMBOL_PREV,action,(void *)(intptr_t)PREV);
    tbtn(mw,bx+bw,by,bw,bh,LV_SYMBOL_PLAY,action,(void *)(intptr_t)PLAY);
    tbtn(mw,bx+bw*2,by,bw,bh,LV_SYMBOL_PAUSE,action,(void *)(intptr_t)PAUSE);
    tbtn(mw,bx+bw*3,by,bw,bh,LV_SYMBOL_STOP,action,(void *)(intptr_t)STOP);
    tbtn(mw,bx+bw*4,by,bw,bh,LV_SYMBOL_NEXT,action,(void *)(intptr_t)NEXT);
    tbtn(mw,bx+bw*5+6,by,46,bh,LV_SYMBOL_EJECT,big_list,NULL);
    for (int i=0;i<6;i++) {   /* bigger symbols */
        lv_obj_t *b=lv_obj_get_child(mw,-1-i);
        lv_obj_set_style_text_font(lv_obj_get_child(b,0),&lv_font_montserrat_24,0);
    }
    shuffle_btn=toggle(mw,334,by,106,30,"SHUFFLE",SHUFFLE);
    repeat_btn=toggle(mw,334,by+34,106,30,"REPEAT",REPEAT);
    status_label=txt(mw,0,0,"",&lv_font_unscii_8,0x9ea2c2);
    lv_obj_add_flag(status_label,LV_OBJ_FLAG_HIDDEN);

    /* ===== PLAYLIST WINDOW ===== */
    playlist_win=rect(page_main,0,PL_Y,448,PL_H,CH_FACE,CH_FACE2);
    lv_obj_set_style_border_width(playlist_win,1,0); lv_obj_set_style_border_color(playlist_win,lv_color_hex(0x7d80a0),0);
    titlebar(playlist_win,448,"PLAYLIST EDITOR");
    list=lv_obj_create(playlist_win); lv_obj_remove_style_all(list);
    lv_obj_set_pos(list,6,21); lv_obj_set_size(list,436,PL_H-44);
    lv_obj_set_style_bg_color(list,lv_color_hex(LCD_BK),0); lv_obj_set_style_bg_opa(list,LV_OPA_COVER,0);
    lv_obj_set_style_border_width(list,1,0); lv_obj_set_style_border_color(list,lv_color_hex(CH_LO),0);
    lv_obj_add_flag(list,LV_OBJ_FLAG_SCROLLABLE); lv_obj_set_scroll_dir(list,LV_DIR_VER);
    lv_obj_set_style_text_font(list,&lv_font_unscii_16,0);
    if(!library->count) txt(list,8,8,"Add MP3s to /Music on the SD card",&lv_font_unscii_8,PL_TXT);
    for(size_t i=0;i<library->count;i++) {
        rows[i]=rect(list,1,1+(int)i*22,432,22,SEL_BG,SEL_BG);
        lv_obj_set_style_bg_opa(rows[i],LV_OPA_TRANSP,0);
        lv_obj_set_style_text_color(rows[i],lv_color_hex(PL_TXT),0);
        lv_obj_add_flag(rows[i],LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(rows[i],select_track,LV_EVENT_CLICKED,(void *)(intptr_t)i);
        char n[300]; snprintf(n,sizeof(n),"%u. %s",(unsigned)i+1,track_name(&library->tracks[i]));
        char *dot=strrchr(n,'.'); if(dot && dot>n+4) *dot=0;
        lv_obj_t *l=lv_label_create(rows[i]); lv_label_set_text(l,n);
        lv_obj_set_pos(l,6,3); lv_obj_set_width(l,420); lv_label_set_long_mode(l,LV_LABEL_LONG_DOT);
    }
    pl_bottom=rect(playlist_win,1,PL_H-21,446,20,CH_FACE,CH_FACE2);
    const char *pb[]={"ADD","REM","SEL","MISC"};
    for(int i=0;i<4;i++) { lv_obj_t *b=bevel(pl_bottom,6+i*42,3,38,14,0x9ea1ba,false); txt(b,4,3,pb[i],&lv_font_unscii_8,BTN_TXT); }
    lv_obj_t *tbx=bevel(pl_bottom,250,3,104,14,LCD_BK,true);
    pl_time=txt(tbx,4,3,"0:00/0:00",&lv_font_unscii_8,LCD_TXT);
    char tot[24]; snprintf(tot,sizeof(tot),"%u trk",(unsigned)library->count);
    txt(pl_bottom,366,6,tot,&lv_font_unscii_8,0xd0d0e0);

    lv_timer_create(refresh,40,NULL);
}

void app_main(void) {
    library=heap_caps_calloc(1,sizeof(*library),MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    assert(library);
    state_lock=xSemaphoreCreateMutex(); commands=xQueueCreate(32,sizeof(command_t));
    assert(state_lock && commands);
    lv_display_t *display=retro_display_start();
    if(!display) { ESP_LOGE("retroamp","Display initialization failed"); return; }
    bsp_display_brightness_set(65);
    if(bsp_sdcard_mount()==ESP_OK) library_scan(library,BSP_SD_MOUNT_POINT "/Music");
    if(library->count) status("SD CARD / PICK A TRACK");
    else {
        const esp_vfs_spiffs_conf_t flash = {.base_path="/spiffs",.partition_label="storage",.max_files=5,.format_if_mount_failed=false};
        if(esp_vfs_spiffs_register(&flash)==ESP_OK) library_scan(library,"/spiffs");
        status(library->count ? "DEMOS / PICK A TRACK" : "NO MUSIC / ADD MP3s");
    }
    ESP_LOGI("retroamp", "Library ready: %u tracks", (unsigned)library->count);
    if(bsp_display_lock(0)) {
        lv_display_set_rotation(display,LV_DISPLAY_ROTATION_90);
        create_ui(); bsp_display_unlock();
    }
    assert(xTaskCreate(player_task,"retroamp",8192,NULL,4,NULL)==pdPASS);
}
