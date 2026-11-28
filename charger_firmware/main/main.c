#include <stdio.h>
#include <string.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "esp_crt_bundle.h"
#include "mqtt_client.h"
#include "protocol_examples_common.h"
#include "sdkconfig.h"

static const char *TAG = "charger_demo";
static esp_mqtt_client_handle_t mqtt;
static EventGroupHandle_t state;
#define MQTT_READY BIT0

static void mqtt_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_mqtt_event_handle_t event = data;
    if (id == MQTT_EVENT_CONNECTED) {
        xEventGroupSetBits(state, MQTT_READY);
        ESP_LOGI(TAG, "MQTT connected; publishing simulated data to %s", CONFIG_CHARGER_MQTT_TOPIC);
    } else if (id == MQTT_EVENT_DISCONNECTED) {
        xEventGroupClearBits(state, MQTT_READY);
        ESP_LOGW(TAG, "MQTT disconnected; reconnecting");
    } else if (id == MQTT_EVENT_ERROR) {
        if (event->error_handle) ESP_LOGE(TAG, "MQTT error type=%d, connection code=%d, socket errno=%d", event->error_handle->error_type, event->error_handle->connect_return_code, event->error_handle->esp_transport_sock_errno);
    }
}

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGE(TAG, "NVS initialization failed (%s); no automatic erase", esp_err_to_name(ret));
        return;
    }
    ESP_ERROR_CHECK(ret);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    state = xEventGroupCreate();
    if (!state) { ESP_LOGE(TAG, "Cannot allocate event group"); return; }
    ESP_LOGI(TAG, "Connecting to Wi-Fi");
    ESP_ERROR_CHECK(example_connect());
    const esp_mqtt_client_config_t cfg = {
        .broker.address.uri = CONFIG_CHARGER_BROKER_URI,
        .broker.verification.crt_bundle_attach = esp_crt_bundle_attach,
        .credentials.username = CONFIG_CHARGER_MQTT_USERNAME,
        .credentials.authentication.password = CONFIG_CHARGER_MQTT_PASSWORD,
    };
    mqtt = esp_mqtt_client_init(&cfg);
    if (!mqtt) { ESP_LOGE(TAG, "Cannot initialize MQTT client"); return; }
    ESP_ERROR_CHECK(esp_mqtt_client_register_event(mqtt, ESP_EVENT_ANY_ID, mqtt_event, NULL));
    ESP_ERROR_CHECK(esp_mqtt_client_start(mqtt));
    uint32_t seq = 0;
    for (;;) {
        if (xEventGroupGetBits(state) & MQTT_READY) {
            char payload[256];
            snprintf(payload, sizeof(payload), "{\"simulated\":true,\"sequence\":%" PRIu32 ",\"batteries\":[{\"slot\":1,\"voltage\":3.78,\"charging\":true},{\"slot\":2,\"voltage\":4.05,\"charging\":true},{\"slot\":3,\"voltage\":4.18,\"charging\":false},{\"slot\":4,\"voltage\":3.65,\"charging\":false}]}", seq++);
            int msg_id = esp_mqtt_client_publish(mqtt, CONFIG_CHARGER_MQTT_TOPIC, payload, 0, 0, 0);
            if (msg_id < 0) ESP_LOGW(TAG, "Publish failed"); else ESP_LOGI(TAG, "Simulated data sent (sequence %" PRIu32 ")", seq - 1);
        }
        vTaskDelay(pdMS_TO_TICKS(CONFIG_CHARGER_INTERVAL_SECONDS * 1000));
    }
}
