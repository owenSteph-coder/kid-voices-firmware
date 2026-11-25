#include "kv_net_protocol.h"
#include "cJSON.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static bool id_valid(const char *id)
{
    if (!id || strlen(id)!=15 || strncmp(id,"kv-",3)) return false;
    for (const char *p=id+3;*p;++p) if (!((*p>='0'&&*p<='9')||(*p>='a'&&*p<='f'))) return false;
    return true;
}
bool kv_http_payload(kv_http_operation_t op,const char *id,uint64_t seconds,uint32_t interval,char *out,size_t capacity)
{
    if (!id_valid(id) || !out || !capacity || op==KV_HTTP_HEALTH || op>KV_HTTP_HEARTBEAT || interval<10 || interval>3600) return false;
    int n=snprintf(out,capacity,"{\"device_id\":\"%s\",%s\"uptime_s\":%" PRIu64 ",\"heartbeat_s\":%u}",id,
        op==KV_HTTP_REGISTER?"\"firmware\":\"openwa-mvp\",":"",seconds,(unsigned)interval);
    return n>0 && (size_t)n<capacity;
}
bool kv_http_response_valid(kv_http_operation_t op,const char *body,size_t bytes,const char *id)
{
    if (!body || bytes==0 || bytes>KV_HTTP_BODY_MAX || memchr(body,0,bytes) || op>KV_HTTP_HEARTBEAT ||
        (op!=KV_HTTP_HEALTH && !id_valid(id))) return false;
    /* Responses are tiny flat objects: disallow nested structures before parsing
     * to bound cJSON recursion independently of its component default. */
    bool string=false,escape=false; unsigned depth=0;
    for (size_t i=0;i<bytes;++i) {
        char c=body[i];
        if (string) { if (escape) escape=false; else if (c=='\\') escape=true; else if (c=='"') string=false; }
        else if (c=='"') string=true;
        else if (c=='{' || c=='[') { if (++depth>1) return false; }
        else if (c=='}' || c==']') { if (!depth) return false; --depth; }
    }
    if (string || depth) return false;
    char text[KV_HTTP_BODY_MAX+1]; memcpy(text,body,bytes); text[bytes]=0;
    if (strstr(text,"\\u0000")) return false;
    cJSON *root=cJSON_ParseWithLengthOpts(text,bytes+1,NULL,1);
    if (!root) return false;
    bool ok=cJSON_IsObject(root);
    /* Reject ambiguous duplicate members. */
    for (const cJSON *a=root->child;a && ok;a=a->next)
        for (const cJSON *b=a->next;b;b=b->next) if (!strcmp(a->string,b->string)) ok=false;
    const cJSON *value=cJSON_GetObjectItemCaseSensitive(root,"ok");
    ok=ok && cJSON_IsTrue(value);
    value=cJSON_GetObjectItemCaseSensitive(root,op==KV_HTTP_HEALTH?"service":"device_id");
    ok=ok && cJSON_IsString(value) && !strcmp(value->valuestring,op==KV_HTTP_HEALTH?"kid-voices":id);
    cJSON_Delete(root); return ok;
}
