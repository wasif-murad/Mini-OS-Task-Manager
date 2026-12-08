
idf_component_register(
    SRCS
        "main.c"
        "wifi_manager.c"
        "process_manager.c"
        "file_system.c"
        "web_server.c"

    INCLUDE_DIRS "."

    EMBED_FILES
        "web/index.html"
        "web/style.css"
        "web/app.js"

    REQUIRES
        esp_wifi
        esp_event
        esp_netif
        nvs_flash
        esp_http_server
        esp_timer
        app_update
        spiffs
)
