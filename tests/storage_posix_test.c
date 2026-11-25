#include "kv_message_manager.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static kv_fs_t real;
static int budget=-1;
static int short_read(void *ctx,int f,void *p,size_t n)
{
    return real.read(ctx,f,p,n>17?17:n);
}
static int short_write(void *ctx,int f,const void *p,size_t n)
{
    if (budget==0) return 0; /* full media/short transfer must never spin */
    if (budget>0) --budget;
    return real.write(ctx,f,p,n>17?17:n);
}
static int broken_sync(void *ctx,int f) { (void)ctx; (void)f; return -1; }
static int broken_replace(void *ctx,const char *a,const char *b) { (void)ctx; (void)a; (void)b; return -1; }
static int broken_read(void *ctx,int f,void *p,size_t n) { (void)ctx; (void)f; (void)p; (void)n; return -1; }
static int space(void *ctx,size_t *total,size_t *used)
{
    (void)ctx; *total=983040; *used=32768; return 0;
}
int main(int argc,char **argv)
{
    assert(argc==2);
    kv_fs_posix_t context; kv_fs_t fs;
    assert(kv_fs_posix(&real,&context,argv[1],space,NULL)); fs=real;
    fs.read=short_read; fs.write=short_write;
    kv_message_manager_t m; const uint8_t device[6]={2,1,2,3,4,5};
    int16_t pcm[160],loaded[160];
    for (unsigned i=0;i<160;++i) pcm[i]=(int16_t)((int)i*100-8000);
    assert(kv_messages_open(&m,&fs,device)==KV_STORE_UNINITIALIZED);
    assert(kv_messages_initialize_empty(&m)==KV_STORE_OK);
    char id[30],saved[30]; size_t samples;
    assert(kv_messages_save(&m,pcm,160,saved)==KV_STORE_OK);
    assert(kv_messages_load(&m,saved,loaded,160,&samples)==KV_STORE_OK);
    assert(samples==160 && !memcmp(pcm,loaded,sizeof(pcm)));
    assert(kv_messages_open(&m,&fs,device)==KV_STORE_OK); /* re-open real files */
    fs.sync=broken_sync;
    assert(kv_messages_save(&m,pcm,160,id)==KV_STORE_IO && !id[0]);
    fs.sync=real.sync; assert(kv_messages_open(&m,&fs,device)==KV_STORE_OK);
    fs.replace=broken_replace;
    assert(kv_messages_save(&m,pcm,160,id)==KV_STORE_IO && !id[0]);
    fs.replace=real.replace; assert(kv_messages_open(&m,&fs,device)==KV_STORE_OK);
    budget=3; /* counter requires 2 short writes, then partial WAV */
    assert(kv_messages_save(&m,pcm,160,id)==KV_STORE_IO && !id[0]);
    budget=-1; assert(kv_messages_open(&m,&fs,device)==KV_STORE_OK);
    assert(kv_messages_latest(&m)!=NULL && !strcmp(kv_messages_latest(&m)->id,saved));
    assert(kv_messages_load(&m,saved,loaded,160,&samples)==KV_STORE_OK);
    fs.read=broken_read;
    assert(kv_messages_load(&m,saved,loaded,160,&samples)!=KV_STORE_OK && samples==0);
    fs.read=short_read;
    assert(real.open(real.ctx,"../escape",true)<0);
    assert(real.open(real.ctx,"sequence/other",true)<0);
    assert(real.open(real.ctx,"sequence",true)<0); /* exclusive creation */
    puts("PASS production POSIX backend: real files, partial transfers, zero writes, read/sync/rename failures, restart, path protection");
    return 0;
}
