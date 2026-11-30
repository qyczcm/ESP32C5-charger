#pragma once
#include "esp_err.h"
typedef struct { unsigned char ssid[32]; unsigned char password[64]; } wifi_config_t;
#define WIFI_IF_STA 0
#define WIFI_STORAGE_FLASH 0
esp_err_t esp_wifi_get_config(int iface, wifi_config_t *config);
esp_err_t esp_wifi_set_config(int iface, const wifi_config_t *config);
esp_err_t esp_wifi_set_storage(int storage);
