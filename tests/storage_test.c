/* Production manager/WAV/CLI on the installed LittleFS core and a NOR simulator.
 * Failure injection interrupts every program/erase/sync operation of a save.
 */
#include "kv_message_manager.h"
#include "kv_storage_commands.h"
#include "kv_audio_pcm.h"
#include "lfs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define FLASH_BYTES 0xf0000u
#define CACHE 512
#define FILES 8
static unsigned char flash[FLASH_BYTES],snapshot[FLASH_BYTES];
static int16_t pcm[80000],loaded[80000];
static const uint8_t device[6]={2,0,0,0,0,1};
static lfs_t lfs;
static struct lfs_config cfg;
static uint8_t read_cache[CACHE],prog_cache[CACHE],lookahead[128];
static lfs_file_t files[FILES];
static struct lfs_file_config file_cfg[FILES];
static uint8_t file_cache[FILES][CACHE];
static bool opened[FILES],failed,torn;
static unsigned operations,cut;
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); assert(x); } } while (0)
static int mutation(void)
{
    if (failed) return LFS_ERR_IO;
    ++operations;
    if (cut && operations==cut) { failed=true; return LFS_ERR_IO; }
    return 0;
}
static int bd_read(const struct lfs_config *c,lfs_block_t b,lfs_off_t off,void *p,lfs_size_t n)
{
    (void)c; if (failed || b>=240 || off+n>4096) return LFS_ERR_IO;
    memcpy(p,flash+b*4096+off,n); return 0;
}
static int bd_prog(const struct lfs_config *c,lfs_block_t b,lfs_off_t off,const void *p,lfs_size_t n)
{
    (void)c; if (failed || b>=240 || off+n>4096) return LFS_ERR_IO;
    int fault=mutation();
    if (fault && !torn) return LFS_ERR_IO;
    if (fault) n/=2; /* power loss half-way through NOR programming */
    const uint8_t *src=p;
    for (unsigned i=0;i<n;++i) { CHECK((flash[b*4096+off+i]&src[i])==src[i]); flash[b*4096+off+i]&=src[i]; }
    return fault;
}
static int bd_erase(const struct lfs_config *c,lfs_block_t b)
{
    (void)c; if (failed || b>=240) return LFS_ERR_IO;
    int fault=mutation();
    if (fault && !torn) return LFS_ERR_IO;
    memset(flash+b*4096,255,fault?2048:4096); return fault;
}
static int bd_sync(const struct lfs_config *c) { (void)c; return mutation(); }
static int fs_open(void *ctx,const char *name,bool write)
{
    (void)ctx;
    for (int i=0;i<FILES;++i) if (!opened[i]) {
        memset(&files[i],0,sizeof(files[i]));
        file_cfg[i]=(struct lfs_file_config){.buffer=file_cache[i]};
        int rc=lfs_file_opencfg(&lfs,&files[i],name,write?(LFS_O_WRONLY|LFS_O_CREAT|LFS_O_EXCL):LFS_O_RDONLY,&file_cfg[i]);
        if (rc<0) return -1;
        opened[i]=true; return i;
    }
    return -1;
}
static int fs_read(void *c,int f,void *p,size_t n) { (void)c; return (int)lfs_file_read(&lfs,&files[f],p,(lfs_size_t)n); }
static int fs_write(void *c,int f,const void *p,size_t n) { (void)c; return (int)lfs_file_write(&lfs,&files[f],p,(lfs_size_t)n); }
static int fs_seek(void *c,int f,size_t n) { (void)c; return lfs_file_seek(&lfs,&files[f],(lfs_soff_t)n,LFS_SEEK_SET)==(lfs_soff_t)n?0:-1; }
static int fs_sync(void *c,int f) { (void)c; return lfs_file_sync(&lfs,&files[f]); }
static int fs_close(void *c,int f) { (void)c; int r=lfs_file_close(&lfs,&files[f]); opened[f]=false; return r; }
static int fs_replace(void *c,const char *a,const char *b) { (void)c; return lfs_rename(&lfs,a,b); }
static int fs_remove(void *c,const char *a) { (void)c; return lfs_remove(&lfs,a); }
static int fs_stat(void *c,const char *name,size_t *size)
{
    (void)c; struct lfs_info info; int r=lfs_stat(&lfs,name,&info);
    if (r==LFS_ERR_NOENT) return 1;
    if (r<0 || info.type!=LFS_TYPE_REG) return -1;
    *size=info.size; return 0;
}
static int fs_list(void *c,kv_fs_visit_t visitor,void *arg)
{
    (void)c; lfs_dir_t dir; struct lfs_info info; int r=lfs_dir_open(&lfs,&dir,"/");
    if (r<0) return -1;
    while ((r=lfs_dir_read(&lfs,&dir,&info))>0) {
        if (!strcmp(info.name,".") || !strcmp(info.name,"..")) continue;
        if (!visitor(arg,info.name,info.size)) break;
    }
    int closed=lfs_dir_close(&lfs,&dir);
    return r<0 || closed<0?-1:0;
}
static int fs_space(void *c,size_t *total,size_t *used)
{
    (void)c; lfs_ssize_t n=lfs_fs_size(&lfs); if (n<0) return -1;
    *total=FLASH_BYTES; *used=(size_t)n*4096; return 0;
}
static const kv_fs_t fs={.open=fs_open,.read=fs_read,.write=fs_write,.seek=fs_seek,.sync=fs_sync,
    .close=fs_close,.replace=fs_replace,.remove=fs_remove,.stat=fs_stat,.list=fs_list,.space=fs_space};
