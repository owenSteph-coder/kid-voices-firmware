/* Exercise the production HTTP adapter with SDK API doubles, not a second client. */
#include "kv_http_client.h"
#include "esp_http_client.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static esp_http_client_config_t cfg;
static const char *body,*content;
static int code,performed,cleaned,header_fail,allocation_fail,cleanup_fail;
static esp_err_t perform_result;
static esp_http_client_method_t method;
static bool authorized;
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *c)
{
    if (allocation_fail) return NULL;
    cfg=*c;
    assert(c->timeout_ms==3000 && c->disable_auto_redirect && c->max_authorization_retries==-1);
    assert(c->buffer_size==512 && c->buffer_size_tx==512);
    assert(!strncmp(c->url,"http://127.0.0.1:8000/",22));
    return &cfg;
}
esp_err_t esp_http_client_set_method(esp_http_client_handle_t h,esp_http_client_method_t m) { (void)h; method=m; return ESP_OK; }
esp_err_t esp_http_client_set_header(esp_http_client_handle_t h,const char *key,const char *value)
{
    (void)h;
    if (!strcmp(key,"Authorization")) { assert(strlen(value)==71 && !strncmp(value,"Bearer ",7)); authorized=true; }
    return header_fail?ESP_FAIL:ESP_OK;
}
esp_err_t esp_http_client_set_post_field(esp_http_client_handle_t h,const char *p,int n)
{ (void)h; assert(n==(int)strlen(p) && strstr(p,"device_id") && !strstr(p,"token")); return ESP_OK; }
esp_err_t esp_http_client_perform(esp_http_client_handle_t h)
{
    (void)h; ++performed;
    if (perform_result!=ESP_OK) return perform_result;
    esp_http_client_event_t e={.event_id=HTTP_EVENT_ON_HEADER,.user_data=cfg.user_data,
        .header_key="Content-Type",.header_value=(char *)content};
    (void)cfg.event_handler(&e);
    for (size_t at=0;at<strlen(body);) {
        size_t n=strlen(body)-at; if (n>23) n=23;
        e.event_id=HTTP_EVENT_ON_DATA; e.data=(char *)body+at; e.data_len=(int)n;
        (void)cfg.event_handler(&e); /* real transport can ignore callback errors */
        at+=n;
    }
    return ESP_OK;
}
int esp_http_client_get_status_code(esp_http_client_handle_t h) { (void)h; return code; }
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t h) { (void)h; ++cleaned; return cleanup_fail?ESP_FAIL:ESP_OK; }
static void reset(void)
{
    body="{\"ok\":true,\"device_id\":\"kv-020000000001\"}"; content="application/json; charset=utf-8";
    code=200; performed=cleaned=header_fail=allocation_fail=cleanup_fail=0; perform_result=ESP_OK; authorized=false;
}
int main(void)
{
    kv_net_config_t c; kv_config_defaults(&c); strcpy(c.base_url,"http://127.0.0.1:8000");
    memset(c.token,'a',64); c.token[64]=0; const char *id="kv-020000000001";
    reset(); kv_http_result_t r=kv_http_request(&c,id,KV_HTTP_REGISTER,42);
    assert(r.valid && performed==1 && cleaned==1 && authorized && method==HTTP_METHOD_POST);
    reset(); body="{\"ok\":true,\"service\":\"kid-voices\"}";
    r=kv_http_request(&c,id,KV_HTTP_HEALTH,42); assert(r.valid && !authorized && method==HTTP_METHOD_GET);
    reset(); code=301; r=kv_http_request(&c,id,KV_HTTP_REGISTER,42); assert(!r.valid && cleaned==1);
    reset(); code=401; r=kv_http_request(&c,id,KV_HTTP_REGISTER,42); assert(!r.valid && r.status==401);
    reset(); content="text/html"; r=kv_http_request(&c,id,KV_HTTP_REGISTER,42); assert(!r.valid);
    reset(); body="{\"ok\":true}"; r=kv_http_request(&c,id,KV_HTTP_REGISTER,42); assert(!r.valid);
    reset(); perform_result=ESP_ERR_TIMEOUT; r=kv_http_request(&c,id,KV_HTTP_REGISTER,42); assert(!r.valid && r.error==ESP_ERR_TIMEOUT && cleaned==1);
    reset(); header_fail=1; r=kv_http_request(&c,id,KV_HTTP_REGISTER,42); assert(!r.valid && !performed && cleaned==1);
    reset(); allocation_fail=1; r=kv_http_request(&c,id,KV_HTTP_REGISTER,42); assert(!r.valid && r.error==ESP_ERR_NO_MEM && !performed);
    reset(); cleanup_fail=1; r=kv_http_request(&c,id,KV_HTTP_REGISTER,42); assert(!r.valid && cleaned==1);
    char huge[500]; memset(huge,'x',499); huge[499]=0;
    reset(); body=huge; r=kv_http_request(&c,id,KV_HTTP_REGISTER,42); assert(!r.valid && r.response_bytes<=384);
    puts("PASS production HTTP adapter: chunked data, auth isolation, timeout,301/401, content type/JSON/size limits, allocation/header/cleanup failures");
    return 0;
}
