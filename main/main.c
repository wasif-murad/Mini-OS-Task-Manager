#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "process_manager.h"
#include "file_system.h"
#include "wifi_manager.h"
#include "web_server.h"

static const char *TAG = "MiniOS";

void app_main(void)
{
    ESP_LOGI(TAG, "==================================");
    ESP_LOGI(TAG, "       ESP32 MiniOS booting       ");
    ESP_LOGI(TAG, "==================================");

    ESP_ERROR_CHECK(process_manager_init());
    ESP_ERROR_CHECK(process_manager_start_demo_apps());
    ESP_ERROR_CHECK(file_system_init());
    ESP_ERROR_CHECK(wifi_manager_start());

    vTaskDelay(pdMS_TO_TICKS(1500));
    ESP_ERROR_CHECK(web_server_start());

    ESP_LOGI(TAG, "MiniOS initialization complete");
}
