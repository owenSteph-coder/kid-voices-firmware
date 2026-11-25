/* Voice transfer worker. TLS/network never runs in the audio/filesystem owner. */
#include "kv_messaging.h"
#include "kv_msg_journal.h"
#include "kv_msg_protocol.h"
#include "kv_transfer.h"
#include "kv_net_policy.h"
#include "kv_wifi.h"
#include "kv_network_console.h"
#include "esp_http_client.h"
#include "esp_console.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "esp_netif_sntp.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "psa/crypto.h"
#include "cJSON.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>

typedef struct { uint32_t version; char url[96],token[65]; uint8_t enabled,reserved[2]; uint32_t crc; } config_t;
typedef enum { CMD_STATUS,CMD_CONFIG,CMD_ENABLE,CMD_DISABLE,CMD_TEST,CMD_SEND,CMD_CANCEL,CMD_POLL,CMD_RESET } command_kind_t;
typedef struct { command_kind_t kind; char id[30],url[96],token[65]; } command_t;
typedef struct { bool json,wav; char sha[65]; } headers_t;
static const char *TAG="kv_messaging";
static QueueHandle_t s_commands;
static config_t s_config;
static kv_msg_journal_t s_journal;
static kv_transfer_t s_request;
static portMUX_TYPE s_lock=portMUX_INITIALIZER_UNLOCKED;
static bool s_stop,s_healthy,s_auto_test,s_new_pending;
static bool s_deferred,s_heard_loaded;
static kv_msg_new_recordings_t s_heard;
static char s_device[16];
static uint64_t s_next_out,s_next_in;
static unsigned s_out_failures,s_in_failures,s_out_cursor;
static bool s_sntp;
static uint64_t s_clock_log;
static uint64_t s_clock_attempt;
static uint64_t s_new_attempt;
static bool rpc(kv_transfer_op_t op,unsigned timeout_ms);
extern const uint8_t ca_start[] asm("_binary_kid_voices_test_ca_pem_start");
static uint64_t now_ms(void) { return (uint64_t)esp_timer_get_time()/1000; }
static bool stopped(void) { portENTER_CRITICAL(&s_lock); bool stop=s_stop; portEXIT_CRITICAL(&s_lock); return stop; }
static void stop_flag(bool value) { portENTER_CRITICAL(&s_lock); s_stop=value; portEXIT_CRITICAL(&s_lock); }
static void new_pending(bool value) { portENTER_CRITICAL(&s_lock); s_new_pending=value; portEXIT_CRITICAL(&s_lock); }
static bool has_new_pending(void) { portENTER_CRITICAL(&s_lock); bool pending=s_new_pending; portEXIT_CRITICAL(&s_lock); return pending; }
static bool endpoint(const char *url)
{
    if (!url || strncmp(url,"https://",8) || strlen(url)>=96) return false;
    char plain[96]; snprintf(plain,sizeof(plain),"http://%s",url+8);
    return kv_server_url_valid(plain) && strncmp(url+8,"127.",4);
}
static uint32_t config_crc(const config_t *c) { return kv_crc32(0xffffffffu,c,offsetof(config_t,crc))^0xffffffffu; }
static bool config_valid(const config_t *c)
{
    return c->version==1 && c->url[95]==0 && c->token[64]==0 && c->enabled<=1 && !c->reserved[0] && !c->reserved[1] && c->crc==config_crc(c) &&
        ((!c->url[0] && !c->token[0] && !c->enabled) || (endpoint(c->url)&&kv_token_valid(c->token)));
}
esp_err_t kv_messaging_store_owned(const char *key,const void *data,size_t bytes)
{
    if (!key || !data || !((!strcmp(key,"journal") && bytes==sizeof(kv_msg_journal_t) && kv_msg_journal_valid(data)) ||
        (!strcmp(key,"config") && bytes==sizeof(config_t) && config_valid(data)))) return ESP_ERR_INVALID_ARG;
    nvs_handle_t h; esp_err_t rc=nvs_open("kvvoice",NVS_READWRITE,&h); if (rc!=ESP_OK) return rc;
    rc=nvs_set_blob(h,key,data,bytes); if (rc==ESP_OK) rc=nvs_commit(h); nvs_close(h);
    if (rc==ESP_OK && !strcmp(key,"config")) {
        portENTER_CRITICAL(&s_lock); s_auto_test=((const config_t *)data)->enabled!=0; portEXIT_CRITICAL(&s_lock);
    }
    if (rc==ESP_OK && !strcmp(key,"journal")) {
        /* Publish in the owner BEFORE it refreshes can_record/has_message.
         * Otherwise full→upload ACK may leave SET blocked on a stale snapshot. */
        portENTER_CRITICAL(&s_lock); s_journal=*(const kv_msg_journal_t *)data; portEXIT_CRITICAL(&s_lock);
    }
    return rc;
}
static esp_err_t new_load(nvs_handle_t handle,kv_msg_new_recordings_t *q)
{
    kv_msg_new_init(q); size_t bytes=sizeof(*q);
    esp_err_t rc=nvs_get_blob(handle,"new_records",q,&bytes);
    if (rc==ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (rc==ESP_OK && (bytes!=sizeof(*q) || !kv_msg_new_valid(q))) return ESP_ERR_INVALID_CRC;
    return rc;
}
/* These functions execute ONLY in the idle audio/filesystem owner. The separate
 * blob makes capture→journal handoff durable without a shared-journal race. */
esp_err_t kv_messaging_recorded_owned(const char *id)
{
    portENTER_CRITICAL(&s_lock); bool enabled=s_auto_test && !s_stop; portEXIT_CRITICAL(&s_lock);
    if (!enabled) return ESP_ERR_INVALID_STATE; /* Never enqueue captures made while disabled. */
    if (!kv_msg_local(id) || strncmp(id,s_device+3,12)) return ESP_ERR_INVALID_ARG;
    nvs_handle_t handle; esp_err_t rc=nvs_open("kvvoice",NVS_READWRITE,&handle);
    if (rc!=ESP_OK) return rc;
    kv_msg_new_recordings_t q; rc=new_load(handle,&q);
    if (rc==ESP_OK && !kv_msg_new_add(&q,id)) rc=ESP_ERR_NO_MEM;
    if (rc==ESP_OK) rc=nvs_set_blob(handle,"new_records",&q,sizeof(q));
    if (rc==ESP_OK) rc=nvs_commit(handle);
    nvs_close(handle);
    if (rc==ESP_OK) new_pending(true);
    return rc;
}
esp_err_t kv_messaging_new_record_owned(bool consume,char id[30])
{
    if (!id || (consume && !kv_msg_local(id))) return ESP_ERR_INVALID_ARG;
    nvs_handle_t handle; esp_err_t rc=nvs_open("kvvoice",consume?NVS_READWRITE:NVS_READONLY,&handle);
    if (rc==ESP_ERR_NVS_NOT_FOUND && !consume) { new_pending(false); return ESP_ERR_NOT_FOUND; }
    if (rc!=ESP_OK) return rc;
    kv_msg_new_recordings_t q; rc=new_load(handle,&q);
    if (rc==ESP_OK && consume) {
        uint32_t before=q.count;
        if (!kv_msg_new_done(&q,id)) rc=ESP_ERR_INVALID_ARG;
        if (rc==ESP_OK && q.count!=before) {
            rc=nvs_set_blob(handle,"new_records",&q,sizeof(q));
            if (rc==ESP_OK) rc=nvs_commit(handle);
        }
    } else if (rc==ESP_OK && q.count) strcpy(id,q.ids[0]);
    else if (rc==ESP_OK) rc=ESP_ERR_NOT_FOUND;
    nvs_close(handle);
    if (rc==ESP_OK || rc==ESP_ERR_NOT_FOUND) new_pending(q.count!=0);
    return rc;
}
static esp_err_t heard_load_owned(void)
{
    if(s_heard_loaded) return ESP_OK;
    kv_msg_new_init(&s_heard);
    nvs_handle_t h; esp_err_t rc=nvs_open("kvvoice",NVS_READONLY,&h);
    if(rc==ESP_ERR_NVS_NOT_FOUND) { s_heard_loaded=true; return ESP_OK; }
    if(rc!=ESP_OK) return rc;
    size_t bytes=sizeof(s_heard); rc=nvs_get_blob(h,"heard",&s_heard,&bytes); nvs_close(h);
    if(rc==ESP_ERR_NVS_NOT_FOUND) { kv_msg_new_init(&s_heard); rc=ESP_OK; }
    else if(rc==ESP_OK && (bytes!=sizeof(s_heard) || !kv_msg_new_valid(&s_heard))) rc=ESP_ERR_INVALID_CRC;
    s_heard_loaded=rc==ESP_OK; return rc;
}
bool kv_messaging_reclaimable_owned(const char *id)
{
    bool confirmed=false;
    portENTER_CRITICAL(&s_lock);
    for(size_t i=0;i<KV_MSG_PENDING;++i) if(s_journal.out[i].state==2 && !strcmp(s_journal.out[i].local,id)) confirmed=true;
    portEXIT_CRITICAL(&s_lock);
    if(confirmed) return true;
    if(heard_load_owned()!=ESP_OK) return false;
    for(size_t i=0;i<s_heard.count;++i) if(!strcmp(s_heard.ids[i],id)) return true;
    return false;
}
esp_err_t kv_messaging_heard_owned(const char *id)
{
    esp_err_t rc=heard_load_owned(); if(rc!=ESP_OK) return rc;
    kv_msg_new_recordings_t next=s_heard;
    if(next.count==KV_MSG_NEW_RECORDINGS) {
        char oldest[30]; strcpy(oldest,next.ids[0]); (void)kv_msg_new_done(&next,oldest);
    }
    if(!kv_msg_new_add(&next,id)) return ESP_ERR_INVALID_ARG;
    nvs_handle_t h; rc=nvs_open("kvvoice",NVS_READWRITE,&h); if(rc!=ESP_OK) return rc;
    rc=nvs_set_blob(h,"heard",&next,sizeof(next)); if(rc==ESP_OK) rc=nvs_commit(h); nvs_close(h);
    if(rc==ESP_OK) s_heard=next;
    return rc;
}
esp_err_t kv_messaging_reset_owned(void)
{
    nvs_handle_t h; esp_err_t rc=nvs_open("kvvoice",NVS_READWRITE,&h); if(rc!=ESP_OK) return rc;
    kv_msg_journal_t journal; kv_msg_journal_init(&journal);
    kv_msg_new_recordings_t empty; kv_msg_new_init(&empty);
    rc=nvs_set_blob(h,"journal",&journal,sizeof(journal));
    if(rc==ESP_OK) rc=nvs_set_blob(h,"new_records",&empty,sizeof(empty));
    if(rc==ESP_OK) rc=nvs_set_blob(h,"heard",&empty,sizeof(empty));
    if(rc==ESP_OK) rc=nvs_commit(h);
    nvs_close(h);
    if(rc==ESP_OK) {
        portENTER_CRITICAL(&s_lock); s_journal=journal; s_new_pending=false; portEXIT_CRITICAL(&s_lock);
        s_heard=empty; s_heard_loaded=true;
    }
    return rc;
}
static esp_err_t blob_write(const char *key,const void *data,size_t bytes)
{
    s_request.key=key; s_request.payload=data; s_request.payload_bytes=bytes;
    /* Wait only in the messaging worker; never write flash during DMA capture
     * or playback. A queued human request keeps priority over the next block. */
    return rpc(KV_X_PERSIST,6000)?ESP_OK:ESP_ERR_INVALID_STATE;
}
static esp_err_t save_config(config_t *next)
{
    next->crc=config_crc(next); if (!config_valid(next)) return ESP_ERR_INVALID_ARG;
    esp_err_t rc=blob_write("config",next,sizeof(*next)); if (rc==ESP_OK) s_config=*next; return rc;
}
static bool save_journal(kv_msg_journal_t *next)
{
    kv_msg_journal_seal(next); if (!kv_msg_journal_valid(next)) return false;
    if (!memcmp(next,&s_journal,sizeof(*next))) return true; /* polling must not wear NVS */
    esp_err_t rc=blob_write("journal",next,sizeof(*next));
    if (rc==ESP_OK) { portENTER_CRITICAL(&s_lock); s_journal=*next; portEXIT_CRITICAL(&s_lock); return true; }
    ESP_LOGE(TAG,"Journal not committed: %s; no data erased",esp_err_to_name(rc)); return false;
}
const char *kv_messaging_direction(const char *local)
{
    bool incoming=false;
    portENTER_CRITICAL(&s_lock);
    for (size_t i=0;i<KV_MSG_RECEIPTS;++i) if (s_journal.in[i].state && !strcmp(s_journal.in[i].local,local)) incoming=true;
    portEXIT_CRITICAL(&s_lock);
    return incoming?"INCOMING":"LOCAL_OUTGOING";
}
static esp_err_t load(void)
{
    uint8_t mac[6]; esp_err_t rc=esp_read_mac(mac,ESP_MAC_WIFI_STA); if (rc!=ESP_OK) return rc;
    kv_device_id(s_device,mac);
    memset(&s_config,0,sizeof(s_config)); s_config.version=1; s_config.crc=config_crc(&s_config);
    kv_msg_journal_t loaded;
    kv_msg_journal_init(&loaded);
    portENTER_CRITICAL(&s_lock); s_journal=loaded; portEXIT_CRITICAL(&s_lock);
    rc=nvs_flash_init(); if (rc!=ESP_OK) return rc; /* NO erase recovery */
    nvs_handle_t h; rc=nvs_open("kvvoice",NVS_READONLY,&h);
    if (rc==ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (rc!=ESP_OK) return rc;
    size_t n=sizeof(s_config); rc=nvs_get_blob(h,"config",&s_config,&n);
    if (rc==ESP_ERR_NVS_NOT_FOUND) rc=ESP_OK;
    else if (rc==ESP_OK && (n!=sizeof(s_config)||!config_valid(&s_config))) rc=ESP_ERR_INVALID_STATE;
    if (rc==ESP_OK) {
        n=sizeof(loaded); rc=nvs_get_blob(h,"journal",&loaded,&n);
        if (rc==ESP_ERR_NVS_NOT_FOUND) rc=ESP_OK;
        else if (rc==ESP_OK && (n!=sizeof(loaded)||!kv_msg_journal_valid(&loaded))) rc=ESP_ERR_INVALID_STATE;
    }
    if (rc==ESP_OK) {
        kv_msg_new_recordings_t q; rc=new_load(h,&q);
        if (rc==ESP_OK) new_pending(q.count!=0);
    }
    nvs_close(h);
    if (rc==ESP_OK) { portENTER_CRITICAL(&s_lock); s_journal=loaded; portEXIT_CRITICAL(&s_lock); }
    return rc;
}
static bool rpc(kv_transfer_op_t op,unsigned timeout_ms)
{
    s_request.result=KV_STORE_IO;
    s_request.op=op; if(timeout_ms<5000) timeout_ms=5000; uint64_t deadline=now_ms()+timeout_ms;
    do {
        if (kv_audio_transfer(&s_request)==ESP_OK) return s_request.result==KV_STORE_OK;
        vTaskDelay(pdMS_TO_TICKS(20));
    } while (now_ms()<deadline);
    s_request.result=KV_STORE_BUSY; s_deferred=true; return false;
}
static bool read_file(const char *id,size_t offset,size_t amount)
{
    strcpy(s_request.id,id); s_request.offset=offset; s_request.bytes=amount;
    return rpc(KV_X_READ,250) && s_request.total==amount;
}
static bool digest_finish(psa_hash_operation_t *hash,char out[65])
{
    unsigned char bytes[32]; size_t n=0;
    if (psa_hash_finish(hash,bytes,sizeof(bytes),&n)!=PSA_SUCCESS || n!=32) return false;
    for (unsigned i=0;i<32;++i) snprintf(out+2*i,3,"%02x",bytes[i]);
    out[64]=0; return true;
}
static bool file_info_hash(const char *id,size_t *bytes,char out[65])
{
    strcpy(s_request.id,id); if (!rpc(KV_X_INFO,250)) return false;
    *bytes=s_request.total;
    psa_hash_operation_t hash=PSA_HASH_OPERATION_INIT;
    bool ok=psa_hash_setup(&hash,PSA_ALG_SHA_256)==PSA_SUCCESS;
    for (size_t at=0;ok && at<*bytes;) {
        size_t n=*bytes-at; if (n>1024) n=1024;
        ok=read_file(id,at,n) && psa_hash_update(&hash,s_request.data,n)==PSA_SUCCESS;
        at+=n; vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (ok) ok=digest_finish(&hash,out);
    psa_hash_abort(&hash); return ok;
}
static esp_err_t header_event(esp_http_client_event_t *e)
{
    headers_t *h=e->user_data;
    if (e->event_id==HTTP_EVENT_ON_HEADER && e->header_key && e->header_value) {
        if (!strcasecmp(e->header_key,"Content-Type")) {
            h->json=!strncasecmp(e->header_value,"application/json",16) && (!e->header_value[16]||e->header_value[16]==';');
            h->wav=!strcasecmp(e->header_value,"audio/wav");
        }
        if (!strcasecmp(e->header_key,"X-Content-SHA256") && kv_msg_hex(e->header_value,64)) strcpy(h->sha,e->header_value);
    }
    return ESP_OK;
}
static esp_http_client_handle_t client(const char *path,esp_http_client_method_t method,headers_t *headers)
{
    if (!s_config.enabled || stopped() || !endpoint(s_config.url) || time(NULL)<1763942400) return NULL;
    char url[192],auth[80]; int n=snprintf(url,sizeof(url),"%s%s",s_config.url,path);
    if (n<0 || (size_t)n>=sizeof(url)) return NULL;
    esp_http_client_config_t cfg={.url=url,.cert_pem=(const char *)ca_start,.common_name="kid-voices.local",
        .timeout_ms=5000,.disable_auto_redirect=true,.max_authorization_retries=-1,
        .buffer_size=512,.buffer_size_tx=512,.event_handler=header_event,.user_data=headers,
        .transport_type=HTTP_TRANSPORT_OVER_SSL};
    esp_log_level_set("HTTP_CLIENT",ESP_LOG_NONE);
    esp_http_client_handle_t c=esp_http_client_init(&cfg); if (!c) return NULL;
    snprintf(auth,sizeof(auth),"Bearer %s",s_config.token);
    esp_err_t rc=esp_http_client_set_method(c,method);
    if (rc==ESP_OK) rc=esp_http_client_set_header(c,"Authorization",auth);
    if (rc==ESP_OK) rc=esp_http_client_set_header(c,"X-Kid-Device",s_device);
    kv_secret_clear(auth,sizeof(auth));
    if (rc!=ESP_OK) { esp_http_client_cleanup(c); return NULL; }
    return c;
}
static bool write_http(esp_http_client_handle_t c,const void *data,size_t bytes)
{
    const char *p=data;
    while (bytes) { int n=esp_http_client_write(c,p,(int)bytes); if (n<=0 || (size_t)n>bytes) return false; p+=n; bytes-=(size_t)n; }
    return true;
}
static bool read_http(esp_http_client_handle_t c,void *data,size_t bytes)
{
    char *p=data;
    while (bytes) { int n=esp_http_client_read(c,p,(int)bytes); if (n<=0 || (size_t)n>bytes) return false; p+=n; bytes-=(size_t)n; }
    return true;
}
static cJSON *json_response(esp_http_client_handle_t c,headers_t *h)
{
    int64_t length=esp_http_client_fetch_headers(c);
    int code=esp_http_client_get_status_code(c);
    if (length<0 || length>1024 || code!=200 || !h->json) { ESP_LOGW(TAG,"Voice HTTP status=%d; transfer not confirmed",code); return NULL; }
    char body[1025]; size_t size=(size_t)length;
    if (!read_http(c,body,size) || !esp_http_client_is_complete_data_received(c)) return NULL;
    body[size]=0;
    return kv_msg_json_parse(body,size);
}
static const char *string_field(const cJSON *obj,const char *key)
{
    const cJSON *value=cJSON_GetObjectItemCaseSensitive(obj,key); return cJSON_IsString(value)?value->valuestring:NULL;
}
static bool finish_client(esp_http_client_handle_t c,bool ok)
{
    esp_err_t close=esp_http_client_close(c),clean=esp_http_client_cleanup(c);
    return ok && close==ESP_OK && clean==ESP_OK;
}
static bool upload(const char *id)
{
    size_t bytes; char sha[65];
    if (!file_info_hash(id,&bytes,sha) || stopped()) return false;
    headers_t h={0}; esp_http_client_handle_t c=client("/api/v1/messages/upload",HTTP_METHOD_POST,&h); if (!c) return false;
    bool ok=esp_http_client_set_header(c,"Content-Type","audio/wav")==ESP_OK &&
        esp_http_client_set_header(c,"X-Message-ID",id)==ESP_OK && esp_http_client_set_header(c,"X-Content-SHA256",sha)==ESP_OK &&
        esp_http_client_set_header(c,"X-Authorized-Test","1")==ESP_OK && esp_http_client_open(c,(int)bytes)==ESP_OK;
    uint64_t deadline=now_ms()+30000;
    for (size_t at=0;ok && at<bytes;) {
        size_t n=bytes-at; if (n>1024) n=1024;
        ok=!stopped() && now_ms()<deadline && read_file(id,at,n) && write_http(c,s_request.data,n);
        at+=n; vTaskDelay(pdMS_TO_TICKS(20));
    }
    cJSON *reply=ok?json_response(c,&h):NULL;
    const char *remote=string_field(reply,"id");
    ok=kv_msg_receipt_valid(reply,sha,bytes);
    if (ok) ESP_LOGI(TAG,"UPLOAD CONFIRMED local=%s remote=%s bytes=%u SHA256=%s; local WAV retained",id,remote,(unsigned)bytes,sha);
    cJSON_Delete(reply); return finish_client(c,ok);
}
static bool acknowledge(const kv_msg_in_t *entry)
{
    char path[100],payload[192]; snprintf(path,sizeof(path),"/api/v1/messages/%s/ack",entry->remote);
    int n=snprintf(payload,sizeof(payload),"{\"sha256\":\"%s\",\"local_id\":\"%s\"}",entry->sha,entry->local);
    headers_t h={0}; esp_http_client_handle_t c=client(path,HTTP_METHOD_POST,&h); if (!c) return false;
    bool ok=n>0 && (size_t)n<sizeof(payload) && esp_http_client_set_header(c,"Content-Type","application/json")==ESP_OK &&
        esp_http_client_open(c,n)==ESP_OK && write_http(c,payload,(size_t)n);
    cJSON *json=ok?json_response(c,&h):NULL;
    ok=kv_msg_ack_valid(json,entry->remote);
    cJSON_Delete(json); return finish_client(c,ok);
}
static bool download(kv_msg_in_t *entry)
{
    size_t bytes=0; char digest[65];
    if (entry->local[0] && file_info_hash(entry->local,&bytes,digest)) return bytes==entry->bytes && !strcmp(digest,entry->sha);
    if (!entry->local[0]) {
        s_request.samples=(entry->bytes-44)/2;
        if (!rpc(KV_X_RESERVE,250)) {
            if(s_request.result!=KV_STORE_BUSY) ESP_LOGW(TAG,"INBOX cannot reserve local space: %s; unread/unsent retained",kv_store_result_name(s_request.result));
            return false;
        }
        kv_msg_journal_t next=s_journal;
        int slot=kv_msg_incoming(&next,entry->remote,entry->sha,entry->bytes); if (slot<0) return false;
        strcpy(next.in[slot].local,s_request.id);
        if (!save_journal(&next)) return false; /* reserve gap harmless; no file exists yet */
        *entry=next.in[slot];
    }
    strcpy(s_request.id,entry->local); s_request.samples=(entry->bytes-44)/2;
    if (!rpc(KV_X_BEGIN,250)) return false;
    char path[100]; snprintf(path,sizeof(path),"/api/v1/messages/%s/audio",entry->remote);
    headers_t h={0}; esp_http_client_handle_t c=client(path,HTTP_METHOD_GET,&h);
    bool ok=c && esp_http_client_open(c,0)==ESP_OK;
    int64_t length=ok?esp_http_client_fetch_headers(c):-1;
    ok=ok && length==(int64_t)entry->bytes && esp_http_client_get_status_code(c)==200 && h.wav && !strcmp(h.sha,entry->sha);
    psa_hash_operation_t hash=PSA_HASH_OPERATION_INIT;
    uint8_t expected[44]; kv_wav_header(expected,(entry->bytes-44)/2); kv_wav_put32(expected+4,entry->bytes-8);
    ok=ok && psa_hash_setup(&hash,PSA_ALG_SHA_256)==PSA_SUCCESS && read_http(c,s_request.data,44) && !memcmp(expected,s_request.data,44) &&
        psa_hash_update(&hash,s_request.data,44)==PSA_SUCCESS;
    uint64_t deadline=now_ms()+30000;
    for (size_t at=44;ok && at<entry->bytes;) {
        size_t n=entry->bytes-at; if (n>1024) n=1024;
        ok=!stopped() && now_ms()<deadline && read_http(c,s_request.data,n) && psa_hash_update(&hash,s_request.data,n)==PSA_SUCCESS;
        s_request.bytes=n;
        if (ok) ok=rpc(KV_X_WRITE,250);
        at+=n; vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (ok) ok=esp_http_client_is_complete_data_received(c) && digest_finish(&hash,digest) && !strcmp(digest,entry->sha);
    psa_hash_abort(&hash);
    int http_status=c?esp_http_client_get_status_code(c):0;
    if (c) ok=finish_client(c,ok);
    if (ok) ok=rpc(KV_X_COMMIT,250);
    if (!ok) {
        if(!s_deferred) ESP_LOGW(TAG,"INBOX download not committed: expected_bytes=%u HTTP=%d content_length=%lld local=%s",(unsigned)entry->bytes,http_status,(long long)length,kv_store_result_name(s_request.result));
        (void)rpc(KV_X_ABORT,6000); return false;
    }
    ESP_LOGI(TAG,"DOWNLOAD COMMITTED remote=%s local=%s bytes=%u SHA256=OK; MODE/serial play uses existing engine",entry->remote,entry->local,(unsigned)entry->bytes);
    return true;
}
static bool voice_poll(void)
{
    headers_t h={0}; esp_http_client_handle_t c=client("/api/v1/messages/inbox",HTTP_METHOD_GET,&h); if (!c) return false;
    bool ok=esp_http_client_open(c,0)==ESP_OK;
    cJSON *reply=ok?json_response(c,&h):NULL;
    kv_msg_inbox_t wire={0}; int kind=kv_msg_inbox(reply,&wire);
    ok=kind>=0;
    kv_msg_in_t incoming={0}; int slot=-1;
    if (ok && kind==1) {
            kv_msg_journal_t next=s_journal; slot=kv_msg_incoming(&next,wire.id,wire.sha,wire.bytes);
            if (slot<0) {
                /* Reclaim ONLY receipts whose ACK succeeded and whose local
                 * file was explicitly deleted. Never lose catalog direction. */
                for (size_t i=0;i<KV_MSG_RECEIPTS;++i) if (next.in[i].state==3) {
                    strcpy(s_request.id,next.in[i].local);
                    if (!rpc(KV_X_INFO,250) && s_request.result==KV_STORE_NOT_FOUND) {
                        memset(&next.in[i],0,sizeof(next.in[i])); break;
                    }
                }
                slot=kv_msg_incoming(&next,wire.id,wire.sha,wire.bytes);
            }
            ok=slot>=0 && save_journal(&next); if (ok) incoming=next.in[slot];
    }
    cJSON_Delete(reply); ok=finish_client(c,ok);
    if (!ok || slot<0) return ok;
    if (incoming.state==1 && !download(&incoming)) return false;
    kv_msg_journal_t next=s_journal; next.in[slot]=incoming; next.in[slot].state=2;
    if (!save_journal(&next) || !acknowledge(&next.in[slot])) return false;
    next.in[slot].state=3;
    if (!save_journal(&next)) return false;
    ESP_LOGI(TAG,"INBOX ACKNOWLEDGED remote=%s local=%s; duplicates suppressed",incoming.remote,incoming.local);
    return true;
}
static bool enqueue(const char *id)
{
    if (!kv_msg_local(id) || strncmp(id,s_device+3,12)) return false;
    strcpy(s_request.id,id); if (!rpc(KV_X_INFO,250)) return false;
    kv_msg_journal_t next=s_journal;
    if (kv_msg_enqueue(&next,id)<0 || !save_journal(&next)) return false;
    ESP_LOGI(TAG,"OUTBOX QUEUED authorized_test=%s; persistent; no other message queued",id); s_next_out=0; return true;
}
static void drain_new_recordings(void)
{
    if (!has_new_pending() || now_ms()<s_new_attempt) return;
    if (!rpc(KV_X_NEW_PEEK,250)) { s_new_attempt=now_ms()+2000; return; }
    char id[30]; strcpy(id,s_request.id);
    /* Journal commit precedes removal of the handoff entry. Reset in between
     * replays the same ID, and kv_msg_enqueue() remains idempotent. */
    if (!enqueue(id)) { s_new_attempt=now_ms()+2000; return; }
    strcpy(s_request.id,id);
    if (!rpc(KV_X_NEW_DONE,250)) {
        ESP_LOGW(TAG,"New-recording handoff ACK deferred; journal already durable, duplicate send suppressed");
        s_new_attempt=now_ms()+2000;
    } else s_new_attempt=0;
}
static bool make_test(void)
{
    s_request.samples=16000; if (!rpc(KV_X_RESERVE,250)) return false;
    char id[30]; strcpy(id,s_request.id);
    if (!rpc(KV_X_BEGIN,250)) return false;
    for (size_t at=0;at<16000;) {
        size_t n=16000-at; if (n>512) n=512;
        for (size_t i=0;i<n;++i) {
            size_t t=at+i; float gain=fminf(1.0f,fminf((float)t/320,(float)(15999-t)/320));
            int16_t v=(int16_t)(2048*sinf(6.28318530718f*440*(float)t/16000)*gain);
            s_request.data[2*i]=(uint8_t)v; s_request.data[2*i+1]=(uint8_t)((uint16_t)v>>8);
        }
        s_request.bytes=n*2;
        if (!rpc(KV_X_WRITE,250)) { (void)rpc(KV_X_ABORT,6000); return false; }
        at+=n; vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (!rpc(KV_X_COMMIT,250)) { (void)rpc(KV_X_ABORT,6000); return false; }
    ESP_LOGI(TAG,"SYNTHETIC TEST SAVED id=%s peak=2048 440Hz 1s; existing messages untouched",id);
    return enqueue(id);
}
static void status(void)
{
    unsigned pending=0; for (size_t i=0;i<KV_MSG_PENDING;++i) pending+=s_journal.out[i].state==1;
    ESP_LOGI(TAG,"VOICE configured=%u enabled_test=%u outbox=%u ready=%u clock_valid=%u TLS=required device=%s; credentials hidden",
        (unsigned)(s_config.url[0]!=0),(unsigned)s_config.enabled,pending,(unsigned)s_healthy,(unsigned)(time(NULL)>=1763942400),s_device);
    ESP_LOGI(TAG,"OPENWA AUTO_NEW_TEST=%u durable_handoff_pending=%u; previous/local-only recordings never scanned",(unsigned)s_config.enabled,(unsigned)has_new_pending());
    for (size_t i=0;i<KV_MSG_PENDING;++i) if (s_journal.out[i].state) ESP_LOGI(TAG,"OUTBOX id=%s state=%s",s_journal.out[i].local,s_journal.out[i].state==1?"PENDING":"RECEIVED_BY_SERVER");
    ESP_LOGI(TAG,"VOICE_MEM free_internal=%u minimum=%u largest=%u task_stack_free=%u",
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),(unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),(unsigned)uxTaskGetStackHighWaterMark(NULL));
}
static void task(void *arg)
{
    (void)arg; esp_err_t rc=load(); s_healthy=rc==ESP_OK;
    if (!s_healthy) { stop_flag(true); ESP_LOGE(TAG,"Messaging disabled: NVS/config=%s; NO erase; audio/network retained",esp_err_to_name(rc)); }
    else {
        portENTER_CRITICAL(&s_lock); s_auto_test=s_config.enabled!=0; portEXIT_CRITICAL(&s_lock);
        stop_flag(!s_config.enabled);
        ESP_LOGI(TAG,"OPENWA MESSAGING READY: TLS+voice enable-test authorizes new SET recordings; previous files NOT queued");
        (void)rpc(KV_X_NEW_PEEK,5000); /* Refresh audio's received-message snapshot after journal recovery. */
    }
    command_t cmd;
    for (;;) {
        if (xQueueReceive(s_commands,&cmd,pdMS_TO_TICKS(100))==pdTRUE) {
            if (cmd.kind==CMD_STATUS) status();
            else if (s_healthy) {
                config_t next=s_config;
                if (cmd.kind==CMD_CONFIG) {
                    strcpy(next.url,cmd.url); strcpy(next.token,cmd.token); next.enabled=0;
                    rc=save_config(&next); stop_flag(true); ESP_LOGI(TAG,"Voice config result=%s; use voice enable-test; token hidden",esp_err_to_name(rc));
                } else if (cmd.kind==CMD_ENABLE || cmd.kind==CMD_DISABLE) {
                    next.enabled=cmd.kind==CMD_ENABLE;
                    rc=save_config(&next); stop_flag(!s_config.enabled); ESP_LOGI(TAG,"Voice enable-test=%u rc=%s",(unsigned)s_config.enabled,esp_err_to_name(rc));
                } else if (cmd.kind==CMD_TEST) { if (!make_test()) ESP_LOGW(TAG,"Test not queued: audio busy/storage full or persistence error; existing files retained"); }
                else if (cmd.kind==CMD_SEND) { if (!enqueue(cmd.id)) ESP_LOGW(TAG,"Cannot queue: invalid ID/queue full/NVS error"); }
                else if (cmd.kind==CMD_CANCEL) {
                    strcpy(s_request.id,cmd.id);
                    bool cancelled=rpc(KV_X_NEW_DONE,250); /* Do not resurrect an explicitly cancelled new capture. */
                    if (cancelled) {
                        kv_msg_journal_t next_j=s_journal;
                        for (size_t i=0;i<KV_MSG_PENDING;++i) if (!strcmp(next_j.out[i].local,cmd.id)) memset(&next_j.out[i],0,sizeof(next_j.out[i]));
                        cancelled=save_journal(&next_j);
                    }
                    ESP_LOGI(TAG,"Cancel outbox metadata only, local WAV retained: %s",cancelled?"OK":"NOT_COMMITTED");
                }
                else if (cmd.kind==CMD_POLL) s_next_in=0;
                else if (cmd.kind==CMD_RESET) {
                    bool reset=rpc(KV_X_RESET_DEMO,10000);
                    s_next_in=now_ms()+30000; s_next_out=now_ms()+2000; s_in_failures=s_out_failures=0;
                    ESP_LOGW(TAG,"VOICE RESET-DEMO %s; queues/audio files cleared, config preserved; enable-test when backend is clean",reset?"OK":"FAILED");
                }
                kv_secret_clear(&next,sizeof(next));
            }
            kv_secret_clear(&cmd,sizeof(cmd));
        }
        if (s_healthy) drain_new_recordings();
        char ip[16]; int rssi;
        if (!s_healthy || !s_config.enabled || stopped() || kv_wifi_info(ip,&rssi)!=ESP_OK || !strcmp(ip,"0.0.0.0")) continue;
        if (time(NULL)<1763942400) {
            if (!s_sntp && now_ms()>=s_clock_attempt) {
                esp_sntp_config_t clock=ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org"); clock.wait_for_sync=false;
                esp_err_t clock_rc=esp_netif_sntp_init(&clock);
                s_sntp=clock_rc==ESP_OK || clock_rc==ESP_ERR_INVALID_STATE;
                s_clock_attempt=now_ms()+30000;
                if (!s_sntp) ESP_LOGW(TAG,"SNTP setup=%s; TLS remains fail-closed",esp_err_to_name(clock_rc));
            }
            if (now_ms()>=s_clock_log) { ESP_LOGW(TAG,"TLS waiting for valid clock (SNTP); offline LAN fallback: voice time UNIX_SECONDS; certificate verification NEVER disabled"); s_clock_log=now_ms()+30000; }
            continue;
        }
        uint64_t now=now_ms(); bool did=false,ok=true,was_in=false; s_deferred=false;
        if (now>=s_next_in) { did=true; was_in=true; ok=voice_poll(); s_next_in=now_ms()+30000; }
        if (!did && now>=s_next_out) {
            for (size_t n=0;n<KV_MSG_PENDING;++n) {
                size_t i=(s_out_cursor+n)%KV_MSG_PENDING;
                if (s_journal.out[i].state!=1) continue;
                did=true; ok=upload(s_journal.out[i].local);
                if (ok) { kv_msg_journal_t next=s_journal; next.out[i].state=2; ok=save_journal(&next); }
                s_out_cursor=(unsigned)((i+1)%KV_MSG_PENDING);
                break;
            }
            s_next_out=now_ms()+2000;
        }
        if (did) {
            unsigned *failures=was_in?&s_in_failures:&s_out_failures;
            if (ok) *failures=0;
            else if(s_deferred) {
                if(was_in) s_next_in=now_ms()+2000; else s_next_out=now_ms()+2000;
                /* Human capture/playback is expected contention, not a transfer failure. */
            }
            else {
                if (*failures<6) ++*failures;
                if (was_in) s_next_in=now_ms()+kv_msg_backoff(*failures); else s_next_out=now_ms()+kv_msg_backoff(*failures);
                if(*failures==1 || *failures==6) ESP_LOGW(TAG,"Voice %s retry: failure=%u retry_ms=%u storage=%s; no receipt assumed",was_in?"inbox":"outbox",*failures,kv_msg_backoff(*failures),kv_store_result_name(s_request.result));
            }
        }
    }
}
static int console(int argc,char **argv)
{
    command_t c={0}; bool valid=argc==2;
    if (valid && !strcmp(argv[1],"status")) c.kind=CMD_STATUS;
    else if (valid && !strcmp(argv[1],"config")) {
        c.kind=CMD_CONFIG;
        valid=kv_network_console_hidden("Voice HTTPS URL https://PRIVATE_IP:8443",c.url,sizeof(c.url)) && endpoint(c.url) &&
              kv_network_console_hidden("DEDICATED voice token (64lowerhex)",c.token,sizeof(c.token)) && kv_token_valid(c.token);
    } else if (valid && !strcmp(argv[1],"enable-test")) c.kind=CMD_ENABLE;
    else if (valid && !strcmp(argv[1],"disable")) { c.kind=CMD_DISABLE; stop_flag(true); }
    else if (valid && !strcmp(argv[1],"send-test")) c.kind=CMD_TEST;
    else if (valid && !strcmp(argv[1],"inbox")) c.kind=CMD_POLL;
    else if (valid && !strcmp(argv[1],"reset-demo")) { c.kind=CMD_RESET; stop_flag(true); }
    else if (argc==3 && !strcmp(argv[1],"reset-demo") && !strcmp(argv[2],"confirmed")) { c.kind=CMD_RESET; stop_flag(true); valid=true; }
    else if (argc==4 && !strcmp(argv[1],"send") && kv_msg_local(argv[2]) && !strcmp(argv[3],"authorized-test")) { c.kind=CMD_SEND; strcpy(c.id,argv[2]); valid=true; }
    else if (argc==3 && !strcmp(argv[1],"cancel-send") && kv_msg_local(argv[2])) { c.kind=CMD_CANCEL; strcpy(c.id,argv[2]); valid=true; }
    else if (argc==3 && !strcmp(argv[1],"time")) {
        char *end; unsigned long long value=strtoull(argv[2],&end,10);
        if (*argv[2] && !*end && value>=1763942400 && value<=2082758400ULL) {
            const struct timeval tv={.tv_sec=(time_t)value};
            return settimeofday(&tv,NULL)==0?0:1;
        }
        valid=false;
    } else valid=false;
    bool sent=valid && s_commands && xQueueSend(s_commands,&c,0)==pdTRUE;
    kv_secret_clear(&c,sizeof(c));
    if (!sent) printf("Usage: voice status|config|enable-test|disable|send-test|inbox|reset-demo | voice send ID authorized-test | voice cancel-send ID | voice time UNIX_SECONDS. Busy: retry. No inline secrets.\n");
    return sent?0:1;
}
esp_err_t kv_messaging_console_register(void)
{
    const esp_console_cmd_t cmd={.command="voice",.help="Encrypted OpenWA test messaging; enable-test autoqueues ONLY new SET recordings",.func=console};
    return esp_console_cmd_register(&cmd);
}
esp_err_t kv_messaging_init(void)
{
    if (s_commands) return ESP_ERR_INVALID_STATE;
    if (psa_crypto_init()!=PSA_SUCCESS) return ESP_FAIL;
    s_request.done=xSemaphoreCreateBinary(); if (!s_request.done) return ESP_ERR_NO_MEM;
    s_commands=xQueueCreate(2,sizeof(command_t)); if (!s_commands) { vSemaphoreDelete(s_request.done); s_request.done=NULL; return ESP_ERR_NO_MEM; }
    if (xTaskCreate(task,"kv_messaging",12288,NULL,1,NULL)!=pdPASS) { vQueueDelete(s_commands); s_commands=NULL; vSemaphoreDelete(s_request.done); s_request.done=NULL; return ESP_ERR_NO_MEM; }
    return ESP_OK;
}
