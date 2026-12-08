#include "file_system.h"

#include "esp_log.h"
#include "esp_spiffs.h"

static const char *TAG = "MiniOS_FS";

esp_err_t file_system_init(void)
{
    esp_vfs_spiffs_conf_t conf = {
        .base_path = "/spiffs",
        .partition_label = NULL,
        .max_files = 8,
        .format_if_mount_failed = true
    };

    esp_err_t err = esp_vfs_spiffs_register(&conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SPIFFS mount failed: %s", esp_err_to_name(err));
        return err;
    }

    size_t total = 0;
    size_t used = 0;
    err = esp_spiffs_info(NULL, &total, &used);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "SPIFFS ready: %u/%u bytes used",
                 (unsigned)used, (unsigned)total);
    }

    return ESP_OK;
}
