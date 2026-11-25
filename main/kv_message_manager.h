#pragma once
#include "kv_fs.h"
#include "kv_wav.h"

#define KV_MESSAGE_MAX 10u
#define KV_MESSAGE_CATALOG 32u
#define KV_MESSAGE_ID_LENGTH 29u
#define KV_MESSAGE_MAX_SAMPLES 80000u
#define KV_MESSAGE_RESERVE 65536u
typedef enum {
    KV_STORE_OK, KV_STORE_INVALID, KV_STORE_IO, KV_STORE_CORRUPT,
    KV_STORE_FULL, KV_STORE_NOT_FOUND, KV_STORE_UNINITIALIZED, KV_STORE_CONFLICT, KV_STORE_BUSY
} kv_store_result_t;
typedef enum { KV_MESSAGE_VALID, KV_MESSAGE_INCOMPLETE, KV_MESSAGE_CORRUPT, KV_MESSAGE_DUPLICATE } kv_message_status_t;
typedef struct {
    char id[KV_MESSAGE_ID_LENGTH+1];
    uint64_t sequence;
    size_t bytes,samples;
    kv_message_status_t status;
    bool wav,part;
} kv_message_info_t;
typedef struct {
    const kv_fs_t *fs;
    uint8_t device[6];
    uint64_t sequence;
    bool initialized,overflow,unknown_files;
    size_t count,limit,total,used;
    kv_message_info_t messages[KV_MESSAGE_CATALOG];
    char selected[KV_MESSAGE_ID_LENGTH+1];
} kv_message_manager_t;

/* All functions run in ONE owner task; future Wi-Fi access must use its queue. */
kv_store_result_t kv_messages_open(kv_message_manager_t *m,const kv_fs_t *fs,const uint8_t device[6]);
/* Explicit confirmation required by caller. Only initializes an empty volume. */
kv_store_result_t kv_messages_initialize_empty(kv_message_manager_t *m);
kv_store_result_t kv_messages_scan(kv_message_manager_t *m);
bool kv_messages_can_save(const kv_message_manager_t *m,size_t samples);
const kv_message_info_t *kv_messages_latest(const kv_message_manager_t *m);
const kv_message_info_t *kv_messages_find(const kv_message_manager_t *m,const char *id);
kv_store_result_t kv_messages_save(kv_message_manager_t *m,const int16_t *pcm,size_t samples,char id[30]);
kv_store_result_t kv_messages_load(kv_message_manager_t *m,const char *id,int16_t *pcm,size_t capacity,size_t *samples);
/* Internal API: externally reachable deletion must have confirmed ID/token. */
kv_store_result_t kv_messages_delete(kv_message_manager_t *m,const char *id);
kv_store_result_t kv_messages_select(kv_message_manager_t *m,const char *id);
/* Reusable export API: validated full WAV, bounded byte-range read, no networking. */
kv_store_result_t kv_messages_read_wav(kv_message_manager_t *m,const char *id,size_t offset,void *data,size_t bytes,size_t *read_bytes);
bool kv_message_id_parse(const char *id,uint8_t device[6],uint64_t *seq);
void kv_message_id(char id[30],const uint8_t device[6],uint64_t seq);
const char *kv_store_result_name(kv_store_result_t result);

/* Streaming import/export: caller MUST be the existing filesystem owner.
 * Wire WAV is canonical44-byte header+PCM; local kvmd/footer remains unchanged.
 * Reserve, persist remote/local binding, THEN begin. Resume may discard only
 * that binding's incomplete .part, never a committed .wav. */
typedef struct { int fd; bool active; char id[30]; size_t samples,written; uint32_t crc; } kv_import_t;
kv_store_result_t kv_messages_export_info(kv_message_manager_t *m,const char *id,size_t *bytes);
kv_store_result_t kv_messages_export_chunk(kv_message_manager_t *m,const char *id,size_t offset,void *data,size_t bytes,size_t *got);
kv_store_result_t kv_messages_import_reserve(kv_message_manager_t *m,size_t samples,char id[30]);
kv_store_result_t kv_messages_import_begin(kv_message_manager_t *m,kv_import_t *in,const char *id,size_t samples,bool resume_owned);
kv_store_result_t kv_messages_import_write(kv_message_manager_t *m,kv_import_t *in,const void *pcm,size_t bytes);
kv_store_result_t kv_messages_import_commit(kv_message_manager_t *m,kv_import_t *in);
kv_store_result_t kv_messages_import_abort(kv_message_manager_t *m,kv_import_t *in);
