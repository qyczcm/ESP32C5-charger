#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "driver/gpio.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs.h"
#include "network_provisioning/manager.h"
#include "network_provisioning/scheme_ble.h"
#include "sdkconfig.h"
#include "charger_wifi.h"
#include "wifi_rollback.h"

static const char *TAG = "charger_wifi";
static EventGroupHandle_t events;
#define PROV_FAIL BIT0
#define PROV_SUCCESS BIT1
#define PROV_END BIT2
static volatile bool provisioning;
static volatile bool have_wifi;
static volatile bool legacy_pending;

static esp_err_t mark_legacy_migrated(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open("charger_wifi", NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_u8(h, "legacy_done", 1);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

#if CONFIG_CHARGER_IMPORT_COMPILED_WIFI && !CONFIG_EXAMPLE_WIFI_SSID_PWD_FROM_STDIN
static esp_err_t legacy_was_migrated(bool *done)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open("charger_wifi", NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) { *done = false; return ESP_OK; }
    if (err != ESP_OK) return err;
    uint8_t value = 0;
    err = nvs_get_u8(h, "legacy_done", &value);
    nvs_close(h);
    if (err == ESP_ERR_NVS_NOT_FOUND) { *done = false; return ESP_OK; }
    if (err == ESP_OK) *done = value == 1;
    return err;
}
#endif

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED && !provisioning && have_wifi) {
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ESP_LOGI(TAG, "Wi-Fi connected");
        if (legacy_pending && !provisioning) {
            wifi_config_t current = {0};
            esp_err_t err = esp_wifi_get_config(WIFI_IF_STA, &current);
            if (err == ESP_OK) err = esp_wifi_set_storage(WIFI_STORAGE_FLASH);
            if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_STA, &current);
            if (err == ESP_OK) err = mark_legacy_migrated();
            memset(&current, 0, sizeof(current));
            if (err == ESP_OK) legacy_pending = false;
            else ESP_LOGE(TAG, "Legacy Wi-Fi migration failed; retry on next connection");
        }
    } else if (base == NETWORK_PROV_EVENT) {
        if (id == NETWORK_PROV_WIFI_CRED_SUCCESS) xEventGroupSetBits(events, PROV_SUCCESS);
        else if (id == NETWORK_PROV_WIFI_CRED_FAIL) xEventGroupSetBits(events, PROV_FAIL);
        else if (id == NETWORK_PROV_END) xEventGroupSetBits(events, PROV_END);
    }
}

static esp_err_t provisioning_start(void)
{
    esp_err_t err = wifi_rollback_begin();
    if (err != ESP_OK) return err;
    provisioning = true;
    xEventGroupClearBits(events, PROV_FAIL | PROV_SUCCESS | PROV_END);
    network_prov_mgr_config_t config = {
        .scheme = network_prov_scheme_ble,
        .scheme_event_handler = NETWORK_PROV_EVENT_HANDLER_NONE,
        .network_prov_wifi_conn_cfg = {.wifi_conn_attempts = 3},
    };
    err = network_prov_mgr_init(config);
    if (err != ESP_OK) goto fail;
    uint8_t mac[6];
    err = esp_read_mac(mac, ESP_MAC_WIFI_STA);
    if (err != ESP_OK) { network_prov_mgr_deinit(); goto fail; }
    char name[20];
    snprintf(name, sizeof(name), "Charger-%02X%02X%02X", mac[3], mac[4], mac[5]);
    err = network_prov_mgr_start_provisioning(NETWORK_PROV_SECURITY_1, NULL, name, NULL);
    if (err == ESP_OK) { ESP_LOGI(TAG, "BLE provisioning started: %s", name); return ESP_OK; }
    network_prov_mgr_deinit();
fail:
    provisioning = false;
    bool restored = false;
    esp_err_t restore_err = wifi_rollback_restore(&restored);
    if (restore_err != ESP_OK) ESP_LOGE(TAG, "Failed to restore Wi-Fi backup: %s", esp_err_to_name(restore_err));
    if (have_wifi && restore_err == ESP_OK) esp_wifi_connect();
    return err;
}

