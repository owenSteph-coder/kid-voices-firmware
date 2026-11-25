#include "kv_device_config.h"
#include "nvs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static kv_net_config_t stored,staged;
static bool exists;
static esp_err_t init_error,write_error,commit_error;
static unsigned opened,closed;
esp_err_t esp_read_mac(uint8_t *mac,int kind) { const uint8_t d[6]={2,0,0,0,0,1}; assert(kind==0); memcpy(mac,d,6); return ESP_OK; }
esp_err_t nvs_flash_init(void) { return init_error; }
esp_err_t nvs_open(const char *name,int mode,nvs_handle_t *h)
{
    assert(!strcmp(name,"kvnet"));
    if (!exists && mode==NVS_READONLY) return ESP_ERR_NVS_NOT_FOUND;
    ++opened; *h=1; return ESP_OK;
}
esp_err_t nvs_get_blob(nvs_handle_t h,const char *key,void *out,size_t *bytes)
{ assert(h==1 && !strcmp(key,"config") && *bytes==sizeof(stored)); memcpy(out,&stored,sizeof(stored)); return ESP_OK; }
esp_err_t nvs_set_blob(nvs_handle_t h,const char *key,const void *data,size_t bytes)
{ assert(h==1 && !strcmp(key,"config") && bytes==sizeof(stored)); staged=*(const kv_net_config_t *)data; return write_error; }
esp_err_t nvs_commit(nvs_handle_t h) { assert(h==1); if (!commit_error) { stored=staged; exists=true; } return commit_error; }
void nvs_close(nvs_handle_t h) { assert(h==1); ++closed; }
int main(void)
{
    kv_net_config_t c; char id[16];
    assert(kv_device_config_load(&c,id)==ESP_OK && !c.ssid[0] && c.heartbeat_s==30 && !strcmp(id,"kv-020000000001"));
    strcpy(c.ssid,"synthetic-test"); strcpy(c.password,"test-only-password"); c.auto_connect=1;
    assert(kv_device_config_save(&c)==ESP_OK);
    kv_net_config_t loaded;
    assert(kv_device_config_load(&loaded,id)==ESP_OK && !memcmp(&c,&loaded,sizeof(c)));
    c.heartbeat_s=90; write_error=ESP_FAIL;
    assert(kv_device_config_save(&c)==ESP_FAIL && stored.heartbeat_s==30); write_error=0;
    commit_error=ESP_FAIL; assert(kv_device_config_save(&c)==ESP_FAIL && stored.heartbeat_s==30); commit_error=0;
    init_error=0x110d; /* NO_FREE_PAGES */
    unsigned before=opened; assert(kv_device_config_load(&loaded,id)==init_error && opened==before);
    init_error=0x1110; assert(kv_device_config_load(&loaded,id)==init_error && opened==before); init_error=0;
    stored.version=99; assert(kv_device_config_load(&loaded,id)==ESP_ERR_INVALID_STATE);
    c.heartbeat_s=9; assert(kv_device_config_save(&c)==ESP_ERR_INVALID_ARG);
    assert(opened==closed);
    puts("PASS production NVS adapter: namespace isolation, defaults, persistence, invalid version, write/commit failure, no erase on initialization errors");
    return 0;
}
