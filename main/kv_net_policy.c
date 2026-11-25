#include "kv_net_policy.h"
#include <stdio.h>
#include <string.h>

void kv_secret_clear(void *data,size_t bytes) { volatile uint8_t *p=data; while (bytes--) *p++=0; }
void kv_config_defaults(kv_net_config_t *c) { memset(c,0,sizeof(*c)); c->version=KV_CONFIG_VERSION; c->heartbeat_s=30; }
static bool terminated(const char *s,size_t n) { return memchr(s,0,n)!=NULL; }
bool kv_token_valid(const char *s)
{
    if (!s || strlen(s)!=64) return false;
    for (;*s;++s) if (!((*s>='0'&&*s<='9') || (*s>='a'&&*s<='f'))) return false;
    return true;
}
bool kv_wifi_credentials_valid(const char *ssid,const char *pass)
{
    if (!ssid || !pass || !strlen(ssid) || strlen(ssid)>32) return false;
    for (const unsigned char *p=(const unsigned char *)ssid;*p;++p) if (*p<32 || *p==127) return false;
    size_t n=strlen(pass);
    if (n<8 || n>64) return false;
    if (n==64) {
        for (const char *p=pass;*p;++p) if (!((*p>='0'&&*p<='9')||(*p>='a'&&*p<='f')||(*p>='A'&&*p<='F'))) return false;
    } else for (const unsigned char *p=(const unsigned char *)pass;*p;++p) if (*p<32 || *p>126) return false;
    return true;
}
bool kv_server_url_valid(const char *url)
{
    if (!url || strlen(url)>=96 || strncmp(url,"http://",7)) return false;
    unsigned fields[5]={0}; const char *p=url+7;
    for (unsigned i=0;i<5;++i) {
        if (*p<'0'||*p>'9') return false;
        const char *start=p;
        unsigned digits=0;
        do { fields[i]=fields[i]*10+(unsigned)(*p++-'0'); if (++digits>5) return false; } while (*p>='0'&&*p<='9');
        if (digits>1 && *start=='0') return false; /* no inet_aton octal ambiguity */
        if (i<4) { if (fields[i]>255 || *p++!=(i==3?':':'.')) return false; }
    }
    if (*p || !fields[4] || fields[4]>65535 || fields[3]==0 || fields[3]==255) return false;
    return fields[0]==10 || (fields[0]==172 && fields[1]>=16 && fields[1]<=31) ||
        (fields[0]==192 && fields[1]==168) || fields[0]==127;
}
bool kv_config_valid(const kv_net_config_t *c)
{
    if (!c || c->version!=KV_CONFIG_VERSION || c->heartbeat_s<10 || c->heartbeat_s>3600 || c->auto_connect>1 ||
        !terminated(c->ssid,sizeof(c->ssid)) || !terminated(c->password,sizeof(c->password)) ||
        !terminated(c->base_url,sizeof(c->base_url)) || !terminated(c->token,sizeof(c->token))) return false;
    if (c->ssid[0] ? !kv_wifi_credentials_valid(c->ssid,c->password) : c->password[0]!=0) return false;
    if (c->base_url[0] ? (!kv_server_url_valid(c->base_url)||!kv_token_valid(c->token)) : c->token[0]!=0) return false;
    return !c->auto_connect || c->ssid[0];
}
void kv_device_id(char out[16],const uint8_t d[6]) { snprintf(out,16,"kv-%02x%02x%02x%02x%02x%02x",d[0],d[1],d[2],d[3],d[4],d[5]); }
uint32_t kv_retry_delay(unsigned n) { return n<6?(1000u<<(n?n-1:0)):30000u; }
void kv_wifi_policy_init(kv_wifi_policy_t *p) { memset(p,0,sizeof(*p)); }
void kv_wifi_policy_connect(kv_wifi_policy_t *p,bool configured,uint64_t now)
{ p->desired=configured; p->state=configured?KV_WIFI_DISCONNECTED:KV_WIFI_ERROR; p->failures=0; p->due_ms=now; }
void kv_wifi_policy_disconnect(kv_wifi_policy_t *p) { kv_wifi_policy_init(p); }
void kv_wifi_policy_lost(kv_wifi_policy_t *p,uint64_t now)
{
    if (!p->desired) { p->state=KV_WIFI_DISCONNECTED; return; }
    if (p->failures<6) ++p->failures;
    p->state=p->failures>=6?KV_WIFI_ERROR:KV_WIFI_DISCONNECTED;
    p->due_ms=now+(p->failures>=6?60000:kv_retry_delay(p->failures));
}
void kv_wifi_policy_ip(kv_wifi_policy_t *p) { if (p->desired) { p->state=KV_WIFI_CONNECTED; p->failures=0; } }
kv_wifi_step_t kv_wifi_policy_tick(kv_wifi_policy_t *p,uint64_t now)
{
    if (!p->desired || p->state==KV_WIFI_CONNECTED || now<p->due_ms) return KV_WIFI_WAIT;
    if (p->state==KV_WIFI_CONNECTING) { kv_wifi_policy_lost(p,now); return KV_WIFI_TIMEOUT; }
    if (p->state==KV_WIFI_ERROR) p->failures=0;
    p->state=KV_WIFI_CONNECTING; p->due_ms=now+20000; return KV_WIFI_TRY;
}
const char *kv_wifi_state_name(kv_wifi_state_t s)
{ static const char *names[]={"DISCONNECTED","CONNECTING","CONNECTED","ERROR"}; return (unsigned)s<4?names[s]:"ERROR"; }
void kv_server_policy_reset(kv_server_policy_t *p,uint64_t now) { memset(p,0,sizeof(*p)); p->due_ms=now; }
kv_http_operation_t kv_server_policy_operation(const kv_server_policy_t *p)
{ return !p->healthy?KV_HTTP_HEALTH:(!p->registered?KV_HTTP_REGISTER:KV_HTTP_HEARTBEAT); }
void kv_server_policy_result(kv_server_policy_t *p,kv_http_operation_t op,bool ok,int status,uint64_t now,uint32_t interval)
{
    if (!ok) {
        p->healthy=false; p->registered=false;
        if (p->failures<6) ++p->failures;
        p->due_ms=now+((status==401||status==403)?60000:kv_retry_delay(p->failures)); return;
    }
    p->failures=0;
    if (op==KV_HTTP_HEALTH) p->healthy=true;
    if (op==KV_HTTP_REGISTER) p->registered=true;
    p->due_ms=now+(p->registered?(uint64_t)interval*1000:100);
}
