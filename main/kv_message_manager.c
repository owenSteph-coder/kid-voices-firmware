#include "kv_message_manager.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static int hex(char c) { return c>='0'&&c<='9'?c-'0':(c>='a'&&c<='f'?c-'a'+10:-1); }
bool kv_message_id_parse(const char *id,uint8_t device[6],uint64_t *seq)
{
    if (!id || strlen(id)!=KV_MESSAGE_ID_LENGTH || id[12]!='-') return false;
    for (unsigned i=0;i<6;++i) { int a=hex(id[2*i]),b=hex(id[2*i+1]); if (a<0 || b<0) return false; device[i]=(uint8_t)(a*16+b); }
    *seq=0;
    for (unsigned i=13;i<29;++i) { int digit=hex(id[i]); if (digit<0) return false; *seq=(*seq<<4)|(unsigned)digit; }
    return *seq!=0;
}
void kv_message_id(char id[30],const uint8_t d[6],uint64_t seq)
{
    snprintf(id,30,"%02x%02x%02x%02x%02x%02x-%016" PRIx64,d[0],d[1],d[2],d[3],d[4],d[5],seq);
}
static void filename(char out[40],const char *id,bool part) { snprintf(out,40,"%s.%s",id,part?"part":"wav"); }
static bool transfer(const kv_fs_t *fs,int fd,void *data,size_t bytes,bool write)
{
    uint8_t *p=data;
    while (bytes) {
        int n=write?fs->write(fs->ctx,fd,p,bytes):fs->read(fs->ctx,fd,p,bytes);
        if (n<=0 || (size_t)n>bytes) return false;
        p+=n; bytes-=(size_t)n;
    }
    return true;
}
typedef struct { const kv_fs_t *fs; int fd; } reader_t;
static bool read_at(void *ctx,size_t offset,void *data,size_t bytes)
{
    reader_t *r=ctx;
    return r->fs->seek(r->fs->ctx,r->fd,offset)==0 && transfer(r->fs,r->fd,data,bytes,false);
}
static kv_store_result_t validate(kv_message_manager_t *m,const char *name,const char *id,
    size_t bytes,int16_t *pcm,size_t capacity,size_t *samples)
{
    if (bytes<KV_WAV_OVERHEAD+2 || bytes>KV_MESSAGE_MAX_SAMPLES*2+KV_WAV_OVERHEAD) return KV_STORE_CORRUPT;
    const kv_fs_t *fs=m->fs;
    int fd=fs->open(fs->ctx,name,false); if (fd<0) return KV_STORE_IO;
    reader_t reader={fs,fd};
    kv_wav_info_t info;
    kv_store_result_t result=KV_STORE_CORRUPT;
    uint8_t header[44],expected[44],footer[36],d[6],id_device[6],block[1024];
    uint64_t seq=0,id_seq=0;
    uint32_t pcm_bytes=0,expected_crc=0;
    if (!kv_wav_scan(read_at,&reader,bytes,&info) || info.riff_bytes!=bytes || info.sample_rate!=16000 ||
        info.data_offset!=44 || info.data_bytes>160000 || info.metadata_offset!=44+info.data_bytes+8 ||
        info.metadata_bytes!=28 || bytes!=info.data_bytes+KV_WAV_OVERHEAD) goto done;
    size_t n=info.data_bytes/2;
    kv_wav_header(expected,(uint32_t)n);
    if (!read_at(&reader,0,header,44) || memcmp(header,expected,44) ||
        !read_at(&reader,44+info.data_bytes,footer,36) ||
        !kv_wav_footer_read(footer,d,&seq,&pcm_bytes,&expected_crc) ||
        !kv_message_id_parse(id,id_device,&id_seq) || seq!=id_seq || memcmp(d,id_device,6) ||
        pcm_bytes!=info.data_bytes) goto done;
    if (pcm && capacity<n) { result=KV_STORE_INVALID; goto done; }
    if (fs->seek(fs->ctx,fd,0)!=0) { result=KV_STORE_IO; goto done; }
    uint32_t crc=0xffffffffu;
    for (size_t left=bytes-4;left;) {
        size_t amount=left<sizeof(block)?left:sizeof(block);
        if (!transfer(fs,fd,block,amount,false)) { result=KV_STORE_IO; goto done; }
        crc=kv_crc32(crc,block,amount); left-=amount;
    }
    if ((crc^0xffffffffu)!=expected_crc) goto done;
    if (fs->seek(fs->ctx,fd,44)!=0) { result=KV_STORE_IO; goto done; }
    for (size_t at=0;at<n;) {
        size_t frames=n-at; if (frames>sizeof(block)/2) frames=sizeof(block)/2;
        if (!transfer(fs,fd,block,frames*2,false)) { result=KV_STORE_IO; goto done; }
        for (size_t i=0;i<frames;++i) {
            int16_t sample=(int16_t)((uint16_t)block[2*i]|((uint16_t)block[2*i+1]<<8));
            if (sample>16384 || sample< -16384) goto done;
            if (pcm) pcm[at+i]=sample;
        }
        at+=frames;
    }
    if (samples) *samples=n;
    result=KV_STORE_OK;
done:
    if (fs->close(fs->ctx,fd)!=0 && result==KV_STORE_OK) result=KV_STORE_IO;
    return result;
}
static kv_store_result_t read_counter(kv_message_manager_t *m,const char *name,uint64_t *seq)
{
    size_t bytes=0; int exists=m->fs->stat(m->fs->ctx,name,&bytes);
    if (exists==1) return KV_STORE_UNINITIALIZED;
    if (exists<0) return KV_STORE_IO;
    if (bytes!=28) return KV_STORE_CORRUPT;
    uint8_t b[28]; int f=m->fs->open(m->fs->ctx,name,false); if (f<0) return KV_STORE_IO;
    bool ok=transfer(m->fs,f,b,sizeof(b),false);
    if (m->fs->close(m->fs->ctx,f)!=0) ok=false;
    if (!ok) return KV_STORE_IO;
    if (memcmp(b,"KVCNT001",8) || memcmp(b+8,m->device,6) || b[14] || b[15] ||
        kv_wav_u32(b+24)!=(kv_crc32(0xffffffffu,b,24)^0xffffffffu)) return KV_STORE_CORRUPT;
    *seq=kv_wav_u64(b+16); return KV_STORE_OK;
}
static kv_store_result_t write_counter(kv_message_manager_t *m,uint64_t seq)
{
    const kv_fs_t *fs=m->fs; size_t ignored;
    int exists=fs->stat(fs->ctx,"sequence.next",&ignored);
    if (exists<0 || (exists==0 && fs->remove(fs->ctx,"sequence.next")!=0)) return KV_STORE_IO;
    uint8_t b[28]={0}; memcpy(b,"KVCNT001",8); memcpy(b+8,m->device,6); kv_wav_put64(b+16,seq);
    kv_wav_put32(b+24,kv_crc32(0xffffffffu,b,24)^0xffffffffu);
    int f=fs->open(fs->ctx,"sequence.next",true); if (f<0) return KV_STORE_IO;
    bool ok=transfer(fs,f,b,sizeof(b),true) && fs->sync(fs->ctx,f)==0;
    if (fs->close(fs->ctx,f)!=0) ok=false;
    if (!ok || fs->replace(fs->ctx,"sequence.next","sequence")!=0) return KV_STORE_IO;
    m->sequence=seq; return KV_STORE_OK;
}
static bool visit(void *ctx,const char *name,size_t bytes)
{
    kv_message_manager_t *m=ctx;
    if (!strcmp(name,"sequence") || !strcmp(name,"sequence.next")) return true;
    size_t len=strlen(name);
    bool part=len==34 && !strcmp(name+29,".part"),wav=len==33 && !strcmp(name+29,".wav");
    if (!part && !wav) { m->unknown_files=true; return true; }
    char id[30]; memcpy(id,name,29); id[29]=0;
    uint8_t device[6]; uint64_t seq;
    if (!kv_message_id_parse(id,device,&seq) || memcmp(device,m->device,6)) { m->unknown_files=true; return true; }
    kv_message_info_t *entry=NULL;
    for (size_t i=0;i<m->count;++i) if (!strcmp(id,m->messages[i].id)) entry=&m->messages[i];
    if (!entry) {
        if (m->count==KV_MESSAGE_CATALOG) { m->overflow=true; return true; }
        entry=&m->messages[m->count++]; memset(entry,0,sizeof(*entry)); strcpy(entry->id,id); entry->sequence=seq;
    }
    entry->bytes+=bytes;
    if (part) { entry->part=true; entry->status=KV_MESSAGE_INCOMPLETE; }
    if (wav) {
        entry->wav=true;
        kv_store_result_t rc=validate(m,name,id,bytes,NULL,0,&entry->samples);
        entry->status=rc==KV_STORE_OK?KV_MESSAGE_VALID:KV_MESSAGE_CORRUPT;
    }
    if (entry->wav && entry->part) entry->status=KV_MESSAGE_DUPLICATE;
    if (seq>m->sequence) m->initialized=false; /* counter rollback/corruption: fail closed */
    return true;
}
kv_store_result_t kv_messages_scan(kv_message_manager_t *m)
{
    if (!m || !m->fs) return KV_STORE_UNINITIALIZED;
    m->count=0; m->overflow=false; m->unknown_files=false;
    if (m->fs->list(m->fs->ctx,visit,m)!=0 || m->fs->space(m->fs->ctx,&m->total,&m->used)!=0 || m->used>m->total) return KV_STORE_IO;
    size_t slot=((160000+KV_WAV_OVERHEAD+4095)/4096)*4096;
    m->limit=m->total>KV_MESSAGE_RESERVE?(m->total-KV_MESSAGE_RESERVE)/slot:0;
    if (m->limit>KV_MESSAGE_MAX) m->limit=KV_MESSAGE_MAX;
    if (!kv_messages_find(m,m->selected)) {
        const kv_message_info_t *latest=kv_messages_latest(m);
        m->selected[0]=0; if (latest) strcpy(m->selected,latest->id);
    }
    return KV_STORE_OK;
}
kv_store_result_t kv_messages_open(kv_message_manager_t *m,const kv_fs_t *fs,const uint8_t device[6])
{
    if (!m || !fs || !device) return KV_STORE_INVALID;
    memset(m,0,sizeof(*m)); m->fs=fs; memcpy(m->device,device,6);
    kv_store_result_t result=read_counter(m,"sequence",&m->sequence);
    /* First initialization can lose power after syncing sequence.next and before
     * its atomic rename. Recover only our CRC/device-validated counter, never an
     * unknown file or a damaged committed counter. */
    if (result==KV_STORE_UNINITIALIZED) {
        uint64_t next=0;
        if (read_counter(m,"sequence.next",&next)==KV_STORE_OK) {
            if (fs->replace(fs->ctx,"sequence.next","sequence")!=0) return KV_STORE_IO;
            m->sequence=next;
            result=KV_STORE_OK;
        }
    }
    m->initialized=result==KV_STORE_OK;
    if (m->initialized) {
        size_t ignored; int exists=fs->stat(fs->ctx,"sequence.next",&ignored);
        if (exists<0) return KV_STORE_IO;
        if (exists==0) {
            uint64_t next=0;
            if (read_counter(m,"sequence.next",&next)==KV_STORE_OK && next>m->sequence) {
                if (fs->replace(fs->ctx,"sequence.next","sequence")!=0) return KV_STORE_IO;
                m->sequence=next;
            } else if (fs->remove(fs->ctx,"sequence.next")!=0) return KV_STORE_IO;
        }
    }
    kv_store_result_t scan=kv_messages_scan(m);
    if (scan!=KV_STORE_OK) return scan;
    return m->initialized?KV_STORE_OK:(result==KV_STORE_OK?KV_STORE_CORRUPT:result);
}
static bool nonempty(void *ctx,const char *name,size_t bytes) { (void)name; (void)bytes; *(bool *)ctx=true; return false; }
kv_store_result_t kv_messages_initialize_empty(kv_message_manager_t *m)
{
    if (!m || !m->fs || m->initialized) return KV_STORE_INVALID;
    bool any=false;
    if (m->fs->list(m->fs->ctx,nonempty,&any)!=0) return KV_STORE_IO;
    if (any) return KV_STORE_CONFLICT;
    kv_store_result_t rc=write_counter(m,0);
    if (rc!=KV_STORE_OK) return rc;
    m->initialized=true; return kv_messages_scan(m);
}
const kv_message_info_t *kv_messages_find(const kv_message_manager_t *m,const char *id)
{
    if (!m || !id) return NULL;
    for (size_t i=0;i<m->count;++i) if (!strcmp(id,m->messages[i].id)) return &m->messages[i];
    return NULL;
}
const kv_message_info_t *kv_messages_latest(const kv_message_manager_t *m)
{
    const kv_message_info_t *last=NULL;
    for (size_t i=0;i<m->count;++i) if (m->messages[i].status==KV_MESSAGE_VALID && (!last || m->messages[i].sequence>last->sequence)) last=&m->messages[i];
    return last;
}
bool kv_messages_can_save(const kv_message_manager_t *m,size_t samples)
{
    if (!m || !m->initialized || m->overflow || m->unknown_files || !samples || samples>KV_MESSAGE_MAX_SAMPLES || m->count>=m->limit || m->used>m->total) return false;
    size_t need=((samples*2+KV_WAV_OVERHEAD+4095)/4096)*4096+KV_MESSAGE_RESERVE;
    return need<=m->total-m->used;
}
kv_store_result_t kv_messages_save(kv_message_manager_t *m,const int16_t *pcm,size_t samples,char id[30])
{
    if (!m || !pcm || !id || !samples || samples>KV_MESSAGE_MAX_SAMPLES) return KV_STORE_INVALID;
    id[0]=0;
    for (size_t i=0;i<samples;++i) if (pcm[i]>16384 || pcm[i]< -16384) return KV_STORE_INVALID;
    kv_store_result_t rc=kv_messages_scan(m); if (rc!=KV_STORE_OK) return rc;
    if (!m->initialized) return KV_STORE_UNINITIALIZED;
    if (!kv_messages_can_save(m,samples) || m->sequence==UINT64_MAX) return KV_STORE_FULL;
    char reserved[30],part[40],final[40]; kv_message_id(reserved,m->device,m->sequence+1);
    filename(part,reserved,true); filename(final,reserved,false);
    const kv_fs_t *fs=m->fs; size_t ignored;
    if (fs->stat(fs->ctx,part,&ignored)!=1 || fs->stat(fs->ctx,final,&ignored)!=1) return KV_STORE_CONFLICT;
    rc=write_counter(m,m->sequence+1);
    if (rc!=KV_STORE_OK) { m->initialized=false; return rc; }
    int f=fs->open(fs->ctx,part,true); if (f<0) return KV_STORE_IO;
    uint8_t header[44],footer[36],block[1024]; kv_wav_header(header,(uint32_t)samples);
    uint32_t crc=kv_crc32(0xffffffffu,header,sizeof(header));
    bool ok=transfer(fs,f,header,sizeof(header),true);
    for (size_t at=0;ok && at<samples;) {
        size_t n=samples-at; if (n>sizeof(block)/2) n=sizeof(block)/2;
        for (size_t i=0;i<n;++i) { uint16_t sample=(uint16_t)pcm[at+i]; block[2*i]=(uint8_t)sample; block[2*i+1]=(uint8_t)(sample>>8); }
        crc=kv_crc32(crc,block,n*2); ok=transfer(fs,f,block,n*2,true); at+=n;
    }
    kv_wav_footer(footer,m->device,m->sequence,(uint32_t)samples*2,0);
    crc=kv_crc32(crc,footer,32)^0xffffffffu; kv_wav_put32(footer+32,crc);
    if (ok) ok=transfer(fs,f,footer,sizeof(footer),true) && fs->sync(fs->ctx,f)==0;
    if (fs->close(fs->ctx,f)!=0) ok=false;
    if (!ok) return KV_STORE_IO;
    rc=validate(m,part,reserved,samples*2+KV_WAV_OVERHEAD,NULL,0,NULL);
    if (rc!=KV_STORE_OK) return rc;
    if (fs->stat(fs->ctx,final,&ignored)!=1) return KV_STORE_CONFLICT;
    if (fs->replace(fs->ctx,part,final)!=0) return KV_STORE_IO;
    rc=kv_messages_scan(m);
    if (rc==KV_STORE_OK) { strcpy(id,reserved); strcpy(m->selected,reserved); }
    return rc;
}
kv_store_result_t kv_messages_load(kv_message_manager_t *m,const char *id,int16_t *pcm,size_t capacity,size_t *samples)
{
    if (!m || !pcm || !samples) return KV_STORE_INVALID;
    *samples=0;
    const kv_message_info_t *entry=kv_messages_find(m,id);
    if (!entry) return KV_STORE_NOT_FOUND;
    if (entry->status!=KV_MESSAGE_VALID) return KV_STORE_CORRUPT;
    char name[40]; filename(name,id,false); size_t bytes;
    if (m->fs->stat(m->fs->ctx,name,&bytes)!=0) return KV_STORE_IO;
    return validate(m,name,id,bytes,pcm,capacity,samples);
}
kv_store_result_t kv_messages_delete(kv_message_manager_t *m,const char *id)
{
    const kv_message_info_t *entry=kv_messages_find(m,id); if (!entry) return KV_STORE_NOT_FOUND;
    bool wav=entry->wav,part=entry->part; char name[40];
    if (wav) { filename(name,id,false); if (m->fs->remove(m->fs->ctx,name)!=0) return KV_STORE_IO; }
    if (part) { filename(name,id,true); if (m->fs->remove(m->fs->ctx,name)!=0) return KV_STORE_IO; }
    return kv_messages_scan(m);
}
kv_store_result_t kv_messages_select(kv_message_manager_t *m,const char *id)
{
    const kv_message_info_t *entry=kv_messages_find(m,id); if (!entry) return KV_STORE_NOT_FOUND;
    if (entry->status!=KV_MESSAGE_VALID) return KV_STORE_CORRUPT;
    strcpy(m->selected,id); return KV_STORE_OK;
}
kv_store_result_t kv_messages_read_wav(kv_message_manager_t *m,const char *id,size_t offset,void *data,size_t bytes,size_t *got)
{
    if (!data || !got) return KV_STORE_INVALID;
    *got=0; const kv_message_info_t *entry=kv_messages_find(m,id); if (!entry) return KV_STORE_NOT_FOUND;
    if (entry->status!=KV_MESSAGE_VALID || offset>entry->bytes) return KV_STORE_INVALID;
    char name[40]; filename(name,id,false);
    kv_store_result_t result=validate(m,name,id,entry->bytes,NULL,0,NULL); if (result!=KV_STORE_OK) return result;
    if (bytes>entry->bytes-offset) bytes=entry->bytes-offset;
    int f=m->fs->open(m->fs->ctx,name,false); if (f<0) return KV_STORE_IO;
    bool ok=m->fs->seek(m->fs->ctx,f,offset)==0 && transfer(m->fs,f,data,bytes,false);
    if (m->fs->close(m->fs->ctx,f)!=0) ok=false;
    if (!ok) return KV_STORE_IO;
    *got=bytes; return KV_STORE_OK;
}
const char *kv_store_result_name(kv_store_result_t r)
{
    static const char *names[]={"OK","INVALID","IO_ERROR","CORRUPT","FULL","NOT_FOUND","UNINITIALIZED","CONFLICT","BUSY"};
    return (unsigned)r<sizeof(names)/sizeof(names[0])?names[r]:"UNKNOWN";
}