static void reboot(void)
{
    /* Deliberately discard all volatile state; no clean close/unmount. */
    failed=false; cut=0; operations=0; memset(&lfs,0,sizeof(lfs)); memset(opened,0,sizeof(opened));
    CHECK(lfs_mount(&lfs,&cfg)==0);
}
static void fresh(kv_message_manager_t *m)
{
    failed=false; cut=0; operations=0; memset(flash,255,sizeof(flash));
    memset(&lfs,0,sizeof(lfs)); memset(opened,0,sizeof(opened));
    CHECK(lfs_format(&lfs,&cfg)==0); CHECK(lfs_mount(&lfs,&cfg)==0);
    CHECK(kv_messages_open(m,&fs,device)==KV_STORE_UNINITIALIZED);
    CHECK(kv_messages_initialize_empty(m)==KV_STORE_OK); CHECK(m->limit==5);
}
static void copy_file(const char *from,const char *to)
{
    int a=fs.open(NULL,from,false),b=fs.open(NULL,to,true); CHECK(a>=0 && b>=0);
    uint8_t block[1024]; int n;
    while ((n=fs.read(NULL,a,block,sizeof(block)))>0) CHECK(fs.write(NULL,b,block,(size_t)n)==n);
    CHECK(n==0); CHECK(fs.sync(NULL,b)==0); CHECK(fs.close(NULL,a)==0); CHECK(fs.close(NULL,b)==0);
}
static void corrupt(const char *name,unsigned offset)
{
    lfs_file_t file; uint8_t cache[CACHE]; const struct lfs_file_config f={.buffer=cache};
    CHECK(lfs_file_opencfg(&lfs,&file,name,LFS_O_RDWR,&f)==0);
    uint8_t value; CHECK(lfs_file_seek(&lfs,&file,(lfs_soff_t)offset,LFS_SEEK_SET)==(lfs_soff_t)offset);
    CHECK(lfs_file_read(&lfs,&file,&value,1)==1); value^=0x80;
    CHECK(lfs_file_seek(&lfs,&file,(lfs_soff_t)offset,LFS_SEEK_SET)==(lfs_soff_t)offset);
    CHECK(lfs_file_write(&lfs,&file,&value,1)==1); CHECK(lfs_file_close(&lfs,&file)==0);
}
static void basic(void)
{
    kv_message_manager_t m; fresh(&m); char id[30],second[30],name[40]; size_t samples;
    CHECK(kv_messages_save(&m,pcm,80000,id)==KV_STORE_OK);
    CHECK(m.count==1 && m.messages[0].bytes==160080 && m.messages[0].samples==80000);
    CHECK(kv_messages_load(&m,id,loaded,80000,&samples)==KV_STORE_OK && samples==80000);
    CHECK(memcmp(pcm,loaded,sizeof(pcm))==0);
    CHECK(kv_messages_load(&m,id,loaded,79999,&samples)==KV_STORE_INVALID);
    uint8_t wav[160080]; size_t got;
    CHECK(kv_messages_read_wav(&m,id,0,wav,sizeof(wav),&got)==KV_STORE_OK && got==sizeof(wav));
    kv_pcm_view_t view; CHECK(kv_pcm_wav_parse(wav,got,&view) && view.frames==80000 && view.sample_rate==16000);
    FILE *out=fopen("tests/build/stored_message.wav","wb"); CHECK(out!=NULL);
    CHECK(fwrite(wav,1,got,out)==got); CHECK(fclose(out)==0);
    reboot(); CHECK(kv_messages_open(&m,&fs,device)==KV_STORE_OK);
    CHECK(kv_messages_load(&m,id,loaded,80000,&samples)==KV_STORE_OK && !memcmp(pcm,loaded,sizeof(pcm)));
    CHECK(kv_messages_save(&m,pcm,1,second)==KV_STORE_OK);
    CHECK(strcmp(kv_messages_latest(&m)->id,second)==0);
    CHECK(kv_messages_select(&m,id)==KV_STORE_OK && !strcmp(m.selected,id));
    CHECK(!strcmp(kv_messages_latest(&m)->id,second));
    CHECK(kv_messages_delete(&m,second)==KV_STORE_OK);
    reboot(); CHECK(kv_messages_open(&m,&fs,device)==KV_STORE_OK);
    CHECK(kv_messages_save(&m,pcm,80,second)==KV_STORE_OK && m.sequence==3);
    CHECK(kv_messages_save(&m,pcm,0,second)==KV_STORE_INVALID);
    CHECK(kv_messages_save(&m,pcm,80001,second)==KV_STORE_INVALID);
    pcm[0]=16385; CHECK(kv_messages_save(&m,pcm,80,second)==KV_STORE_INVALID); pcm[0]=0;
    snprintf(name,sizeof(name),"%s.wav",id); corrupt(name,44+6);
    CHECK(kv_messages_scan(&m)==KV_STORE_OK && kv_messages_find(&m,id)->status==KV_MESSAGE_CORRUPT);
    CHECK(kv_messages_load(&m,id,loaded,80000,&samples)==KV_STORE_CORRUPT);
    CHECK(kv_messages_delete(&m,id)==KV_STORE_OK);
    puts("PASS WAV round-trip/CRC/reboot/export/select/delete/monotonic IDs/PCM limits");
}
static void capacity_and_corruption(void)
{
    kv_message_manager_t m; fresh(&m); char ids[5][30],part[40],wav[40];
    for (unsigned i=0;i<5;++i) CHECK(kv_messages_save(&m,pcm,80000,ids[i])==KV_STORE_OK);
    CHECK(!kv_messages_can_save(&m,80000)); char ignored[30];
    CHECK(kv_messages_save(&m,pcm,80,ignored)==KV_STORE_FULL && m.count==5);
    CHECK(kv_messages_delete(&m,ids[4])==KV_STORE_OK);
    CHECK(kv_messages_save(&m,pcm,80000,ignored)==KV_STORE_OK && m.sequence==6);
    fresh(&m); CHECK(kv_messages_save(&m,pcm,16000,ids[0])==KV_STORE_OK);
    snprintf(wav,sizeof(wav),"%s.wav",ids[0]); snprintf(part,sizeof(part),"%s.part",ids[0]); copy_file(wav,part);
    CHECK(kv_messages_scan(&m)==KV_STORE_OK && m.messages[0].status==KV_MESSAGE_DUPLICATE);
    CHECK(kv_messages_delete(&m,ids[0])==KV_STORE_OK && m.count==0);
    char pending[30]; kv_message_id(pending,device,2); snprintf(part,sizeof(part),"%s.part",pending);
    int fd=fs.open(NULL,part,true); CHECK(fd>=0); CHECK(fs.write(NULL,fd,"bad",3)==3); CHECK(fs.close(NULL,fd)==0);
    CHECK(kv_messages_scan(&m)==KV_STORE_OK && m.messages[0].status==KV_MESSAGE_INCOMPLETE && !m.initialized);
    CHECK(kv_messages_latest(&m)==NULL);
    fresh(&m); CHECK(kv_messages_save(&m,pcm,16000,ids[0])==KV_STORE_OK);
    snprintf(wav,sizeof(wav),"%s.wav",ids[0]); corrupt(wav,24); /* rate/header corruption */
    CHECK(kv_messages_scan(&m)==KV_STORE_OK && m.messages[0].status==KV_MESSAGE_CORRUPT);
    fresh(&m); int unknown=fs.open(NULL,"foreign",true); CHECK(unknown>=0 && fs.close(NULL,unknown)==0);
    CHECK(kv_messages_scan(&m)==KV_STORE_OK && m.unknown_files && !kv_messages_can_save(&m,1));
    CHECK(kv_messages_initialize_empty(&m)==KV_STORE_INVALID);
    puts("PASS five full messages/no eviction/corrupt header/duplicate/incomplete/unknown data protection");
}
static void power_cuts(void)
{
    kv_message_manager_t m; fresh(&m); char old[30],id[30]; size_t samples;
    CHECK(kv_messages_save(&m,pcm,80000,old)==KV_STORE_OK);
    memcpy(snapshot,flash,sizeof(flash));
    reboot(); CHECK(kv_messages_open(&m,&fs,device)==KV_STORE_OK);
    operations=0; CHECK(kv_messages_save(&m,pcm,80000,id)==KV_STORE_OK); unsigned total=operations;
    for (unsigned tear=0;tear<2;++tear) for (unsigned point=1;point<=total;++point) {
        torn=tear!=0;
        memcpy(flash,snapshot,sizeof(flash)); reboot(); CHECK(kv_messages_open(&m,&fs,device)==KV_STORE_OK);
        operations=0; cut=point; (void)kv_messages_save(&m,pcm,80000,id);
        reboot(); CHECK(kv_messages_open(&m,&fs,device)==KV_STORE_OK);
        CHECK(kv_messages_load(&m,old,loaded,80000,&samples)==KV_STORE_OK && samples==80000);
        CHECK(!memcmp(pcm,loaded,sizeof(pcm)));
        CHECK(m.count>=1 && m.count<=2 && m.initialized);
        for (size_t i=0;i<m.count;++i) if (m.messages[i].status==KV_MESSAGE_VALID)
            CHECK(kv_messages_load(&m,m.messages[i].id,loaded,80000,&samples)==KV_STORE_OK);
        uint64_t before=m.sequence;
        CHECK(kv_messages_save(&m,pcm,80,id)==KV_STORE_OK && m.sequence>before);
    }
    torn=false;
    printf("PASS power loss at EVERY %u program/erase/sync boundary + torn program/erase (%u cases); old message preserved, no ID reuse\n",total,total*2);
    /* First-ever initialization: no messages exist yet. Any partial counter
     * remains quarantined; no autoformat or unknown-file deletion is allowed. */
    memset(flash,255,sizeof(flash)); memset(&lfs,0,sizeof(lfs)); failed=false; cut=0;
    CHECK(lfs_format(&lfs,&cfg)==0); reboot(); memcpy(snapshot,flash,sizeof(flash));
    CHECK(kv_messages_open(&m,&fs,device)==KV_STORE_UNINITIALIZED); operations=0;
    CHECK(kv_messages_initialize_empty(&m)==KV_STORE_OK); total=operations;
    for (unsigned point=1;point<=total;++point) {
        memcpy(flash,snapshot,sizeof(flash)); reboot(); CHECK(kv_messages_open(&m,&fs,device)==KV_STORE_UNINITIALIZED);
        operations=0; cut=point; (void)kv_messages_initialize_empty(&m); reboot();
        kv_store_result_t rc=kv_messages_open(&m,&fs,device);
        CHECK(rc==KV_STORE_OK || rc==KV_STORE_UNINITIALIZED);
        CHECK(m.count==0);
    }
    printf("PASS first initialization cuts at %u boundaries; recover committed counter or fail closed\n",total);
}
static void commands(void)
{
    kv_storage_command_t c; kv_storage_confirmation_t pending;
    const char *del[]={"delete","020000000001-0000000000000001"};
    CHECK(kv_storage_command_parse(2,del,&c) && c.kind==KV_CMD_DELETE);
    kv_storage_confirmation_set(&pending,KV_CMD_CONFIRM_DELETE,c.id,0x1234abcd,0);
    const char *confirm[]={"confirm","delete",del[1],"1234abcd"};
    CHECK(kv_storage_command_parse(4,confirm,&c));
    c.token++; CHECK(!kv_storage_confirmation_take(&pending,&c,1)); c.token--;
    CHECK(kv_storage_confirmation_take(&pending,&c,2)); CHECK(!kv_storage_confirmation_take(&pending,&c,3));
    kv_storage_confirmation_set(&pending,KV_CMD_CONFIRM_DELETE,c.id,c.token,0);
    CHECK(!kv_storage_confirmation_take(&pending,&c,30000000));
    const char *bad[]={"delete","../../sequence"}; CHECK(!kv_storage_command_parse(2,bad,&c));
    const char *init[]={"confirm","init","1234abcd"}; CHECK(kv_storage_command_parse(3,init,&c));
    kv_storage_confirmation_set(&pending,KV_CMD_CONFIRM_INIT,NULL,c.token,0);
    CHECK(kv_storage_confirmation_take(&pending,&c,10));
    const char *invalid[]={"play",del[1],"extra"}; CHECK(!kv_storage_command_parse(3,invalid,&c));
    puts("PASS serial parse/path rejection/delete token/expiry/single use/init confirmation");
}
int main(void)
{
    cfg=(struct lfs_config){.read=bd_read,.prog=bd_prog,.erase=bd_erase,.sync=bd_sync,
        .read_size=128,.prog_size=128,.block_size=4096,.block_count=240,.block_cycles=512,
        .cache_size=CACHE,.lookahead_size=sizeof(lookahead),.read_buffer=read_cache,.prog_buffer=prog_cache,.lookahead_buffer=lookahead};
    for (unsigned i=0;i<80000;++i) pcm[i]=(int16_t)((int)(i%32769)-16384);
    pcm[0]=0; CHECK((kv_crc32(0xffffffffu,"123456789",9)^0xffffffffu)==0xcbf43926);
    basic(); capacity_and_corruption(); power_cuts(); commands();
    printf("STORAGE PASS: %u checks; actual LittleFS %x, flash=%u\n",checks,LFS_VERSION,FLASH_BYTES);
    return 0;
}
