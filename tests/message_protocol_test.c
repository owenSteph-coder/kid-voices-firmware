#include "kv_msg_protocol.h"
#include "kv_net_protocol.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static const char *id="01234567890123456789012345678901";
static const char *sha="0123456789012345678901234567890123456789012345678901234567890123";
static cJSON *parse(const char *s) { return kv_msg_json_parse(s,strlen(s)); }
int main(void)
{
    char text[1025];
    snprintf(text,sizeof(text),"{\"ok\":true,\"id\":\"%s\",\"sha256\":\"%s\",\"bytes\":160044,\"state\":\"received\"}",id,sha);
    cJSON *root=parse(text); assert(root && kv_msg_receipt_valid(root,sha,160044));
    assert(!kv_msg_receipt_valid(root,sha,160046)); cJSON_Delete(root);
    for(size_t n=1;n<strlen(text);++n) { root=kv_msg_json_parse(text,n); assert(!root); }
    snprintf(text,sizeof(text),"{\"ok\":true,\"message\":{\"id\":\"%s\",\"sha256\":\"%s\",\"bytes\":160044,\"samples\":80000,\"authorized_test\":true}}",id,sha);
    kv_msg_inbox_t box; root=parse(text); assert(root && kv_msg_inbox(root,&box)==1 && box.bytes==160044 && !strcmp(box.id,id)); cJSON_Delete(root);
    root=parse("{\"ok\":true,\"message\":null}\r\n "); assert(root && kv_msg_inbox(root,&box)==0); cJSON_Delete(root);
    root=parse("{\"ok\":true,\"ok\":false,\"message\":null}"); assert(!root || kv_msg_inbox(root,&box)==-1); cJSON_Delete(root);
    assert(!parse("{\"ok\":true,\"message\":{\"deep\":{}}}"));
    assert(!parse("{\"ok\":true,\"message\":[]}"));
    assert(!parse("{\"ok\":true}garbage"));
    assert(!parse("{\"ok\":true,\"id\":\"value\\u0000suffix\"}"));
    const char nul[]="{\"ok\":true}\0garbage"; assert(!kv_msg_json_parse(nul,sizeof(nul)-1));
    memset(text,' ',sizeof(text)); assert(!kv_msg_json_parse(text,sizeof(text)));
    snprintf(text,sizeof(text),"{\"ok\":true,\"id\":\"%s\",\"state\":\"acknowledged\"}",id);
    root=parse(text); assert(root && kv_msg_ack_valid(root,id) && !kv_msg_ack_valid(root,"wrong")); cJSON_Delete(root);
    const char *bad_sizes[]={"45","160046","-1","160043","46.5","1e999"};
    for(size_t i=0;i<sizeof(bad_sizes)/sizeof(bad_sizes[0]);++i) {
        snprintf(text,sizeof(text),"{\"ok\":true,\"message\":{\"id\":\"%s\",\"sha256\":\"%s\",\"bytes\":%s,\"samples\":1,\"authorized_test\":true}}",id,sha,bad_sizes[i]);
        root=parse(text); assert(!root || kv_msg_inbox(root,&box)==-1); cJSON_Delete(root);
    }
    char payload[192]; assert(kv_http_payload(KV_HTTP_REGISTER,"kv-000000000001",123,30,payload,sizeof(payload)));
    assert(strstr(payload,"openwa-mvp"));
    puts("PASS production voice wire protocol: receipts/inbox/ACK, truncations, duplicate fields, embedded NUL, excessive nesting, size/duration limits and firmware registration version");
    return 0;
}