kv_store_result_t kv_messages_export_info(kv_message_manager_t *m,const char *id,size_t *bytes)
{
    if (!m || !bytes) return KV_STORE_INVALID;
    const kv_message_info_t *entry=kv_messages_find(m,id);
    if (!entry) return KV_STORE_NOT_FOUND;
    char name[40]; filename(name,id,false); size_t samples=0;
    kv_store_result_t rc=validate(m,name,id,entry->bytes,NULL,0,&samples);
    if (rc==KV_STORE_OK) *bytes=44+samples*2;
    return rc;
}
kv_store_result_t kv_messages_export_chunk(kv_message_manager_t *m,const char *id,size_t offset,void *data,size_t bytes,size_t *got)
{
    if (!m || !data || !got) return KV_STORE_INVALID;
    *got=0; const kv_message_info_t *entry=kv_messages_find(m,id);
    if (!entry || entry->status!=KV_MESSAGE_VALID) return KV_STORE_NOT_FOUND;
    size_t total=44+entry->samples*2;
    if (offset>total || bytes>1024) return KV_STORE_INVALID;
    if (bytes>total-offset) bytes=total-offset;
    uint8_t *out=data;
    if (offset<44) {
        uint8_t header[44]; kv_wav_header(header,(uint32_t)entry->samples);
        kv_wav_put32(header+4,(uint32_t)(total-8));
        size_t amount=44-offset; if (amount>bytes) amount=bytes;
        memcpy(out,header+offset,amount); *got=amount; offset+=amount; bytes-=amount; out+=amount;
    }
    if (!bytes) return KV_STORE_OK;
    char name[40]; filename(name,id,false); const kv_fs_t *fs=m->fs;
    int f=fs->open(fs->ctx,name,false); if (f<0) return KV_STORE_IO;
    bool ok=fs->seek(fs->ctx,f,offset)==0 && transfer(fs,f,out,bytes,false);
    if (fs->close(fs->ctx,f)!=0) ok=false;
    if (ok) *got+=bytes;
    return ok?KV_STORE_OK:KV_STORE_IO;
}
kv_store_result_t kv_messages_import_reserve(kv_message_manager_t *m,size_t samples,char id[30])
{
    if (!m || !id) return KV_STORE_INVALID;
    kv_store_result_t rc=kv_messages_scan(m); if (rc!=KV_STORE_OK) return rc;
    if (!kv_messages_can_save(m,samples) || m->sequence==UINT64_MAX) return KV_STORE_FULL;
    rc=write_counter(m,m->sequence+1);
    if (rc!=KV_STORE_OK) { m->initialized=false; return rc; }
    kv_message_id(id,m->device,m->sequence);
    return KV_STORE_OK;
}
kv_store_result_t kv_messages_import_abort(kv_message_manager_t *m,kv_import_t *in)
{
    if (!m || !in) return KV_STORE_INVALID;
    bool ok=true;
    if (in->active && m->fs->close(m->fs->ctx,in->fd)!=0) ok=false;
    in->active=false;
    /* Only the current transaction's staging name; final file is NEVER removed. */
    if (in->id[0]) {
        char part[40]; filename(part,in->id,true); size_t ignored;
        int exists=m->fs->stat(m->fs->ctx,part,&ignored);
        if (exists<0 || (exists==0 && m->fs->remove(m->fs->ctx,part)!=0)) ok=false;
    }
    memset(in,0,sizeof(*in));
    return ok?KV_STORE_OK:KV_STORE_IO;
}
kv_store_result_t kv_messages_import_begin(kv_message_manager_t *m,kv_import_t *in,const char *id,size_t samples,bool resume_owned)
{
    if (!m || !in || in->active || !samples || samples>KV_MESSAGE_MAX_SAMPLES) return KV_STORE_INVALID;
    uint8_t device[6]; uint64_t seq;
    if (!kv_message_id_parse(id,device,&seq) || memcmp(device,m->device,6) || seq>m->sequence) return KV_STORE_INVALID;
    char part[40],final[40]; filename(part,id,true); filename(final,id,false); size_t ignored;
    const kv_fs_t *fs=m->fs;
    if (fs->stat(fs->ctx,final,&ignored)!=1) return KV_STORE_CONFLICT;
    int exists=fs->stat(fs->ctx,part,&ignored);
    if (exists<0) return KV_STORE_IO;
    if (exists==0 && (!resume_owned || fs->remove(fs->ctx,part)!=0)) return KV_STORE_CONFLICT;
    kv_store_result_t rc=kv_messages_scan(m); if (rc!=KV_STORE_OK) return rc;
    if (!kv_messages_can_save(m,samples)) return KV_STORE_FULL;
    memset(in,0,sizeof(*in)); strcpy(in->id,id); in->samples=samples;
    in->fd=fs->open(fs->ctx,part,true); if (in->fd<0) return KV_STORE_IO;
    in->active=true;
    uint8_t h[44]; kv_wav_header(h,(uint32_t)samples);
    in->crc=kv_crc32(0xffffffffu,h,44);
    return transfer(fs,in->fd,h,44,true)?KV_STORE_OK:KV_STORE_IO;
}
kv_store_result_t kv_messages_import_write(kv_message_manager_t *m,kv_import_t *in,const void *pcm,size_t bytes)
{
    if (!m || !in || !in->active || !pcm || !bytes || bytes>1024 || (bytes&1) || bytes>in->samples*2-in->written) return KV_STORE_INVALID;
    const uint8_t *p=pcm;
    for (size_t i=0;i<bytes;i+=2) {
        int16_t s=(int16_t)((uint16_t)p[i]|((uint16_t)p[i+1]<<8));
        if (s>16384 || s< -16384) return KV_STORE_INVALID;
    }
    if (!transfer(m->fs,in->fd,(void *)pcm,bytes,true)) return KV_STORE_IO;
    in->crc=kv_crc32(in->crc,pcm,bytes); in->written+=bytes;
    return KV_STORE_OK;
}
kv_store_result_t kv_messages_import_commit(kv_message_manager_t *m,kv_import_t *in)
{
    if (!m || !in || !in->active || in->written!=in->samples*2) return KV_STORE_INVALID;
    uint8_t d[6],footer[36]; uint64_t seq;
    if (!kv_message_id_parse(in->id,d,&seq)) return KV_STORE_INVALID;
    kv_wav_footer(footer,d,seq,(uint32_t)in->written,0);
    kv_wav_put32(footer+32,kv_crc32(in->crc,footer,32)^0xffffffffu);
    const kv_fs_t *fs=m->fs;
    bool ok=transfer(fs,in->fd,footer,36,true) && fs->sync(fs->ctx,in->fd)==0;
    if (fs->close(fs->ctx,in->fd)!=0) ok=false;
    in->active=false;
    if (!ok) return KV_STORE_IO;
    char part[40],final[40]; filename(part,in->id,true); filename(final,in->id,false); size_t ignored;
    kv_store_result_t rc=validate(m,part,in->id,in->written+KV_WAV_OVERHEAD,NULL,0,NULL);
    if (rc!=KV_STORE_OK) return rc;
    if (fs->stat(fs->ctx,final,&ignored)!=1) return KV_STORE_CONFLICT;
    if (fs->replace(fs->ctx,part,final)!=0) return KV_STORE_IO;
    memset(in,0,sizeof(*in));
    return kv_messages_scan(m);
}
