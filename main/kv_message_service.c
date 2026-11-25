#include "kv_message_service.h"
#include "kv_transfer.h"
#include "kv_messaging.h"
#include "kv_storage.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include <inttypes.h>
#include <string.h>

static const char *TAG="kv_messages";
static kv_message_manager_t s_manager;
static kv_storage_confirmation_t s_confirmation;
static uint8_t s_device[6];
static bool s_device_ok;
static char s_playing_id[30];
static kv_import_t s_incoming;
static const char *status(kv_message_status_t s)
{
    static const char *names[]={"VALID","INCOMPLETE","CORRUPT","DUPLICATE"};
    return (unsigned)s<4?names[s]:"UNKNOWN";
}
void kv_message_service_start(void)
{
    memset(&s_manager,0,sizeof(s_manager));
    s_device_ok=esp_read_mac(s_device,ESP_MAC_WIFI_STA)==ESP_OK; /* identity only; no Wi-Fi initialization */
    esp_err_t rc=kv_storage_mount(); kv_storage_log_info();
    if (rc!=ESP_OK || !s_device_ok) {
        ESP_LOGW(TAG,"Storage unavailable (%s); reference audio remains usable; no permanent recording until initialized",esp_err_to_name(rc));
        return;
    }
    kv_store_result_t result=kv_messages_open(&s_manager,kv_storage_fs(),s_device);
    ESP_LOGI(TAG,"Recover: %s entries=%u limit=%u initialized=%u",kv_store_result_name(result),
        (unsigned)s_manager.count,(unsigned)s_manager.limit,(unsigned)s_manager.initialized);
}
void kv_message_service_refresh(void)
{
    if (s_manager.fs) {
        kv_store_result_t rc=kv_messages_scan(&s_manager);
        if (rc!=KV_STORE_OK) { s_manager.initialized=false; ESP_LOGE(TAG,"Catalog refresh: %s",kv_store_result_name(rc)); }
    }
}
static const kv_message_info_t *latest_incoming(void)
{
    const kv_message_info_t *last=NULL;
    for (size_t i=0;i<s_manager.count;++i) {
        const kv_message_info_t *candidate=&s_manager.messages[i];
        if (candidate->status==KV_MESSAGE_VALID && !strcmp(kv_messaging_direction(candidate->id),"INCOMING") &&
            (!last || candidate->sequence>last->sequence)) last=candidate;
    }
    return last;
}
static const kv_message_info_t *reclaimable(void)
{
    const kv_message_info_t *oldest=NULL;
    for(size_t i=0;i<s_manager.count;++i) {
        const kv_message_info_t *candidate=&s_manager.messages[i];
        if(candidate->status==KV_MESSAGE_VALID && kv_messaging_reclaimable_owned(candidate->id) &&
           (!oldest || candidate->sequence<oldest->sequence)) oldest=candidate;
    }
    return oldest;
}
bool kv_message_service_can_record(void)
{
    return kv_messages_can_save(&s_manager,KV_MESSAGE_MAX_SAMPLES) ||
        (s_manager.initialized && !s_manager.overflow && !s_manager.unknown_files && reclaimable()!=NULL);
}
bool kv_message_service_has_message(void) { return latest_incoming()!=NULL; }
static kv_store_result_t ensure_space(size_t samples)
{
    kv_message_service_refresh();
    if(!s_manager.initialized || s_manager.overflow || s_manager.unknown_files) return KV_STORE_UNINITIALIZED;
    while(!kv_messages_can_save(&s_manager,samples)) {
        const kv_message_info_t *oldest=reclaimable();
        if(!oldest) return KV_STORE_FULL;
        char id[30]; strcpy(id,oldest->id);
        kv_store_result_t rc=kv_messages_delete(&s_manager,id);
        if(rc!=KV_STORE_OK) return rc;
        ESP_LOGI(TAG,"AUTO SPACE removed=%s reason=confirmed_sent_or_fully_heard; unsent/unheard retained",id);
    }
    return KV_STORE_OK;
}
kv_store_result_t kv_message_service_prepare_record(void) { return ensure_space(KV_MESSAGE_MAX_SAMPLES); }
void kv_message_service_played(void)
{
    if(s_playing_id[0] && !strcmp(kv_messaging_direction(s_playing_id),"INCOMING")) {
        esp_err_t rc=kv_messaging_heard_owned(s_playing_id);
        ESP_LOGI(TAG,"PLAYED RECEIVED id=%s complete=1 heard_persist=%s",s_playing_id,esp_err_to_name(rc));
    }
}
kv_store_result_t kv_message_service_save(const int16_t *pcm,size_t samples)
{
    char id[30];
    kv_store_result_t rc=kv_messages_save(&s_manager,pcm,samples,id);
    if (rc==KV_STORE_OK) {
        ESP_LOGI(TAG,"SAVED id=%s samples=%u duration_ms=%u file_bytes=%u CRC=OK committed=1",
            id,(unsigned)samples,(unsigned)(samples*1000/16000),(unsigned)(samples*2+KV_WAV_OVERHEAD));
        esp_err_t queued=kv_messaging_recorded_owned(id);
        if (queued==ESP_OK) ESP_LOGI(TAG,"AUTO TEST OUTBOX durable new recording=%s; previous files not scanned",id);
        else if (queued==ESP_ERR_INVALID_STATE) ESP_LOGI(TAG,"LOCAL ONLY id=%s: automatic test send disabled; no later automatic enqueue",id);
        else ESP_LOGE(TAG,"AUTO TEST QUEUE FAILED id=%s rc=%s; WAV retained, manual voice send required",id,esp_err_to_name(queued));
    }
    else ESP_LOGE(TAG,"SAVE FAILED: %s. Previous messages preserved; no automatic deletion",kv_store_result_name(rc));
    kv_message_service_refresh(); return rc;
}
static kv_store_result_t load(const char *id,int16_t *pcm,size_t capacity,size_t *samples)
{
    kv_store_result_t rc=kv_messages_load(&s_manager,id,pcm,capacity,samples);
    if (rc==KV_STORE_OK) { strcpy(s_playing_id,id); ESP_LOGI(TAG,"STORED PLAY id=%s samples=%u CRC=OK (no renormalization)",id,(unsigned)*samples); }
    else ESP_LOGW(TAG,"Stored playback rejected: %s",kv_store_result_name(rc));
    return rc;
}
kv_store_result_t kv_message_service_latest(int16_t *pcm,size_t capacity,size_t *samples)
{
    kv_message_service_refresh();
    const kv_message_info_t *last=latest_incoming();
    if (!last) { ESP_LOGI(TAG,"No received message available; MODE does not play local outgoing recordings"); return KV_STORE_NOT_FOUND; }
    return load(last->id,pcm,capacity,samples);
}
static void list(void)
{
    kv_message_service_refresh();
    ESP_LOGI(TAG,"MESSAGES entries=%u limit=%u total=%u used=%u free=%u initialized=%u overflow=%u unknown_files=%u",
        (unsigned)s_manager.count,(unsigned)s_manager.limit,(unsigned)s_manager.total,(unsigned)s_manager.used,
        (unsigned)(s_manager.total>=s_manager.used?s_manager.total-s_manager.used:0),(unsigned)s_manager.initialized,
        (unsigned)s_manager.overflow,(unsigned)s_manager.unknown_files);
    for (size_t i=0;i<s_manager.count;++i) {
        const kv_message_info_t *m=&s_manager.messages[i];
        ESP_LOGI(TAG,"id=%s status=%s bytes=%u duration_ms=%u%s direction=%s",m->id,status(m->status),(unsigned)m->bytes,
            (unsigned)(m->samples*1000/16000),!strcmp(m->id,s_manager.selected)?" selected_for_console_play":"",kv_messaging_direction(m->id));
    }
}

