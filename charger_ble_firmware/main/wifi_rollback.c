#include <string.h>
#include <stdint.h>
#include "esp_wifi.h"
#include "nvs.h"
#include "wifi_rollback.h"

#define BACKUP_NAMESPACE "wifi_rollback"
#define BACKUP_KEY "previous"
#define BACKUP_VERSION 1U

typedef struct {
    uint32_t version;
    wifi_config_t config;
} backup_t;

esp_err_t wifi_rollback_begin(void)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(BACKUP_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) return err;
    size_t size = 0;
    err = nvs_get_blob(nvs, BACKUP_KEY, NULL, &size);
    if (err == ESP_OK) { nvs_close(nvs); return ESP_ERR_INVALID_STATE; }
    if (err != ESP_ERR_NVS_NOT_FOUND) { nvs_close(nvs); return err; }
    backup_t backup = {.version = BACKUP_VERSION};
    err = esp_wifi_get_config(WIFI_IF_STA, &backup.config);
    if (err == ESP_OK) err = nvs_set_blob(nvs, BACKUP_KEY, &backup, sizeof(backup));
    if (err == ESP_OK) err = nvs_commit(nvs);
    memset(&backup, 0, sizeof(backup));
    nvs_close(nvs);
    return err;
}

esp_err_t wifi_rollback_restore(bool *had_backup)
{
    if (!had_backup) return ESP_ERR_INVALID_ARG;
    *had_backup = false;
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(BACKUP_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) return err;
    backup_t backup = {0};
    size_t size = sizeof(backup);
    err = nvs_get_blob(nvs, BACKUP_KEY, &backup, &size);
    if (err == ESP_ERR_NVS_NOT_FOUND) { nvs_close(nvs); return ESP_OK; }
    if (err != ESP_OK || size != sizeof(backup) || backup.version != BACKUP_VERSION) {
        memset(&backup, 0, sizeof(backup)); nvs_close(nvs);
        return err == ESP_OK ? ESP_ERR_INVALID_VERSION : err;
    }
    *had_backup = true;
    err = esp_wifi_set_storage(WIFI_STORAGE_FLASH);
    if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_STA, &backup.config);
    if (err == ESP_OK) err = nvs_erase_key(nvs, BACKUP_KEY);
    if (err == ESP_OK) err = nvs_commit(nvs);
    memset(&backup, 0, sizeof(backup));
    nvs_close(nvs);
    return err;
}

esp_err_t wifi_rollback_commit(void)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(BACKUP_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) return err;
    err = nvs_erase_key(nvs, BACKUP_KEY);
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    return err;
}
