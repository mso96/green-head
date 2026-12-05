idf_component_register(SRCS "main.c" "display.c" "audio.c" "library.c" INCLUDE_DIRS "."
    REQUIRES esp_lcd_touch esp_lvgl_port esp32_s3_touch_amoled_1_8 esp_driver_i2s esp_driver_i2c esp_timer fatfs spiffs)
idf_component_get_property(LVGL_LIB lvgl__lvgl COMPONENT_LIB)
target_compile_options(${LVGL_LIB} PRIVATE -Wno-error=attributes)
idf_component_get_property(PLAYER_LIB chmorgan__esp-audio-player COMPONENT_LIB)
target_link_libraries(${PLAYER_LIB} PUBLIC idf::esp_driver_i2s)

# Everything in firmware/songs/ is packed into the internal "storage" partition
# (about 12.9 MB) and flashed together with the app. See songs/README.md.
spiffs_create_partition_image(storage ../songs FLASH_IN_PROJECT)
