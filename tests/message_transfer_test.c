/* Reuse the real LittleFS/NOR failure-injection backend, not a second manager. */
#define main storage_baseline_main
#include "storage_test.c"
#undef main
#include "kv_msg_journal.h"

static kv_store_result_t import_all(kv_message_manager_t *m,kv_import_t *in,const char *id,size_t n)
{
    kv_store_result_t rc=kv_messages_import_begin(m,in,id,n,true);
    uint8_t block[1024];
    for (size_t at=0;rc==KV_STORE_OK && at<n;) {
        size_t frames=n-at; if (frames>512) frames=512;
        for(size_t i=0;i<frames;++i) { uint16_t v=(uint16_t)pcm[at+i]; block[2*i]=(uint8_t)v; block[2*i+1]=(uint8_t)(v>>8); }
        rc=kv_messages_import_write(m,in,block,frames*2); at+=frames;
    }
    if (rc==KV_STORE_OK) rc=kv_messages_import_commit(m,in);
    return rc;
}
static void streaming(void)
{
    kv_message_manager_t m; fresh(&m); char original[30],incoming[30]; size_t samples,bytes,got;
    CHECK(kv_messages_save(&m,pcm,80000,original)==KV_STORE_OK);
    CHECK(kv_messages_export_info(&m,original,&bytes)==KV_STORE_OK && bytes==160044);
    uint8_t wire[160044];
    for(size_t at=0;at<bytes;) {
        size_t n=bytes-at; if(n>1024)n=1024;
        CHECK(kv_messages_export_chunk(&m,original,at,wire+at,n,&got)==KV_STORE_OK && got==n); at+=n;
    }
    kv_pcm_view_t view; CHECK(kv_pcm_wav_parse(wire,bytes,&view) && view.frames==80000);
    CHECK(kv_messages_import_reserve(&m,80000,incoming)==KV_STORE_OK && m.count==1);
    kv_import_t in={0}; CHECK(import_all(&m,&in,incoming,80000)==KV_STORE_OK);
    CHECK(kv_messages_import_abort(&m,&in)==KV_STORE_OK); /* must not erase committed file */
    CHECK(kv_messages_scan(&m)==KV_STORE_OK && m.count==2);
    CHECK(kv_messages_load(&m,incoming,loaded,80000,&samples)==KV_STORE_OK && samples==80000 && !memcmp(pcm,loaded,sizeof(pcm)));
    CHECK(kv_messages_import_begin(&m,&in,incoming,80000,true)==KV_STORE_CONFLICT);
    CHECK(kv_messages_import_reserve(&m,80001,incoming)==KV_STORE_FULL);
    CHECK(kv_messages_import_reserve(&m,80,incoming)==KV_STORE_OK);
    CHECK(kv_messages_import_begin(&m,&in,incoming,80,true)==KV_STORE_OK);
    uint8_t rail[2]={255,127}; CHECK(kv_messages_import_write(&m,&in,rail,2)==KV_STORE_INVALID);
    CHECK(kv_messages_import_write(&m,&in,wire,1)==KV_STORE_INVALID);
    CHECK(kv_messages_import_write(&m,&in,wire,1025)==KV_STORE_INVALID);
    CHECK(kv_messages_import_commit(&m,&in)==KV_STORE_INVALID);
    CHECK(kv_messages_import_abort(&m,&in)==KV_STORE_OK);
    CHECK(kv_messages_scan(&m)==KV_STORE_OK && m.count==2);
    for(unsigned i=0;i<3;++i) { CHECK(kv_messages_import_reserve(&m,80000,incoming)==KV_STORE_OK); CHECK(import_all(&m,&in,incoming,80000)==KV_STORE_OK); }
    CHECK(m.count==5 && kv_messages_import_reserve(&m,1,incoming)==KV_STORE_FULL);
    puts("PASS streaming canonical WAV, full5s, PCM limits, no eviction, reserve gaps, duplicate commit and original metadata preserved");
}
static void incoming_power_cuts(void)
{
    kv_message_manager_t m; fresh(&m); char original[30],reserved[30]; size_t n;
    CHECK(kv_messages_save(&m,pcm,16000,original)==KV_STORE_OK);
    CHECK(kv_messages_import_reserve(&m,16000,reserved)==KV_STORE_OK);
    memcpy(snapshot,flash,sizeof(flash)); kv_import_t in={0}; operations=0;
    CHECK(import_all(&m,&in,reserved,16000)==KV_STORE_OK); unsigned boundaries=operations;
    for(unsigned tear=0;tear<2;++tear) for(unsigned point=1;point<=boundaries;++point) {
        memcpy(flash,snapshot,sizeof(flash)); reboot(); CHECK(kv_messages_open(&m,&fs,device)==KV_STORE_OK);
        memset(&in,0,sizeof(in)); torn=tear!=0; operations=0; cut=point;
        (void)import_all(&m,&in,reserved,16000);
        reboot(); CHECK(kv_messages_open(&m,&fs,device)==KV_STORE_OK);
        CHECK(kv_messages_load(&m,original,loaded,80000,&n)==KV_STORE_OK && n==16000 && !memcmp(pcm,loaded,n*2));
        const kv_message_info_t *entry=kv_messages_find(&m,reserved);
        memset(&in,0,sizeof(in));
        if (!entry || entry->status!=KV_MESSAGE_VALID) CHECK(import_all(&m,&in,reserved,16000)==KV_STORE_OK);
        CHECK(kv_messages_load(&m,reserved,loaded,80000,&n)==KV_STORE_OK && n==16000 && !memcmp(pcm,loaded,n*2));
        CHECK(m.count==2 && m.initialized);
    }
    torn=false;
    printf("PASS incoming interruption/reboot/resume at every %u write/sync/rename boundary plus torn writes (%u cases); no duplicates or previous-message loss\n",boundaries,boundaries*2);
}
static void journal(void)
{
    kv_msg_journal_t j; kv_msg_journal_init(&j); CHECK(kv_msg_journal_valid(&j));
    char id[30];
    for(unsigned i=0;i<10;++i) { kv_message_id(id,device,i+1); CHECK(kv_msg_enqueue(&j,id)>=0); }
    CHECK(kv_msg_journal_valid(&j)); kv_msg_journal_t copy=j;
    for(size_t i=0;i<sizeof(j);++i) { ((uint8_t *)&copy)[i]^=1; CHECK(!kv_msg_journal_valid(&copy)); copy=j; }
    kv_message_id(id,device,11); CHECK(kv_msg_enqueue(&j,id)<0);
    j.out[0].state=2; CHECK(kv_msg_enqueue(&j,id)==0 && kv_msg_journal_valid(&j));
    CHECK(kv_msg_enqueue(&j,id)==0); CHECK(kv_msg_enqueue(&j,"../../sequence")<0);
    int slot=kv_msg_incoming(&j,"12345678901234567890123456789012","0123456789012345678901234567890123456789012345678901234567890123",160044);
    CHECK(slot>=0 && kv_msg_journal_valid(&j)); strcpy(j.in[slot].local,id); j.in[slot].state=2; kv_msg_journal_seal(&j);
    CHECK(kv_msg_journal_valid(&j)); copy=j; CHECK(copy.in[slot].state==2); /* ACK pending survives reboot */
    CHECK(kv_msg_incoming(&j,j.in[slot].remote,j.in[slot].sha,160044)==slot);
    CHECK(kv_msg_incoming(&j,j.in[slot].remote,j.in[slot].sha,46)<0);
    j.out[0].state=8; kv_msg_journal_seal(&j); CHECK(!kv_msg_journal_valid(&j));
    for(unsigned i=0;i<100000;++i) CHECK(kv_msg_backoff(i)>=1000 && kv_msg_backoff(i)<=64000);
    printf("PASS persistent journal CRC every byte, queue limits, duplicates/conflicts, offline restart, ACK retention and bounded retries; journal=%u bytes\n",(unsigned)sizeof(j));
}
int main(void)
{
    cfg=(struct lfs_config){.read=bd_read,.prog=bd_prog,.erase=bd_erase,.sync=bd_sync,
        .read_size=128,.prog_size=128,.block_size=4096,.block_count=240,.block_cycles=512,
        .cache_size=CACHE,.lookahead_size=sizeof(lookahead),.read_buffer=read_cache,.prog_buffer=prog_cache,.lookahead_buffer=lookahead};
    for(unsigned i=0;i<80000;++i) pcm[i]=(int16_t)((int)(i%16000)-8000);
    streaming(); incoming_power_cuts(); journal();
    printf("VOICE TRANSFER PASS checks=%u\n",checks); return 0;
}