static void provisioning_task(void *arg)
{
    int held = 0;
    bool armed = false, stop_requested = false, success = false;
    int64_t started_at = 0;
    if (!have_wifi && provisioning_start() == ESP_OK) started_at = esp_timer_get_time();
    for (;;) {
        EventBits_t bits = xEventGroupGetBits(events);
        if (!provisioning) {
            if (gpio_get_level(GPIO_NUM_28) == 0) {
                if (armed && ++held >= 50) {
                    armed = false; held = 0;
                    if (provisioning_start() == ESP_OK) { started_at = esp_timer_get_time(); stop_requested = false; success = false; }
                }
            } else { armed = true; held = 0; }
        } else {
            if (bits & PROV_SUCCESS) success = true;
            if (!stop_requested && ((bits & PROV_FAIL) || (started_at && esp_timer_get_time() - started_at > 180000000))) {
                ESP_LOGW(TAG, "Provisioning failed or timed out; restoring previous Wi-Fi");
                stop_requested = true;
                network_prov_mgr_stop_provisioning();
            }
            if (bits & PROV_END) {
                esp_err_t err = network_prov_mgr_deinit();
                if (err == ESP_OK) {
                    if (success) {
                        if (legacy_pending) err = mark_legacy_migrated();
                        if (err == ESP_OK) { legacy_pending = false; err = wifi_rollback_commit(); }
                    }
                    else { bool restored = false; esp_wifi_disconnect(); err = wifi_rollback_restore(&restored); }
                }
                if (err != ESP_OK) ESP_LOGE(TAG, "Provisioning finalization failed; backup retained: %s", esp_err_to_name(err));
                wifi_config_t current = {0};
                if (err == ESP_OK && esp_wifi_get_config(WIFI_IF_STA, &current) == ESP_OK) have_wifi = current.sta.ssid[0] != 0;
                else have_wifi = false;
                memset(&current, 0, sizeof(current));
                provisioning = false; started_at = 0;
                xEventGroupClearBits(events, PROV_FAIL | PROV_SUCCESS | PROV_END);
                if (!success && err == ESP_OK && have_wifi) esp_wifi_connect();
                stop_requested = false; success = false;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

esp_err_t charger_wifi_start(void)
{
    events = xEventGroupCreate();
    if (!events) return ESP_ERR_NO_MEM;
    if (!esp_netif_create_default_wifi_sta()) return ESP_FAIL;
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    bool recovered = false;
    esp_err_t err = wifi_rollback_restore(&recovered);
    if (err != ESP_OK) { ESP_LOGE(TAG, "Wi-Fi recovery failed; preserving backup"); return err; }
    wifi_config_t wifi = {0};
    ESP_ERROR_CHECK(esp_wifi_get_config(WIFI_IF_STA, &wifi));
#if CONFIG_CHARGER_IMPORT_COMPILED_WIFI && !CONFIG_EXAMPLE_WIFI_SSID_PWD_FROM_STDIN
    bool legacy_done = false;
    ESP_ERROR_CHECK(legacy_was_migrated(&legacy_done));
    /* A previous interrupted migration can have a marker but no saved STA
     * config. Retry the legacy import in that case, rather than entering BLE
     * provisioning with no working fallback. */
    legacy_pending = !legacy_done || wifi.sta.ssid[0] == 0;
    if (legacy_pending && (!recovered || wifi.sta.ssid[0] == 0) && strlen(CONFIG_EXAMPLE_WIFI_SSID)) {
        strlcpy((char *)wifi.sta.ssid, CONFIG_EXAMPLE_WIFI_SSID, sizeof(wifi.sta.ssid));
        strlcpy((char *)wifi.sta.password, CONFIG_EXAMPLE_WIFI_PASSWORD, sizeof(wifi.sta.password));
        /* Select flash before setting the config. Changing storage only after
         * connecting can leave the config in RAM if the driver sees no
         * change and skips persisting it. */
        ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_FLASH));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi));
        ESP_LOGI(TAG, "Legacy Wi-Fi configuration imported; connecting");
    }
#endif
    have_wifi = wifi.sta.ssid[0] != 0;
    memset(&wifi, 0, sizeof(wifi));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(NETWORK_PROV_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    gpio_config_t button = {.pin_bit_mask = 1ULL << 28, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    ESP_ERROR_CHECK(gpio_config(&button));
    ESP_ERROR_CHECK(esp_wifi_start());
    if (have_wifi) esp_wifi_connect();
    if (xTaskCreate(provisioning_task, "provision_ctrl", 4096, NULL, 4, NULL) != pdPASS) return ESP_ERR_NO_MEM;
    return ESP_OK;
}
