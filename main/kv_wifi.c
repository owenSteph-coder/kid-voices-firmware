#include "kv_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include <stdio.h>
#include <string.h>

static bool s_initialized,s_started,s_overflow;
static bool s_init_attempted;
static esp_err_t s_init_error;
static esp_netif_t *s_netif;
static QueueHandle_t s_events;
static portMUX_TYPE s_lock=portMUX_INITIALIZER_UNLOCKED;
static void event(void *arg,esp_event_base_t base,int32_t id,void *data)
{
    (void)arg;
    kv_wifi_event_t e;
    if (base==WIFI_EVENT && id==WIFI_EVENT_STA_DISCONNECTED) {
        e=(kv_wifi_event_t){KV_WIFI_EVENT_LOST,((wifi_event_sta_disconnected_t *)data)->reason};
    } else if (base==IP_EVENT && id==IP_EVENT_STA_GOT_IP) e=(kv_wifi_event_t){KV_WIFI_EVENT_IP,0};
    else if (base==IP_EVENT && id==IP_EVENT_STA_LOST_IP) e=(kv_wifi_event_t){KV_WIFI_EVENT_LOST,0};
    else return;
    if (xQueueSend(s_events,&e,0)!=pdTRUE) {
        portENTER_CRITICAL(&s_lock); s_overflow=true; portEXIT_CRITICAL(&s_lock);
    }
}
static esp_err_t initialize(void)
{
    s_events=xQueueCreate(8,sizeof(kv_wifi_event_t)); if (!s_events) return ESP_ERR_NO_MEM;
    esp_err_t rc=esp_netif_init(); if (rc!=ESP_OK) return rc;
    rc=esp_event_loop_create_default(); if (rc!=ESP_OK && rc!=ESP_ERR_INVALID_STATE) return rc;
    /* Same official default STA/DHCP setup, with returned errors instead of the
     * convenience factory's assert/ESP_ERROR_CHECK aborts on allocation failure. */
    esp_netif_config_t netif=ESP_NETIF_DEFAULT_WIFI_STA();
    s_netif=esp_netif_new(&netif); if (!s_netif) return ESP_ERR_NO_MEM;
    rc=esp_netif_attach_wifi_station(s_netif); if (rc!=ESP_OK) return rc;
    rc=esp_wifi_set_default_wifi_sta_handlers(); if (rc!=ESP_OK) return rc;
    esp_log_level_set("wifi",ESP_LOG_WARN); /* driver INFO can disclose the SSID */
    wifi_init_config_t cfg=WIFI_INIT_CONFIG_DEFAULT(); cfg.nvs_enable=0;
    rc=esp_wifi_init(&cfg); if (rc!=ESP_OK) return rc;
    esp_event_handler_instance_t wifi_instance,ip_instance;
    rc=esp_event_handler_instance_register(WIFI_EVENT,ESP_EVENT_ANY_ID,event,NULL,&wifi_instance); if (rc!=ESP_OK) return rc;
    rc=esp_event_handler_instance_register(IP_EVENT,ESP_EVENT_ANY_ID,event,NULL,&ip_instance); if (rc!=ESP_OK) return rc;
    rc=esp_wifi_set_storage(WIFI_STORAGE_RAM); if (rc!=ESP_OK) return rc;
    rc=esp_wifi_set_mode(WIFI_MODE_STA); if (rc!=ESP_OK) return rc;
    s_initialized=true; return ESP_OK;
}
esp_err_t kv_wifi_begin(const kv_net_config_t *c)
{
    if (!kv_wifi_credentials_valid(c->ssid,c->password)) return ESP_ERR_INVALID_ARG;
    esp_err_t rc;
    if (!s_initialized) {
        if (s_init_attempted) return s_init_error; /* partial initialization is not allocated twice */
        s_init_attempted=true; s_init_error=initialize();
        if (s_init_error!=ESP_OK) return s_init_error;
    }
    if (!s_started) { rc=esp_wifi_start(); if (rc!=ESP_OK) return rc; s_started=true; }
    rc=esp_wifi_set_band_mode(WIFI_BAND_MODE_2G_ONLY); if (rc!=ESP_OK) return rc;
    rc=esp_wifi_set_protocol(WIFI_IF_STA,WIFI_PROTOCOL_11B|WIFI_PROTOCOL_11G|WIFI_PROTOCOL_11N); if (rc!=ESP_OK) return rc;
    wifi_config_t wifi={0};
    memcpy(wifi.sta.ssid,c->ssid,strlen(c->ssid));
    memcpy(wifi.sta.password,c->password,strlen(c->password));
    wifi.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
    wifi.sta.sae_pwe_h2e=WPA3_SAE_PWE_BOTH;
    rc=esp_wifi_set_config(WIFI_IF_STA,&wifi);
    kv_secret_clear(&wifi,sizeof(wifi));
    return rc==ESP_OK?esp_wifi_connect():rc;
}
esp_err_t kv_wifi_stop(void)
{
    if (!s_started) return ESP_OK;
    esp_err_t rc=esp_wifi_stop(); if (rc==ESP_OK) s_started=false;
    return rc;
}
bool kv_wifi_event(kv_wifi_event_t *e)
{
    portENTER_CRITICAL(&s_lock); bool overflow=s_overflow; s_overflow=false; portEXIT_CRITICAL(&s_lock);
    if (overflow) { *e=(kv_wifi_event_t){KV_WIFI_EVENT_OVERFLOW,0}; return true; }
    return s_events && xQueueReceive(s_events,e,0)==pdTRUE;
}
esp_err_t kv_wifi_info(char ip[16],int *rssi)
{
    if (!s_netif) return ESP_ERR_INVALID_STATE;
    esp_netif_ip_info_t info; wifi_ap_record_t ap;
    esp_err_t rc=esp_netif_get_ip_info(s_netif,&info); if (rc!=ESP_OK) return rc;
    rc=esp_wifi_sta_get_ap_info(&ap); if (rc!=ESP_OK) return rc;
    snprintf(ip,16,IPSTR,IP2STR(&info.ip)); *rssi=ap.rssi; return ESP_OK;
}
