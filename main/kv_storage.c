#include "kv_storage.h"
#include "esp_flash.h"
#include "esp_partition.h"
#include "esp_littlefs.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG="kv_storage";
static const esp_partition_t *s_partition;
static kv_fs_posix_t s_posix;
static kv_fs_t s_fs;
static uint32_t s_physical,s_configured;
static int space(void *ctx,size_t *total,size_t *used)
{
    (void)ctx; return esp_littlefs_info(KV_STORAGE_LABEL,total,used)==ESP_OK?0:-1;
}
static esp_err_t geometry(void)
{
    s_partition=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_LITTLEFS,KV_STORAGE_LABEL);
    if (!s_partition) return ESP_ERR_NOT_FOUND;
    if (s_partition->address!=KV_STORAGE_OFFSET || s_partition->size!=KV_STORAGE_BYTES || s_partition->encrypted) return ESP_ERR_INVALID_STATE;
    esp_err_t rc=esp_flash_get_size(NULL,&s_configured); if (rc!=ESP_OK) return rc;
    rc=esp_flash_get_physical_size(NULL,&s_physical); if (rc!=ESP_OK) return rc;
    if (s_configured<KV_STORAGE_OFFSET+KV_STORAGE_BYTES || s_physical<KV_STORAGE_OFFSET+KV_STORAGE_BYTES) return ESP_ERR_INVALID_SIZE;
    return ESP_OK;
}
esp_err_t kv_storage_mount(void)
{
    esp_err_t rc=geometry(); if (rc!=ESP_OK) return rc;
    if (esp_littlefs_mounted(KV_STORAGE_LABEL)) return ESP_OK;
    const esp_vfs_littlefs_conf_t cfg={.base_path="/messages",.partition_label=KV_STORAGE_LABEL,
        .format_if_mount_failed=false,.grow_on_mount=false};
    rc=esp_vfs_littlefs_register(&cfg);
    if (rc!=ESP_OK) { ESP_LOGW(TAG,"Mount failed: %s. NO automatic format; use init-storage for blank media only",esp_err_to_name(rc)); return rc; }
    return kv_fs_posix(&s_fs,&s_posix,"/messages",space,NULL)?ESP_OK:ESP_FAIL;
}
bool kv_storage_mounted(void) { return esp_littlefs_mounted(KV_STORAGE_LABEL); }
const kv_fs_t *kv_storage_fs(void) { return kv_storage_mounted()?&s_fs:NULL; }
esp_err_t kv_storage_initialize_blank_confirmed(void)
{
    esp_err_t rc=geometry(); if (rc!=ESP_OK) return rc;
    if (kv_storage_mounted()) return ESP_OK;
    uint8_t block[1024];
    for (size_t at=0;at<s_partition->size;at+=sizeof(block)) {
        rc=esp_partition_read(s_partition,at,block,sizeof(block)); if (rc!=ESP_OK) return rc;
        for (size_t i=0;i<sizeof(block);++i) if (block[i]!=0xff) {
            ESP_LOGE(TAG,"REFUSED format: nonblank data at offset 0x%x; preserve/read back this partition before any destructive recovery",(unsigned)(s_partition->address+at+i));
            return ESP_ERR_INVALID_STATE;
        }
    }
    /* Exact allowlisted partition, entire range proved erased, caller confirmed. */
    rc=esp_littlefs_format(KV_STORAGE_LABEL); if (rc!=ESP_OK) return rc;
    return kv_storage_mount();
}
void kv_storage_log_info(void)
{
    ESP_LOGI(TAG,"flash physical=%u configured=%u; filesystem label=%s offset=0x%x size=%u mounted=%u",
        (unsigned)s_physical,(unsigned)s_configured,KV_STORAGE_LABEL,KV_STORAGE_OFFSET,KV_STORAGE_BYTES,(unsigned)kv_storage_mounted());
    if (kv_storage_mounted()) {
        size_t total,used;
        if (space(NULL,&total,&used)==0) ESP_LOGI(TAG,"LittleFS total=%u used=%u free=%u",(unsigned)total,(unsigned)used,(unsigned)(total-used));
    }
}
