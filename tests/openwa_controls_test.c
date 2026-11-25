/* Production service selection and save hook, plus production durable handoff. */
#include "../main/kv_message_service.c"
#include "kv_msg_journal.h"
#include <assert.h>
#include <stdio.h>

static unsigned loaded_calls,notify_calls,save_calls;
static unsigned heard_calls,deleted_calls;
static bool reclaim_enabled;
static char played[30],notified[30];
static kv_store_result_t save_result=KV_STORE_OK;
static const char *incoming_one="020102030405-0000000000000002";
static const char *incoming_two="020102030405-0000000000000004";
static const kv_fs_t dummy_fs={0};
const char *esp_err_to_name(esp_err_t error) { (void)error; return "HOST_ERROR"; }
const char *kv_store_result_name(kv_store_result_t result) { (void)result; return "HOST_STORE_RESULT"; }
esp_err_t esp_read_mac(uint8_t *d,int type) { (void)type; const uint8_t id[6]={2,1,2,3,4,5}; memcpy(d,id,6); return ESP_OK; }
esp_err_t kv_storage_mount(void) { return ESP_OK; }
void kv_storage_log_info(void) {}
const kv_fs_t *kv_storage_fs(void) { return &dummy_fs; }
kv_store_result_t kv_messages_open(kv_message_manager_t *m,const kv_fs_t *fs,const uint8_t device[6])
{
    m->fs=fs; m->initialized=true; m->limit=5; m->count=3; memcpy(m->device,device,6); return KV_STORE_OK;
}
kv_store_result_t kv_messages_scan(kv_message_manager_t *m) { (void)m; return KV_STORE_OK; }
bool kv_messages_can_save(const kv_message_manager_t *m,size_t samples) { return m->initialized && samples<=80000 && m->count<m->limit; }
bool kv_messaging_reclaimable_owned(const char *id)
{
    return reclaim_enabled && (!strcmp(id,"020102030405-0000000000000001") || !strcmp(id,incoming_one));
}
esp_err_t kv_messaging_heard_owned(const char *id) { assert(!strcmp(id,incoming_two)); ++heard_calls; return ESP_OK; }
kv_store_result_t kv_messages_delete(kv_message_manager_t *m,const char *id)
{
    assert(kv_messaging_reclaimable_owned(id)); ++deleted_calls;
    for(size_t i=0;i<m->count;++i) if(!strcmp(m->messages[i].id,id)) {
        memmove(m->messages+i,m->messages+i+1,(m->count-i-1)*sizeof(m->messages[0])); --m->count; return KV_STORE_OK;
    }
    return KV_STORE_NOT_FOUND;
}
kv_store_result_t kv_messages_save(kv_message_manager_t *m,const int16_t *pcm,size_t samples,char id[30])
{
    (void)m; (void)pcm; (void)samples; ++save_calls;
    strcpy(id,"020102030405-0000000000000006"); return save_result;
}
esp_err_t kv_messaging_recorded_owned(const char *id) { ++notify_calls; strcpy(notified,id); return ESP_OK; }
const char *kv_messaging_direction(const char *id)
{
    return !strcmp(id,incoming_one)||!strcmp(id,incoming_two)?"INCOMING":"LOCAL_OUTGOING";
}
kv_store_result_t kv_messages_load(kv_message_manager_t *m,const char *id,int16_t *pcm,size_t capacity,size_t *samples)
{
    (void)m; assert(capacity>=1); ++loaded_calls; strcpy(played,id); pcm[0]=123; *samples=1; return KV_STORE_OK;
}
static void service_controls(void)
{
    kv_message_service_start(); assert(s_manager.count==3 && notify_calls==0); /* No replay of prior files. */
    int16_t pcm[2]={123,456};
    assert(kv_message_service_save(pcm,2)==KV_STORE_OK && notify_calls==1 && save_calls==1);
    assert(!strcmp(notified,"020102030405-0000000000000006"));
    save_result=KV_STORE_IO;
    assert(kv_message_service_save(pcm,2)==KV_STORE_IO && notify_calls==1); /* No failed-save send. */
    s_manager.count=5;
    for(unsigned i=0;i<5;++i) {
        snprintf(s_manager.messages[i].id,30,"020102030405-%016x",i+1);
        s_manager.messages[i].sequence=i+1; s_manager.messages[i].status=KV_MESSAGE_VALID;
    }
    size_t samples=0;
    assert(kv_message_service_latest(pcm,2,&samples)==KV_STORE_OK && !strcmp(played,incoming_two));
    kv_message_service_played(); assert(heard_calls==1);
    assert(kv_message_service_has_message());
    s_manager.messages[3].status=KV_MESSAGE_CORRUPT;
    assert(kv_message_service_latest(pcm,2,&samples)==KV_STORE_OK && !strcmp(played,incoming_one));
    s_manager.messages[1].status=KV_MESSAGE_CORRUPT;
    unsigned before=loaded_calls;
    assert(kv_message_service_latest(pcm,2,&samples)==KV_STORE_NOT_FOUND && loaded_calls==before);
    assert(!kv_message_service_has_message());
    for(unsigned i=0;i<5;++i) s_manager.messages[i].status=KV_MESSAGE_VALID;
    assert(!kv_message_service_can_record());
    assert(kv_message_service_prepare_record()==KV_STORE_FULL && deleted_calls==0);
    reclaim_enabled=true; assert(kv_message_service_can_record());
    assert(kv_message_service_prepare_record()==KV_STORE_OK && deleted_calls==1 && s_manager.count==4);
    assert(strcmp(s_manager.messages[0].id,"020102030405-0000000000000001"));
    puts("PASS DEMO owner reclaim: no deletion when unsent/unheard; oldest eligible removed only when full; received has-message and completed-play heard hook");
    puts("PASS production SET-save hook: only newly committed ID; no startup/failed-save enqueue; MODE latest valid INCOMING, never outgoing fallback");
}
static void handoff(void)
{
    kv_msg_new_recordings_t q; kv_msg_new_init(&q); assert(kv_msg_new_valid(&q) && q.count==0);
    char id[30];
    for(unsigned i=0;i<KV_MSG_NEW_RECORDINGS;++i) {
        snprintf(id,sizeof(id),"020102030405-%016x",i+4);
        assert(kv_msg_new_add(&q,id) && q.count==i+1 && kv_msg_new_valid(&q));
        assert(kv_msg_new_add(&q,id) && q.count==i+1);
    }
    assert(!kv_msg_new_add(&q,"020102030405-0000000000000009"));
    assert(!kv_msg_new_add(&q,"../../message"));
    kv_msg_new_recordings_t durable=q;
    for(size_t i=0;i<sizeof(q);++i) { ((uint8_t *)&q)[i]^=1; assert(!kv_msg_new_valid(&q)); q=durable; }
    kv_msg_journal_t journal; kv_msg_journal_init(&journal);
    strcpy(id,q.ids[0]);
    int slot=kv_msg_enqueue(&journal,id); assert(slot>=0 && journal.out[slot].state==1);
    /* Restart after journal commit but before deleting handoff entry. */
    q=durable; kv_msg_journal_t reboot=journal;
    assert(kv_msg_enqueue(&reboot,q.ids[0])==slot && !memcmp(&reboot,&journal,sizeof(journal)));
    assert(kv_msg_new_done(&q,id) && q.count==4 && kv_msg_new_valid(&q));
    assert(kv_msg_new_done(&q,id) && q.count==4); /* Replayed ACK. */
    for(unsigned i=0;i<KV_MSG_PENDING;++i) if(reboot.out[i].state) assert(strcmp(reboot.out[i].local,"020102030405-0000000000000001"));
    while(q.count) { strcpy(id,q.ids[0]); assert(kv_msg_new_done(&q,id)); }
    assert(kv_msg_new_valid(&q));
    printf("PASS durable new-recording handoff: CRC every byte, max5, FIFO, duplicate/reboot between journal+ACK, no old ID; blob=%u bytes\n",(unsigned)sizeof(q));
}
int main(void) { service_controls(); handoff(); return 0; }