void kv_message_service_transfer(kv_transfer_t *q)
{
    switch(q->op) {
    case KV_X_INFO: q->result=kv_messages_export_info(&s_manager,q->id,&q->total); break;
    case KV_X_READ: q->result=kv_messages_export_chunk(&s_manager,q->id,q->offset,q->data,q->bytes,&q->total); break;
    case KV_X_RESERVE:
        q->result=ensure_space(q->samples);
        if(q->result==KV_STORE_OK) q->result=kv_messages_import_reserve(&s_manager,q->samples,q->id);
        break;
    case KV_X_BEGIN: q->result=kv_messages_import_begin(&s_manager,&s_incoming,q->id,q->samples,true); break;
    case KV_X_WRITE: q->result=kv_messages_import_write(&s_manager,&s_incoming,q->data,q->bytes); break;
    case KV_X_COMMIT: q->result=kv_messages_import_commit(&s_manager,&s_incoming); break;
    case KV_X_ABORT: q->result=kv_messages_import_abort(&s_manager,&s_incoming); break;
    case KV_X_PERSIST: q->result=kv_messaging_store_owned(q->key,q->payload,q->payload_bytes)==ESP_OK?KV_STORE_OK:KV_STORE_IO; break;
    case KV_X_NEW_PEEK: {
        esp_err_t rc=kv_messaging_new_record_owned(false,q->id);
        q->result=rc==ESP_OK?KV_STORE_OK:(rc==ESP_ERR_NOT_FOUND?KV_STORE_NOT_FOUND:KV_STORE_IO);
        break;
    }
    case KV_X_NEW_DONE: q->result=kv_messaging_new_record_owned(true,q->id)==ESP_OK?KV_STORE_OK:KV_STORE_IO; break;
    case KV_X_RESET_DEMO:
        q->result=kv_messages_import_abort(&s_manager,&s_incoming);
        while(q->result==KV_STORE_OK && s_manager.count) {
            char id[30]; strcpy(id,s_manager.messages[0].id); q->result=kv_messages_delete(&s_manager,id);
        }
        if(q->result==KV_STORE_OK) q->result=kv_messaging_reset_owned()==ESP_OK?KV_STORE_OK:KV_STORE_IO;
        s_playing_id[0]=0;
        ESP_LOGW(TAG,"DEMO RESET result=%s entries=%u/limit=%u; monotonic counter/WiFi/voice config preserved",kv_store_result_name(q->result),(unsigned)s_manager.count,(unsigned)s_manager.limit);
        break;
    default: q->result=KV_STORE_INVALID; break;
    }
}
kv_store_result_t kv_message_service_execute(const kv_storage_command_t *cmd,int16_t *pcm,size_t capacity,size_t *samples,bool *play)
{
    *play=false;
    uint64_t now=(uint64_t)esp_timer_get_time();
    kv_store_result_t rc=KV_STORE_OK;
    switch (cmd->kind) {
    case KV_CMD_LIST: list(); break;
    case KV_CMD_INFO: kv_storage_log_info(); list(); break;
    case KV_CMD_SELECT:
        rc=kv_messages_select(&s_manager,cmd->id);
        if (rc==KV_STORE_OK) ESP_LOGI(TAG,"Selected %s for console play; MODE short plays newest INCOMING",cmd->id);
        break;
    case KV_CMD_PLAY: {
        const char *id=cmd->id[0]?cmd->id:s_manager.selected;
        rc=load(id,pcm,capacity,samples); *play=rc==KV_STORE_OK; break;
    }
    case KV_CMD_DELETE: {
        const kv_message_info_t *entry=kv_messages_find(&s_manager,cmd->id);
        if (!entry) { rc=KV_STORE_NOT_FOUND; break; }
        uint32_t token=esp_random();
        kv_storage_confirmation_set(&s_confirmation,KV_CMD_CONFIRM_DELETE,cmd->id,token,now);
        ESP_LOGW(TAG,"DELETE PREVIEW id=%s status=%s bytes=%u. Confirm within 30s: confirm delete %s %08" PRIx32,
            entry->id,status(entry->status),(unsigned)entry->bytes,entry->id,token);
        break;
    }
    case KV_CMD_CONFIRM_DELETE:
        if (!kv_storage_confirmation_take(&s_confirmation,cmd,now)) { rc=KV_STORE_INVALID; break; }
        rc=kv_messages_delete(&s_manager,cmd->id);
        if (rc==KV_STORE_OK) ESP_LOGI(TAG,"DELETED confirmed id=%s",cmd->id);
        break;
    case KV_CMD_INIT: {
        if (s_manager.initialized || !s_device_ok) { rc=KV_STORE_INVALID; break; }
        uint32_t token=esp_random();
        kv_storage_confirmation_set(&s_confirmation,KV_CMD_CONFIRM_INIT,NULL,token,now);
        ESP_LOGW(TAG,"INIT PREVIEW partition=%s 0x%x..0x%x. Only erased media or empty mounted volume; nonblank unknown data NEVER formatted. Confirm within 30s: confirm init %08" PRIx32,
            KV_STORAGE_LABEL,KV_STORAGE_OFFSET,KV_STORAGE_OFFSET+KV_STORAGE_BYTES,token);
        break;
    }
    case KV_CMD_CONFIRM_INIT: {
        if (!kv_storage_confirmation_take(&s_confirmation,cmd,now)) { rc=KV_STORE_INVALID; break; }
        esp_err_t result=kv_storage_initialize_blank_confirmed();
        if (result!=ESP_OK) { ESP_LOGE(TAG,"Storage init refused/failed: %s; no erase-all recovery",esp_err_to_name(result)); rc=KV_STORE_IO; break; }
        rc=kv_messages_open(&s_manager,kv_storage_fs(),s_device);
        if (rc==KV_STORE_UNINITIALIZED) rc=kv_messages_initialize_empty(&s_manager);
        ESP_LOGI(TAG,"Storage initialization: %s",kv_store_result_name(rc));
        break;
    }
    case KV_CMD_CANCEL: s_confirmation.pending=false; ESP_LOGI(TAG,"Pending confirmation cancelled"); break;
    default: rc=KV_STORE_INVALID; break;
    }
    kv_message_service_refresh();
    if (rc!=KV_STORE_OK) ESP_LOGW(TAG,"Storage command result=%s",kv_store_result_name(rc));
    return rc;
}
