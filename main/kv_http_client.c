#include "kv_http_client.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

typedef struct { char body[KV_HTTP_BODY_MAX+1]; size_t bytes; bool overflow,json; } response_t;
static esp_err_t event(esp_http_client_event_t *e)
{
    response_t *r=e->user_data;
    if (e->event_id==HTTP_EVENT_ON_HEADER && !strcasecmp(e->header_key,"Content-Type")) {
        const char *v=e->header_value;
        r->json=!strncasecmp(v,"application/json",16) && (v[16]==0 || v[16]==';' || v[16]==' ');
    }
    if (e->event_id==HTTP_EVENT_ON_DATA) {
        if (e->data_len<0 || (size_t)e->data_len>KV_HTTP_BODY_MAX-r->bytes) { r->overflow=true; return ESP_FAIL; }
        memcpy(r->body+r->bytes,e->data,(size_t)e->data_len); r->bytes+=(size_t)e->data_len; r->body[r->bytes]=0;
    }
    return ESP_OK;
}
kv_http_result_t kv_http_request(const kv_net_config_t *c,const char *id,kv_http_operation_t op,uint64_t seconds)
{
    kv_http_result_t result={.error=ESP_ERR_INVALID_ARG};
    if (!c || !kv_server_url_valid(c->base_url) || !kv_token_valid(c->token)) return result;
    const char *path=op==KV_HTTP_HEALTH?"/health":(op==KV_HTTP_REGISTER?"/api/v1/devices/register":"/api/v1/devices/heartbeat");
    char url[160],payload[192],auth[80]; response_t response={0};
    int n=snprintf(url,sizeof(url),"%s%s",c->base_url,path); if (n<0 || (size_t)n>=sizeof(url)) return result;
    if (op!=KV_HTTP_HEALTH && !kv_http_payload(op,id,seconds,c->heartbeat_s,payload,sizeof(payload))) return result;
    esp_log_level_set("HTTP_CLIENT",ESP_LOG_NONE); /* never print Authorization */
    esp_http_client_config_t cfg={.url=url,.timeout_ms=3000,.disable_auto_redirect=true,
        .max_authorization_retries=-1,.buffer_size=512,.buffer_size_tx=512,
        .event_handler=event,.user_data=&response,.transport_type=HTTP_TRANSPORT_OVER_TCP};
    esp_http_client_handle_t client=esp_http_client_init(&cfg);
    if (!client) { result.error=ESP_ERR_NO_MEM; return result; }
    result.error=esp_http_client_set_method(client,op==KV_HTTP_HEALTH?HTTP_METHOD_GET:HTTP_METHOD_POST);
    if (result.error==ESP_OK && op!=KV_HTTP_HEALTH) {
        snprintf(auth,sizeof(auth),"Bearer %s",c->token);
        result.error=esp_http_client_set_header(client,"Authorization",auth);
        if (result.error==ESP_OK) result.error=esp_http_client_set_header(client,"Content-Type","application/json");
        if (result.error==ESP_OK) result.error=esp_http_client_set_post_field(client,payload,(int)strlen(payload));
    }
    if (result.error==ESP_OK) result.error=esp_http_client_perform(client);
    result.status=esp_http_client_get_status_code(client);
    result.response_bytes=response.bytes;
    result.valid=result.error==ESP_OK && result.status==200 && !response.overflow && response.json &&
        kv_http_response_valid(op,response.body,response.bytes,id);
    esp_err_t cleanup=esp_http_client_cleanup(client);
    if (cleanup!=ESP_OK) { result.error=cleanup; result.valid=false; }
    kv_secret_clear(auth,sizeof(auth)); kv_secret_clear(payload,sizeof(payload)); return result;
}
