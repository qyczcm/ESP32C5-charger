idf_component_register(SRCS "main.c" "wifi_rollback.c" "charger_wifi.c" INCLUDE_DIRS "." PRIV_REQUIRES esp_event esp_netif nvs_flash esp_wifi mbedtls esp_adc esp_driver_gpio esp_timer)
