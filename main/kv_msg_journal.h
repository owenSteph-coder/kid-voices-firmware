#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#define KV_MSG_JOURNAL_VERSION 1u
#define KV_MSG_PENDING 10u
#define KV_MSG_RECEIPTS 10u
typedef struct { char local[30]; uint8_t state; uint8_t reserved; } kv_msg_out_t;
typedef struct { char remote[33],local[30],sha[65]; uint32_t bytes; uint8_t state; uint8_t reserved[3]; } kv_msg_in_t;
typedef struct {
    uint32_t version;
    kv_msg_out_t out[KV_MSG_PENDING];
    kv_msg_in_t in[KV_MSG_RECEIPTS];
    uint32_t crc;
} kv_msg_journal_t;
bool kv_msg_hex(const char *value,size_t length);
bool kv_msg_local(const char *id);
void kv_msg_journal_init(kv_msg_journal_t *j);
void kv_msg_journal_seal(kv_msg_journal_t *j);
bool kv_msg_journal_valid(const kv_msg_journal_t *j);
int kv_msg_enqueue(kv_msg_journal_t *j,const char *local);
int kv_msg_incoming(kv_msg_journal_t *j,const char *remote,const char *sha,uint32_t bytes);
uint32_t kv_msg_backoff(unsigned failures);

/* Only newly committed, explicitly enabled test recordings enter this handoff.
 * It is a separate NVS blob so audio and messaging never mutate one journal. */
#define KV_MSG_NEW_RECORDINGS 5u
typedef struct {
    uint32_t version,count;
    char ids[KV_MSG_NEW_RECORDINGS][30];
    uint8_t reserved[2];
    uint32_t crc;
} kv_msg_new_recordings_t;
void kv_msg_new_init(kv_msg_new_recordings_t *q);
bool kv_msg_new_valid(const kv_msg_new_recordings_t *q);
bool kv_msg_new_add(kv_msg_new_recordings_t *q,const char *id);
bool kv_msg_new_done(kv_msg_new_recordings_t *q,const char *id);
