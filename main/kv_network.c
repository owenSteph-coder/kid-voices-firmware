#include "kv_network.h"
#include "kv_device_config.h"
#include "kv_wifi.h"
#include "kv_http_client.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <inttypes.h>
#include <string.h>

static const char *TAG="kv_network";
static QueueHandle_t s_commands;
static kv_net_config_t s_config;
static kv_wifi_policy_t s_wifi;
static kv_server_policy_t s_server;
static char s_id[16];
static bool s_forget_pending,s_ping;
static uint32_t s_forget_token;
static uint64_t s_forget_until;
static kv_http_result_t s_last_http;
static uint64_t now_ms(void) { return (uint64_t)esp_timer_get_time()/1000; }
static void memory(void)
{
    ESP_LOGI(TAG,"MEM free_internal=%u minimum=%u largest=%u task_stack_free=%u",
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)uxTaskGetStackHighWaterMark(NULL));
}
static void status(bool server)
{
    if (server) ESP_LOGI(TAG,"SERVER configured=%u available=%u registered=%u HTTP=%d rc=0x%x interval=%us failures=%u (token hidden)",
        (unsigned)(s_config.base_url[0]!=0),(unsigned)s_server.healthy,(unsigned)s_server.registered,
        s_last_http.status,(unsigned)s_last_http.error,(unsigned)s_config.heartbeat_s,s_server.failures);
    else {
        char ip[16]="0.0.0.0"; int rssi=0;
        if (s_wifi.state==KV_WIFI_CONNECTED && kv_wifi_info(ip,&rssi)!=ESP_OK) strcpy(ip,"0.0.0.0");
        ESP_LOGI(TAG,"WIFI state=%s configured=%u autoconnect=%u IP=%s RSSI=%d failures=%u device=%s (SSID/password hidden)",
            kv_wifi_state_name(s_wifi.state),(unsigned)(s_config.ssid[0]!=0),(unsigned)s_config.auto_connect,ip,rssi,s_wifi.failures,s_id);
    }
    memory();
}
static bool save(kv_net_config_t *next)
{
    esp_err_t rc=kv_device_config_save(next);
    if (rc==ESP_OK) s_config=*next;
    else ESP_LOGE(TAG,"Configuration not saved: %s; existing data preserved, no NVS erase",esp_err_to_name(rc));
    return rc==ESP_OK;
}
static void stop(void)
{
    kv_wifi_policy_disconnect(&s_wifi); kv_server_policy_reset(&s_server,now_ms());
    esp_err_t rc=kv_wifi_stop(); if (rc!=ESP_OK) ESP_LOGE(TAG,"Wi-Fi stop: %s",esp_err_to_name(rc));
}
static void command(const kv_network_command_t *c)
{
    uint64_t now=now_ms(); kv_net_config_t next=s_config;
    switch (c->kind) {
    case KV_NET_WIFI_STATUS: status(false); break;
    case KV_NET_SERVER_STATUS: status(true); break;
    case KV_NET_WIFI_CONFIG:
        if (!kv_wifi_credentials_valid(c->ssid,c->password)) break;
        memcpy(next.ssid,c->ssid,sizeof(next.ssid)); memcpy(next.password,c->password,sizeof(next.password)); next.auto_connect=0;
        if (save(&next)) { s_forget_pending=false; stop(); ESP_LOGI(TAG,"Wi-Fi credentials saved; use wifi connect"); }
        break;
    case KV_NET_CONNECT:
        if (!s_config.ssid[0]) { ESP_LOGW(TAG,"Wi-Fi credentials missing; use wifi config"); break; }
        next.auto_connect=1;
        if (save(&next)) { s_forget_pending=false; stop(); kv_wifi_policy_connect(&s_wifi,true,now); }
        break;
    case KV_NET_DISCONNECT:
        next.auto_connect=0;
        if (save(&next)) { s_forget_pending=false; stop(); ESP_LOGI(TAG,"Disconnected; automatic connection disabled persistently"); }
        break;
    case KV_NET_FORGET_PREVIEW:
        s_forget_token=esp_random(); s_forget_until=now+30000; s_forget_pending=true;
        ESP_LOGW(TAG,"Remove ONLY Wi-Fi credentials? Confirm within30s: wifi forget confirm %08" PRIx32,s_forget_token);
        break;
    case KV_NET_FORGET_CONFIRM:
        if (!s_forget_pending || now>=s_forget_until || c->value!=s_forget_token) { ESP_LOGW(TAG,"Forget confirmation invalid/expired"); break; }
        s_forget_pending=false; kv_secret_clear(next.ssid,sizeof(next.ssid)); kv_secret_clear(next.password,sizeof(next.password)); next.auto_connect=0;
        if (save(&next)) { stop(); ESP_LOGI(TAG,"Wi-Fi credentials removed logically; server settings retained; messages untouched"); }
        break;
    case KV_NET_SERVER_CONFIG:
        if (!kv_server_url_valid(c->url) || !kv_token_valid(c->token)) break;
        memcpy(next.base_url,c->url,sizeof(next.base_url)); memcpy(next.token,c->token,sizeof(next.token));
        if (save(&next)) { kv_server_policy_reset(&s_server,now); ESP_LOGI(TAG,"LAN server configuration saved (token hidden)"); }
        break;
    case KV_NET_PING: s_ping=true; s_server.due_ms=now; break;
    case KV_NET_INTERVAL:
        next.heartbeat_s=c->value;
        if (save(&next)) { s_server.due_ms=now+(uint64_t)next.heartbeat_s*1000; ESP_LOGI(TAG,"Heartbeat interval=%us",(unsigned)next.heartbeat_s); }
        break;
    default: break;
    }
    kv_secret_clear(&next,sizeof(next));
}
static void task(void *unused)
{
    (void)unused;
    kv_wifi_policy_init(&s_wifi); kv_server_policy_reset(&s_server,now_ms());
    esp_err_t rc=kv_device_config_load(&s_config,s_id);
    if (rc!=ESP_OK) {
        kv_secret_clear(&s_config,sizeof(s_config)); kv_config_defaults(&s_config); s_wifi.state=KV_WIFI_ERROR;
        ESP_LOGE(TAG,"Network disabled: NVS/config initialization=%s; NO automatic erase; audio/storage remain independent",esp_err_to_name(rc));
    } else {
        ESP_LOGI(TAG,"NETWORK READY device=%s; Wi-Fi2.4 STA; configuration/credentials hidden",s_id);
        if (s_config.auto_connect) kv_wifi_policy_connect(&s_wifi,true,now_ms());
    }
    kv_network_command_t c;
    for (;;) {
        if (xQueueReceive(s_commands,&c,pdMS_TO_TICKS(100))==pdTRUE) {
            if (rc==ESP_OK) command(&c);
            else if (c.kind==KV_NET_WIFI_STATUS || c.kind==KV_NET_SERVER_STATUS) status(c.kind==KV_NET_SERVER_STATUS);
            else ESP_LOGE(TAG,"Network unavailable until reset; resolve NVS/config without erasing messages");
            kv_secret_clear(&c,sizeof(c));
        }
        if (rc!=ESP_OK) continue;
        kv_wifi_state_t before=s_wifi.state; kv_wifi_event_t e;
        while (kv_wifi_event(&e)) {
            if (e.kind==KV_WIFI_EVENT_OVERFLOW) { stop(); s_wifi.state=KV_WIFI_ERROR; ESP_LOGE(TAG,"Wi-Fi event overflow; reconnect explicitly"); }
            else if (e.kind==KV_WIFI_EVENT_IP && s_wifi.desired) {
                char ip[16]; int rssi;
                if (kv_wifi_info(ip,&rssi)==ESP_OK && strcmp(ip,"0.0.0.0")) {
                    kv_wifi_policy_ip(&s_wifi); kv_server_policy_reset(&s_server,now_ms()); status(false);
                }
            } else if (e.kind==KV_WIFI_EVENT_LOST && (s_wifi.state==KV_WIFI_CONNECTING || s_wifi.state==KV_WIFI_CONNECTED)) {
                esp_err_t stopped=kv_wifi_stop(); if (stopped!=ESP_OK) ESP_LOGW(TAG,"Wi-Fi lost stop: %s",esp_err_to_name(stopped));
                kv_wifi_policy_lost(&s_wifi,now_ms()); kv_server_policy_reset(&s_server,now_ms());
                ESP_LOGW(TAG,"Wi-Fi disconnected reason=%d; controlled backoff",e.reason);
            }
        }
        kv_wifi_step_t step=kv_wifi_policy_tick(&s_wifi,now_ms());
        if (step==KV_WIFI_TRY) {
            esp_err_t connect=kv_wifi_begin(&s_config);
            if (connect!=ESP_OK) { ESP_LOGW(TAG,"Wi-Fi attempt: %s",esp_err_to_name(connect)); kv_wifi_policy_lost(&s_wifi,now_ms()); }
        } else if (step==KV_WIFI_TIMEOUT) {
            esp_err_t stop_rc=kv_wifi_stop(); if (stop_rc!=ESP_OK) ESP_LOGW(TAG,"Wi-Fi timeout stop: %s",esp_err_to_name(stop_rc));
            kv_server_policy_reset(&s_server,now_ms());
        }
        if (before!=s_wifi.state) ESP_LOGI(TAG,"WIFI %s -> %s failures=%u",kv_wifi_state_name(before),kv_wifi_state_name(s_wifi.state),s_wifi.failures);
        if (s_wifi.state==KV_WIFI_CONNECTED && s_config.base_url[0] && now_ms()>=s_server.due_ms) {
            kv_http_operation_t op=s_ping?KV_HTTP_HEALTH:kv_server_policy_operation(&s_server); s_ping=false;
            s_last_http=kv_http_request(&s_config,s_id,op,now_ms()/1000);
            kv_server_policy_result(&s_server,op,s_last_http.valid,s_last_http.status,now_ms(),s_config.heartbeat_s);
            ESP_LOGI(TAG,"HTTP op=%s status=%d rc=0x%x contract=%s bytes=%u; registration/heartbeat metadata only",
                op==KV_HTTP_HEALTH?"health":(op==KV_HTTP_REGISTER?"register":"heartbeat"),s_last_http.status,
                (unsigned)s_last_http.error,s_last_http.valid?"OK":"REJECTED",(unsigned)s_last_http.response_bytes);
        }
    }
}
esp_err_t kv_network_init(void)
{
    if (s_commands) return ESP_ERR_INVALID_STATE;
    s_commands=xQueueCreate(3,sizeof(kv_network_command_t)); if (!s_commands) return ESP_ERR_NO_MEM;
    if (xTaskCreate(task,"kv_network",7168,NULL,2,NULL)!=pdPASS) { vQueueDelete(s_commands); s_commands=NULL; return ESP_ERR_NO_MEM; }
    return ESP_OK;
}
esp_err_t kv_network_submit(const kv_network_command_t *c)
{ return c && s_commands && xQueueSend(s_commands,c,0)==pdTRUE?ESP_OK:ESP_ERR_INVALID_STATE; }
