#include "kv_msg_journal.h"
#include "kv_wav.h"
#include <string.h>
#include <stddef.h>
bool kv_msg_hex(const char *s,size_t n)
{
    if (!s || strlen(s)!=n) return false;
    for (size_t i=0;i<n;++i) if (!((s[i]>='0'&&s[i]<='9')||(s[i]>='a'&&s[i]<='f'))) return false;
    return true;
}
bool kv_msg_local(const char *id)
{
    if (!id || strlen(id)!=29 || id[12]!='-') return false;
    char first[13]; memcpy(first,id,12); first[12]=0;
    bool nonzero=false; for (size_t i=13;i<29;++i) nonzero|=id[i]!='0';
    return kv_msg_hex(first,12) && kv_msg_hex(id+13,16) && nonzero;
}
void kv_msg_journal_seal(kv_msg_journal_t *j) { j->crc=kv_crc32(0xffffffffu,j,offsetof(kv_msg_journal_t,crc))^0xffffffffu; }
void kv_msg_journal_init(kv_msg_journal_t *j) { memset(j,0,sizeof(*j)); j->version=KV_MSG_JOURNAL_VERSION; kv_msg_journal_seal(j); }
bool kv_msg_journal_valid(const kv_msg_journal_t *j)
{
    if (!j || j->version!=KV_MSG_JOURNAL_VERSION || j->crc!=(kv_crc32(0xffffffffu,j,offsetof(kv_msg_journal_t,crc))^0xffffffffu)) return false;
    for (size_t i=0;i<KV_MSG_PENDING;++i) {
        const kv_msg_out_t *e=&j->out[i];
        if (e->state>2 || e->reserved || e->local[29]) return false;
        if (e->state && !kv_msg_local(e->local)) return false;
        for (size_t k=i+1;e->state && k<KV_MSG_PENDING;++k) if (j->out[k].state && !strcmp(e->local,j->out[k].local)) return false;
    }
    for (size_t i=0;i<KV_MSG_RECEIPTS;++i) {
        const kv_msg_in_t *e=&j->in[i];
        if (e->state>3 || e->remote[32] || e->local[29] || e->sha[64] || e->reserved[0] || e->reserved[1] || e->reserved[2]) return false;
        if (e->state && (!kv_msg_hex(e->remote,32) || !kv_msg_hex(e->sha,64) || e->bytes<46 || e->bytes>160044 || (e->bytes&1) || (e->local[0] && !kv_msg_local(e->local)))) return false;
        if (e->state>=2 && !e->local[0]) return false;
        for (size_t k=i+1;e->state && k<KV_MSG_RECEIPTS;++k) if (j->in[k].state && !strcmp(e->remote,j->in[k].remote)) return false;
    }
    return true;
}
int kv_msg_enqueue(kv_msg_journal_t *j,const char *local)
{
    if (!kv_msg_local(local)) return -1;
    int free_slot=-1;
    for (size_t i=0;i<KV_MSG_PENDING;++i) {
        if (j->out[i].state && !strcmp(j->out[i].local,local)) return (int)i;
        if (free_slot<0 && j->out[i].state!=1) free_slot=(int)i;
    }
    if (free_slot<0) return -1;
    kv_msg_out_t *e=&j->out[free_slot]; memset(e,0,sizeof(*e)); strcpy(e->local,local); e->state=1;
    kv_msg_journal_seal(j); return free_slot;
}
int kv_msg_incoming(kv_msg_journal_t *j,const char *remote,const char *sha,uint32_t bytes)
{
    if (!kv_msg_hex(remote,32)||!kv_msg_hex(sha,64)||bytes<46||bytes>160044||(bytes&1)) return -1;
    int slot=-1;
    for (size_t i=0;i<KV_MSG_RECEIPTS;++i) {
        kv_msg_in_t *e=&j->in[i];
        if (e->state && !strcmp(e->remote,remote)) return e->bytes==bytes && !strcmp(e->sha,sha)?(int)i:-1;
        if (slot<0 && e->state==0) slot=(int)i; /* retain direction for committed local files */
    }
    if (slot<0) return -1;
    kv_msg_in_t *e=&j->in[slot]; memset(e,0,sizeof(*e)); strcpy(e->remote,remote); strcpy(e->sha,sha); e->bytes=bytes; e->state=1;
    kv_msg_journal_seal(j); return slot;
}
uint32_t kv_msg_backoff(unsigned failures) { if (failures>6) failures=6; return failures?((1u<<(failures-1))*2000u):1000u; }

static void new_seal(kv_msg_new_recordings_t *q)
{
    q->crc=kv_crc32(0xffffffffu,q,offsetof(kv_msg_new_recordings_t,crc))^0xffffffffu;
}
void kv_msg_new_init(kv_msg_new_recordings_t *q)
{
    memset(q,0,sizeof(*q)); q->version=1; new_seal(q);
}
bool kv_msg_new_valid(const kv_msg_new_recordings_t *q)
{
    if (!q || q->version!=1 || q->count>KV_MSG_NEW_RECORDINGS || q->reserved[0] || q->reserved[1] ||
        q->crc!=(kv_crc32(0xffffffffu,q,offsetof(kv_msg_new_recordings_t,crc))^0xffffffffu)) return false;
    for (size_t i=0;i<KV_MSG_NEW_RECORDINGS;++i) {
        if (q->ids[i][29]) return false;
        if (i<q->count) {
            if (!kv_msg_local(q->ids[i])) return false;
            for (size_t k=i+1;k<q->count;++k) if (!strcmp(q->ids[i],q->ids[k])) return false;
        } else for (size_t k=0;k<sizeof(q->ids[i]);++k) if (q->ids[i][k]) return false;
    }
    return true;
}
bool kv_msg_new_add(kv_msg_new_recordings_t *q,const char *id)
{
    if (!kv_msg_new_valid(q) || !kv_msg_local(id)) return false;
    for (size_t i=0;i<q->count;++i) if (!strcmp(q->ids[i],id)) return true;
    if (q->count==KV_MSG_NEW_RECORDINGS) return false;
    strcpy(q->ids[q->count++],id); new_seal(q); return true;
}
bool kv_msg_new_done(kv_msg_new_recordings_t *q,const char *id)
{
    if (!kv_msg_new_valid(q) || !kv_msg_local(id)) return false;
    for (size_t i=0;i<q->count;++i) if (!strcmp(q->ids[i],id)) {
        memmove(q->ids[i],q->ids[i+1],(q->count-i-1)*sizeof(q->ids[i]));
        memset(q->ids[--q->count],0,sizeof(q->ids[0])); new_seal(q); return true;
    }
    return true; /* ACK replay after reset is harmless. */
}
