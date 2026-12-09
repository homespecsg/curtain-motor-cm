idf_component_register(SRCS "main.c" "settings.c" "io.c" "power.c" "motor.c" "matter_ctl.cpp" INCLUDE_DIRS "."
                       PRIV_REQUIRES driver esp_driver_i2c esp_adc esp_timer esp_wifi esp_netif esp_event nvs_flash  app_update lwip esp_matter bt)
target_compile_options(${COMPONENT_LIB} PRIVATE "-DCHIP_HAVE_CONFIG_H" -Wno-format-truncation)
