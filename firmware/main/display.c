#include "display.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "esp_lcd_touch.h"
#include "esp_lvgl_port_touch.h"
#include "bsp/touch.h"
#include "esp_lvgl_port.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"

static void round_area(lv_event_t *event) {
    lv_area_t *area=lv_event_get_param(event);
    area->x1 &= ~1; area->y1 &= ~1;
    area->x2 |= 1; area->y2 |= 1;
}
lv_display_t *retro_display_start(void) {
    lvgl_port_cfg_t port=ESP_LVGL_PORT_INIT_CONFIG();
    ESP_ERROR_CHECK(lvgl_port_init(&port));
    esp_lcd_panel_handle_t panel=NULL;
    esp_lcd_panel_io_handle_t io=NULL;
    bsp_display_config_t panel_config={0};
    ESP_ERROR_CHECK(bsp_display_new(&panel_config,&panel,&io));
    esp_lcd_touch_handle_t touch=NULL;
    ESP_ERROR_CHECK(bsp_touch_new(NULL,&touch));
    // CO5300 is a QSPI panel. RGB registration installs callbacks into the
    // wrong panel structure; use the port's SPI transaction-complete path.
    lvgl_port_display_cfg_t config={
        .io_handle=io,.panel_handle=panel,
        .buffer_size=368*20,.double_buffer=false,
        .hres=368,.vres=448,.color_format=LV_COLOR_FORMAT_RGB565,
        .flags={.sw_rotate=true,.swap_bytes=true,.buff_dma=false},
    };
    lv_display_t *display=lvgl_port_add_disp(&config);
    if(!display) return NULL;
    lvgl_port_touch_cfg_t touch_config={.disp=display,.handle=touch};
    if(!lvgl_port_add_touch(&touch_config)) return NULL;
    if(lvgl_port_lock(0)) {
        lv_display_add_event_cb(display,round_area,LV_EVENT_INVALIDATE_AREA,NULL);
        lvgl_port_unlock();
    }
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel,true));
    ESP_LOGI("retroamp-display","QSPI display and touch registered");
    return display;
}
