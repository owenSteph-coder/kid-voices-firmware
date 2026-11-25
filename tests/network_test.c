#include "kv_net_policy.h"
#include "kv_net_protocol.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char *ID="kv-020000000001";
static void states(void)
{
    kv_wifi_policy_t p; kv_wifi_policy_init(&p);
    assert(p.state==KV_WIFI_DISCONNECTED && kv_wifi_policy_tick(&p,999)==KV_WIFI_WAIT);
    kv_wifi_policy_connect(&p,false,0); assert(p.state==KV_WIFI_ERROR && !p.desired);
    kv_wifi_policy_connect(&p,true,100);
    assert(kv_wifi_policy_tick(&p,100)==KV_WIFI_TRY && p.state==KV_WIFI_CONNECTING);
    assert(kv_wifi_policy_tick(&p,20099)==KV_WIFI_WAIT);
    assert(kv_wifi_policy_tick(&p,20100)==KV_WIFI_TIMEOUT && p.failures==1 && p.due_ms==21100);
    assert(kv_wifi_policy_tick(&p,21099)==KV_WIFI_WAIT);
    assert(kv_wifi_policy_tick(&p,21100)==KV_WIFI_TRY);
    kv_wifi_policy_ip(&p); assert(p.state==KV_WIFI_CONNECTED && !p.failures);
    kv_wifi_policy_lost(&p,22000); assert(p.state==KV_WIFI_DISCONNECTED && p.due_ms==23000);
    for (unsigned i=2;i<=6;++i) {
        assert(kv_wifi_policy_tick(&p,p.due_ms)==KV_WIFI_TRY);
        uint64_t now=p.due_ms-19000;
        kv_wifi_policy_lost(&p,now);
        assert(p.failures==i && p.due_ms==now+(i==6?60000:kv_retry_delay(i)));
    }
    assert(p.state==KV_WIFI_ERROR);
    assert(kv_wifi_policy_tick(&p,p.due_ms)==KV_WIFI_TRY && p.failures==0);
    kv_wifi_policy_disconnect(&p); kv_wifi_policy_ip(&p); kv_wifi_policy_lost(&p,999999);
    assert(p.state==KV_WIFI_DISCONNECTED && !p.desired && kv_wifi_policy_tick(&p,UINT64_MAX)==KV_WIFI_WAIT);
    for (unsigned i=0;i<100000;++i) {
        kv_wifi_policy_connect(&p,true,i*100000u);
        assert(kv_wifi_policy_tick(&p,i*100000u)==KV_WIFI_TRY);
        kv_wifi_policy_ip(&p); kv_wifi_policy_disconnect(&p);
        assert(!p.desired && p.state==KV_WIFI_DISCONNECTED);
    }
    puts("PASS Wi-Fi FSM: DHCP deadline, reconnect/backoff, six failures/cooldown, late events/manual disconnect, 100000 cycles");
}
static void config(void)
{
    kv_net_config_t c; kv_config_defaults(&c); assert(kv_config_valid(&c));
    assert(kv_wifi_credentials_valid("synthetic-test-ssid","test-only-password"));
    assert(!kv_wifi_credentials_valid("", "test-only-password"));
    assert(!kv_wifi_credentials_valid("synthetic-test-ssid","short"));
    const char *urls[]={"http://192.168.1.2:8000","http://10.0.0.2:80","http://172.16.0.1:8000","http://127.0.0.1:9000"};
    for (unsigned i=0;i<sizeof(urls)/sizeof(urls[0]);++i) assert(kv_server_url_valid(urls[i]));
    const char *bad[]={"https://192.168.1.2:8000","http://8.8.8.8:80","http://010.0.0.1:80","http://192.168.1.2:0",
        "http://192.168.1.2:65536","http://localhost:8000","http://user:pass@192.168.1.2:80","http://172.32.0.1:80",
        "http://192.168.1.2:80/path","http://192.168.1.2:80\r\n","http://192.168.1.255:80","http://192.168.1.0:80"};
    for (unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);++i) assert(!kv_server_url_valid(bad[i]));
    c.auto_connect=1; assert(!kv_config_valid(&c));
    c.auto_connect=0; c.version=2; assert(!kv_config_valid(&c));
    kv_config_defaults(&c); memset(c.ssid,'x',sizeof(c.ssid)); assert(!kv_config_valid(&c));
    kv_config_defaults(&c); c.heartbeat_s=9; assert(!kv_config_valid(&c));
    unsigned char secret[65]; memset(secret,123,sizeof(secret)); kv_secret_clear(secret,sizeof(secret));
    for (unsigned i=0;i<sizeof(secret);++i) assert(secret[i]==0);
    char id[16]; const uint8_t mac[6]={2,0,0,0,0,1}; kv_device_id(id,mac); assert(!strcmp(id,ID));
    puts("PASS config bounds, passphrase policy, LAN URL/port/no-octal/no-redirect destination, zeroization, stable device ID");
}
static void http(void)
{
    kv_server_policy_t p; kv_server_policy_reset(&p,0); assert(kv_server_policy_operation(&p)==KV_HTTP_HEALTH);
    kv_server_policy_result(&p,KV_HTTP_HEALTH,true,200,0,30); assert(p.healthy && !p.registered && p.due_ms==100);
    assert(kv_server_policy_operation(&p)==KV_HTTP_REGISTER);
    kv_server_policy_result(&p,KV_HTTP_REGISTER,true,200,100,30); assert(p.registered && p.due_ms==30100);
    assert(kv_server_policy_operation(&p)==KV_HTTP_HEARTBEAT);
    kv_server_policy_result(&p,KV_HTTP_HEARTBEAT,true,200,30100,30); assert(p.due_ms==60100);
    kv_server_policy_result(&p,KV_HTTP_HEARTBEAT,false,0,60100,30); assert(!p.registered && p.due_ms==61100);
    kv_server_policy_result(&p,KV_HTTP_REGISTER,false,401,61100,30); assert(p.due_ms==121100);
    kv_server_policy_result(&p,KV_HTTP_HEALTH,true,200,121100,30); assert(p.healthy && !p.registered);
    kv_server_policy_result(&p,KV_HTTP_REGISTER,true,200,121200,10); assert(p.due_ms==131200);
    const char *health="{\"ok\":true,\"service\":\"kid-voices\",\"protocol\":1}";
    assert(kv_http_response_valid(KV_HTTP_HEALTH,health,strlen(health),ID));
    const char *ack="{\"ok\":true,\"device_id\":\"kv-020000000001\"}";
    assert(kv_http_response_valid(KV_HTTP_REGISTER,ack,strlen(ack),ID));
    const char *bad[]={"not-json","{\"ok\":false}","{\"ok\":true,\"ok\":false,\"service\":\"kid-voices\"}",
        "{\"ok\":true,\"service\":\"other\"}","{\"ok\":true,\"service\":{}}", "[]",
        "{\"ok\":true,\"service\":\"kid-voices\"}garbage","{\"ok\":true,\"service\":\"kid-voices\\u0000evil\"}"};
    for (unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);++i) assert(!kv_http_response_valid(KV_HTTP_HEALTH,bad[i],strlen(bad[i]),ID));
    for (size_t i=0;i<strlen(health);++i) assert(!kv_http_response_valid(KV_HTTP_HEALTH,health,i,ID));
    char body[192]; assert(kv_http_payload(KV_HTTP_REGISTER,ID,123,30,body,sizeof(body)));
    assert(strstr(body,"\"heartbeat_s\":30") && !strstr(body,"password") && !strstr(body,"token"));
    assert(!kv_http_payload(KV_HTTP_REGISTER,ID,123,30,body,8));
    assert(!kv_http_payload(KV_HTTP_HEARTBEAT,"bad-id",123,30,body,sizeof(body)));
    puts("PASS HTTP scheduling/30s heartbeat/recovery/auth cooldown, strict bounded JSON, duplicate keys, truncation, payload limits");
}
int main(void) { states(); config(); http(); puts("NETWORK PASS"); return 0; }
