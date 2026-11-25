#include "kv_device_config.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_mac.h"

esp_err_t kv_device_config_load(kv_net_config_t *c,char id[16])
{
    kv_config_defaults(c);
    uint8_t mac[6]; esp_err_t rc=esp_read_mac(mac,ESP_MAC_WIFI_STA);
    if (rc!=ESP_OK) return rc;
    kv_device_id(id,mac);
    rc=nvs_flash_init(); /* NO automatic erase on full pages/version mismatch */
    if (rc!=ESP_OK) return rc;
    nvs_handle_t h; rc=nvs_open("kvnet",NVS_READONLY,&h);
    if (rc==ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (rc!=ESP_OK) return rc;
    size_t size=sizeof(*c); rc=nvs_get_blob(h,"config",c,&size); nvs_close(h);
    if (rc==ESP_ERR_NVS_NOT_FOUND) { kv_config_defaults(c); return ESP_OK; }
    if (rc!=ESP_OK) return rc;
    return size==sizeof(*c) && kv_config_valid(c)?ESP_OK:ESP_ERR_INVALID_STATE;
}
esp_err_t kv_device_config_save(const kv_net_config_t *c)
{
    if (!kv_config_valid(c)) return ESP_ERR_INVALID_ARG;
    nvs_handle_t h; esp_err_t rc=nvs_open("kvnet",NVS_READWRITE,&h);
    if (rc!=ESP_OK) return rc;
    rc=nvs_set_blob(h,"config",c,sizeof(*c));
    if (rc==ESP_OK) rc=nvs_commit(h);
    nvs_close(h); return rc;
}
