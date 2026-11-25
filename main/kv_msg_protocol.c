#include "kv_msg_protocol.h"
#include "kv_msg_journal.h"
#include <string.h>

static bool object(const cJSON *root,int count)
{
    if (!cJSON_IsObject(root) || cJSON_GetArraySize(root)!=count) return false;
    for (const cJSON *a=root->child;a;a=a->next) {
        if (!a->string) return false;
        for (const cJSON *b=a->next;b;b=b->next) if (!b->string || !strcmp(a->string,b->string)) return false;
    }
    return true;
}
static const char *text(const cJSON *root,const char *key)
{
    const cJSON *value=cJSON_GetObjectItemCaseSensitive(root,key); return cJSON_IsString(value)?value->valuestring:NULL;
}
cJSON *kv_msg_json_parse(const char *body,size_t bytes)
{
    if (!body || !bytes || bytes>1024 || memchr(body,0,bytes)) return NULL;
    /* This protocol has no arrays and at most one nested inbox object. Reject
     * deep data BEFORE allocating parser nodes or recursing on a small stack. */
    bool quoted=false,escaped=false; int depth=0;
    for (size_t i=0;i<bytes;++i) {
        char c=body[i];
        if (quoted) {
            if (escaped) { if (c=='u' && i+4<bytes && !memcmp(body+i+1,"0000",4)) return NULL; escaped=false; }
            else if (c=='\\') escaped=true; else if (c=='"') quoted=false;
        } else {
            if (c=='"') quoted=true;
            else if (c=='['||c==']') return NULL;
            else if (c=='{' && ++depth>2) return NULL;
            else if (c=='}' && --depth<0) return NULL;
        }
    }
    if (quoted||escaped||depth) return NULL;
    const char *end=NULL;
    cJSON *root=cJSON_ParseWithLengthOpts(body,bytes,&end,false);
    if (!root || !end) { cJSON_Delete(root); return NULL; }
    while ((size_t)(end-body)<bytes && (*end==' '||*end=='\r'||*end=='\n'||*end=='\t')) ++end;
    if (end!=body+bytes || !cJSON_IsObject(root) || !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root,"ok"))) { cJSON_Delete(root); return NULL; }
    return root;
}
bool kv_msg_receipt_valid(const cJSON *root,const char *sha,size_t bytes)
{
    if (!object(root,5) || !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root,"ok"))) return false;
    const char *id=text(root,"id"),*digest=text(root,"sha256"),*state=text(root,"state");
    const cJSON *size=cJSON_GetObjectItemCaseSensitive(root,"bytes");
    return kv_msg_hex(id,32) && kv_msg_hex(digest,64) && sha && !strcmp(digest,sha) && state && !strcmp(state,"received") &&
        cJSON_IsNumber(size) && size->valuedouble==(double)bytes;
}
bool kv_msg_ack_valid(const cJSON *root,const char *remote)
{
    if (!object(root,3) || !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root,"ok"))) return false;
    const char *id=text(root,"id"),*state=text(root,"state");
    return kv_msg_hex(id,32) && remote && !strcmp(id,remote) && state && !strcmp(state,"acknowledged");
}
int kv_msg_inbox(const cJSON *root,kv_msg_inbox_t *out)
{
    if (!out || !object(root,2) || !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root,"ok"))) return -1;
    const cJSON *message=cJSON_GetObjectItemCaseSensitive(root,"message");
    if (cJSON_IsNull(message)) return 0;
    if (!object(message,5)) return -1;
    const char *id=text(message,"id"),*sha=text(message,"sha256");
    const cJSON *bytes=cJSON_GetObjectItemCaseSensitive(message,"bytes"),*samples=cJSON_GetObjectItemCaseSensitive(message,"samples");
    if (!kv_msg_hex(id,32)||!kv_msg_hex(sha,64)||!cJSON_IsNumber(bytes)||bytes->valuedouble<46||bytes->valuedouble>160044||
        bytes->valuedouble!=(double)(uint32_t)bytes->valuedouble||((uint32_t)bytes->valuedouble&1)||!cJSON_IsNumber(samples)||
        samples->valuedouble!=(bytes->valuedouble-44)/2||!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(message,"authorized_test"))) return -1;
    strcpy(out->id,id); strcpy(out->sha,sha); out->bytes=(uint32_t)bytes->valuedouble; return 1;
}
