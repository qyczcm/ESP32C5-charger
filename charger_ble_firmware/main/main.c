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
#include "esp_timer.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "driver/gpio.h"
#include "mqtt_client.h"
#include "protocol_examples_common.h"
#include "sdkconfig.h"
#include "charger_wifi.h"

static const char *TAG = "charger_demo";
static esp_mqtt_client_handle_t mqtt;
static EventGroupHandle_t state;
#define MQTT_READY BIT0
static const adc_channel_t channels[] = {ADC_CHANNEL_0, ADC_CHANNEL_2, ADC_CHANNEL_5, ADC_CHANNEL_4};
static const gpio_num_t charge_pins[] = {GPIO_NUM_0, GPIO_NUM_2, GPIO_NUM_8, GPIO_NUM_7};
static const int empty_threshold_mv[] = {4160, 4160, 4160, 4180};
static adc_oneshot_unit_handle_t adc;
static adc_cali_handle_t calibration[4];

// CHRG is sampled every 20 ms. Ignore changes shorter than 60 ms and require
// two sustained edges before interpreting flashing as the observed slow phase.
typedef struct {
    int raw, stable, edges;
    int64_t raw_since, stable_since, last_edge;
    bool initialized, flashing;
} charge_monitor_t;

static void charge_monitor_update(charge_monitor_t *m, int level, int64_t now)
{
    if (!m->initialized) {
        *m = (charge_monitor_t){.raw = level, .stable = level, .raw_since = now,
                                .stable_since = now, .initialized = true};
        return;
    }
    if (level != m->raw) { m->raw = level; m->raw_since = now; }
    if (m->raw != m->stable && now - m->raw_since >= 60000) {
        if (m->last_edge && now - m->last_edge <= 8000000) m->edges++;
        else m->edges = 1;
        m->last_edge = now;
        m->stable = m->raw;
        m->stable_since = now;
        if (m->edges >= 2) m->flashing = true;
    }
    if (now - m->stable_since >= 8000000) {
        m->flashing = false;
        m->edges = 0;
    }
}

// 0=unknown, 1=empty, 2=charging, 3=full, 4=flashing, 5=checking.
static int slot_state(bool valid, bool empty, const charge_monitor_t *m, int64_t now)
{
    if (!valid) return 0;
    // A stable inactive CHRG takes priority over the voltage-based empty rule.
    if (!m->flashing && m->stable == 1) {
        return now - m->stable_since >= 8000000 ? 3 : 5;
    }
    if (empty) return 1;
    if (m->flashing) return 4;
    if (now - m->stable_since < 8000000) return 5;
    return 2;
}

static void sensors_init(void)
{
    adc_oneshot_unit_init_cfg_t unit = {.unit_id = ADC_UNIT_1};
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit, &adc));
    adc_oneshot_chan_cfg_t channel_cfg = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
    for (int i = 0; i < 4; i++) {
        ESP_ERROR_CHECK(adc_oneshot_config_channel(adc, channels[i], &channel_cfg));
        adc_cali_curve_fitting_config_t cal = {.unit_id = ADC_UNIT_1, .chan = channels[i], .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
        esp_err_t err = adc_cali_create_scheme_curve_fitting(&cal, &calibration[i]);
        if (err != ESP_OK) ESP_LOGW(TAG, "ADC calibration unavailable for slot %d: %s", i + 1, esp_err_to_name(err));
    }
    gpio_config_t inputs = {.pin_bit_mask = (1ULL << 0) | (1ULL << 2) | (1ULL << 8) | (1ULL << 7), .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE, .pull_down_en = GPIO_PULLDOWN_DISABLE, .intr_type = GPIO_INTR_DISABLE};
    ESP_ERROR_CHECK(gpio_config(&inputs));
}

static bool battery_mv(int slot, int *out)
{
    if (!calibration[slot]) return false;
    int sum = 0;
    for (int i = 0; i < 32; i++) {
        int raw;
        if (adc_oneshot_read(adc, channels[slot], &raw) != ESP_OK) return false;
        sum += raw;
    }
    int mv;
    if (adc_cali_chan_raw_to_voltage(calibration[slot], channels[slot], (sum + 16) / 32, &mv) != ESP_OK) return false;
    if (mv < 0 || mv > 2250) {
        ESP_LOGW(TAG, "Slot %d ADC out of expected range (%d mV); reporting null", slot + 1, mv);
        return false;
    }
    *out = mv * 2;
    return true;
}

static void mqtt_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_mqtt_event_handle_t event = data;
    if (id == MQTT_EVENT_CONNECTED) {
        xEventGroupSetBits(state, MQTT_READY);
        ESP_LOGI(TAG, "MQTT connected; publishing measurements to %s", CONFIG_CHARGER_MQTT_TOPIC);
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
    sensors_init();
    ESP_ERROR_CHECK(charger_wifi_start());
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
    int64_t last_publish = 0, last_adc = 0;
    int measured[4] = {0};
    bool valid[4] = {false}, empty_suspected[4] = {false};
    int last_states[4] = {-1, -1, -1, -1};
    charge_monitor_t monitor[4] = {0};
    static const char *state_names[] = {"unknown", "empty", "fast_charging", "full", "trickle_charging", "checking"};
    for (;;) {
        int64_t now = esp_timer_get_time();
        int states[4];
        bool changed = false;
        bool sample_adc = !last_adc || now - last_adc >= 1000000;
        for (int i = 0; i < 4; i++) {
            charge_monitor_update(&monitor[i], gpio_get_level(charge_pins[i]), now);
            if (sample_adc) valid[i] = battery_mv(i, &measured[i]);
            empty_suspected[i] = valid[i] && measured[i] > empty_threshold_mv[i];
            states[i] = slot_state(valid[i], empty_suspected[i], &monitor[i], now);
            if (states[i] != last_states[i]) changed = true;
        }
        if (sample_adc) last_adc = now;
        if ((xEventGroupGetBits(state) & MQTT_READY) && (changed || !last_publish || now - last_publish >= (int64_t)CONFIG_CHARGER_INTERVAL_SECONDS * 1000000)) {
            char payload[800], entries[4][170];
            for (int i = 0; i < 4; i++) {
                char voltage[24];
                if (valid[i]) snprintf(voltage, sizeof(voltage), "%d.%03d", measured[i] / 1000, measured[i] % 1000);
                else strcpy(voltage, "null");
                const char *charging = states[i] == 2 || states[i] == 4 ? "true" : (states[i] == 3 ? "false" : "null");
                snprintf(entries[i], sizeof(entries[i]), "{\"slot\":%d,\"voltage\":%s,\"charging\":%s,\"empty_suspected\":%s,\"state\":\"%s\"}", i + 1, voltage, charging, !valid[i] ? "null" : (states[i] == 1 ? "true" : "false"), state_names[states[i]]);
            }
            snprintf(payload, sizeof(payload), "{\"simulated\":false,\"sequence\":%" PRIu32 ",\"batteries\":[%s,%s,%s,%s]}", seq++, entries[0], entries[1], entries[2], entries[3]);
            int msg_id = esp_mqtt_client_publish(mqtt, CONFIG_CHARGER_MQTT_TOPIC, payload, 0, 0, 0);
            last_publish = now;
            if (msg_id >= 0) memcpy(last_states, states, sizeof(states));
            if (msg_id < 0) ESP_LOGW(TAG, "Publish failed"); else ESP_LOGI(TAG, "Measurements sent (sequence %" PRIu32 ")", seq - 1);
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
