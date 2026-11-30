#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "esp_wifi.h"
#include "nvs.h"
#include "wifi_rollback.h"

static wifi_config_t current;
static unsigned char durable[512], staged[512];
static size_t durable_size, staged_size;
static int fail_set_config, fail_commit;
esp_err_t esp_wifi_get_config(int iface, wifi_config_t *c) { (void)iface; *c=current; return ESP_OK; }
esp_err_t esp_wifi_set_config(int iface, const wifi_config_t *c) { (void)iface; if(fail_set_config) return ESP_FAIL; current=*c; return ESP_OK; }
esp_err_t esp_wifi_set_storage(int storage) { (void)storage; return ESP_OK; }
esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *h) { (void)ns; (void)mode; *h=1; memcpy(staged,durable,durable_size); staged_size=durable_size; return ESP_OK; }
esp_err_t nvs_get_blob(nvs_handle_t h,const char *key,void *data,size_t *size) { (void)h; (void)key; if(!staged_size)return ESP_ERR_NVS_NOT_FOUND; if(data) { if(*size<staged_size)return ESP_FAIL; memcpy(data,staged,staged_size); } *size=staged_size; return ESP_OK; }
esp_err_t nvs_set_blob(nvs_handle_t h,const char *key,const void *data,size_t size) { (void)h; (void)key; assert(size<=sizeof(staged)); memcpy(staged,data,size); staged_size=size; return ESP_OK; }
esp_err_t nvs_erase_key(nvs_handle_t h,const char *key) { (void)h; (void)key; if(!staged_size)return ESP_ERR_NVS_NOT_FOUND; staged_size=0; return ESP_OK; }
esp_err_t nvs_commit(nvs_handle_t h) { (void)h; if(fail_commit)return ESP_FAIL; memcpy(durable,staged,staged_size); durable_size=staged_size; return ESP_OK; }
void nvs_close(nvs_handle_t h) { (void)h; }
static void set_name(const char *name) { memset(&current,0,sizeof(current)); strcpy((char *)current.ssid,name); }
int main(void) {
    bool had;
    assert(wifi_rollback_restore(&had)==ESP_OK && !had);
    set_name("original");
    fail_commit=1; assert(wifi_rollback_begin()==ESP_FAIL); fail_commit=0;
    assert(wifi_rollback_restore(&had)==ESP_OK && !had);
    assert(wifi_rollback_begin()==ESP_OK);
    assert(wifi_rollback_begin()==ESP_ERR_INVALID_STATE);
    set_name("candidate");
    fail_set_config=1; assert(wifi_rollback_restore(&had)==ESP_FAIL && had);
    assert(strcmp((char *)current.ssid,"candidate")==0 && durable_size);
    fail_set_config=0; assert(wifi_rollback_restore(&had)==ESP_OK && had);
    assert(strcmp((char *)current.ssid,"original")==0 && !durable_size);
    assert(wifi_rollback_begin()==ESP_OK); set_name("accepted");
    assert(wifi_rollback_commit()==ESP_OK);
    assert(wifi_rollback_restore(&had)==ESP_OK && !had);
    assert(strcmp((char *)current.ssid,"accepted")==0);
    assert(wifi_rollback_begin()==ESP_OK);
    durable[0]=99; assert(wifi_rollback_restore(&had)==ESP_ERR_INVALID_VERSION && durable_size);
    puts("Wi-Fi rollback host tests passed"); return 0;
}
