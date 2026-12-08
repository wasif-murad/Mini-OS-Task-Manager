
#include "web_server.h"
#include "app_config.h"
#include "process_manager.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <inttypes.h>
#include <ctype.h>
#include <stdbool.h>
#include <unistd.h>
#include <sys/stat.h>
#include <dirent.h>

#include "esp_http_server.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"

#define FS_BASE_PATH       "/spiffs"
#define FS_MAX_FILE_SIZE   8192
#define FS_NAME_MAX        32
#define FS_PATH_MAX        64
#define JSON_BUFFER_SIZE   4096

static const char *TAG = "MiniOS_WEB";
static httpd_handle_t s_server = NULL;


/* -------------------------------------------------------
   EMBEDDED WEB FILES
------------------------------------------------------- */

extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[]   asm("_binary_index_html_end");

extern const uint8_t style_css_start[] asm("_binary_style_css_start");
extern const uint8_t style_css_end[]   asm("_binary_style_css_end");

extern const uint8_t app_js_start[] asm("_binary_app_js_start");
extern const uint8_t app_js_end[]   asm("_binary_app_js_end");


/* -------------------------------------------------------
   SEND EMBEDDED FILE
------------------------------------------------------- */

static esp_err_t send_embedded(
    httpd_req_t *req,
    const uint8_t *start,
    const uint8_t *end,
    const char *type)
{
    size_t length = (size_t)(end - start);

    httpd_resp_set_type(req, type);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    return httpd_resp_send(
        req,
        (const char *)start,
        (ssize_t)length
    );
}


/* -------------------------------------------------------
   WEB PAGE HANDLERS
------------------------------------------------------- */

static esp_err_t index_handler(httpd_req_t *req)
{
    return send_embedded(
        req,
        index_html_start,
        index_html_end,
        "text/html; charset=utf-8"
    );
}

static esp_err_t css_handler(httpd_req_t *req)
{
    return send_embedded(
        req,
        style_css_start,
        style_css_end,
        "text/css; charset=utf-8"
    );
}

static esp_err_t js_handler(httpd_req_t *req)
{
    return send_embedded(
        req,
        app_js_start,
        app_js_end,
        "application/javascript; charset=utf-8"
    );
}


/* -------------------------------------------------------
   PROCESS MANAGER
------------------------------------------------------- */

static const char *state_name(minios_process_state_t state)
{
    switch (state) {

        case MINIOS_PROC_RUNNING:
            return "Running";

        case MINIOS_PROC_BLOCKED:
            return "Blocked";

        case MINIOS_PROC_SUSPENDED:
            return "Suspended";

        case MINIOS_PROC_STOPPING:
            return "Stopping";

        default:
            return "Unknown";
    }
}


/* -------------------------------------------------------
   PROCESS LIST API

   GET /api/processes
------------------------------------------------------- */

static esp_err_t processes_handler(httpd_req_t *req)
{
    minios_process_info_t items[12];

    size_t count = process_manager_get_snapshot(
        items,
        12
    );

    char *json = calloc(1, JSON_BUFFER_SIZE);

    if (json == NULL) {

        httpd_resp_send_err(
            req,
            HTTPD_500_INTERNAL_SERVER_ERROR,
            "Out of memory"
        );

        return ESP_ERR_NO_MEM;
    }

    size_t used = (size_t)snprintf(
        json,
        JSON_BUFFER_SIZE,
        "{\"processes\":["
    );

    for (size_t i = 0; i < count; i++) {

        if (used >= JSON_BUFFER_SIZE) {
            break;
        }

        float cpu = items[i].cpu_usage;

        if (cpu < 0.0f) {
            cpu = 0.0f;
        }

        if (cpu > 100.0f) {
            cpu = 100.0f;
        }

        int written = snprintf(
            json + used,
            JSON_BUFFER_SIZE - used,

            "%s{"
                "\"id\":%" PRIu32 ","
                "\"name\":\"%s\","
                "\"status\":\"%s\","
                "\"cpu\":%.2f,"
                "\"memory_bytes\":%lu,"
                "\"priority\":%lu,"
                "\"protected\":%s"
            "}",

            i == 0 ? "" : ",",

            items[i].id,
            items[i].name,
            state_name(items[i].state),
            (double)cpu,
            (unsigned long)items[i].stack_high_water_bytes,
            (unsigned long)items[i].priority,
            items[i].protected_task ? "true" : "false"
        );

        if (written < 0 ||
            (size_t)written >= JSON_BUFFER_SIZE - used) {
            break;
        }

        used += (size_t)written;
    }

    if (used < JSON_BUFFER_SIZE) {

        snprintf(
            json + used,
            JSON_BUFFER_SIZE - used,
            "]}"
        );
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    esp_err_t err = httpd_resp_sendstr(req, json);

    free(json);

    return err;
}


/* -------------------------------------------------------
   SYSTEM INFORMATION API

   GET /api/system/info
------------------------------------------------------- */

static esp_err_t system_info_handler(httpd_req_t *req)
{
    uint64_t uptime_s =
        (uint64_t)(esp_timer_get_time() / 1000000ULL);

    /*
     * Read CPU statistics.
     *
     * All CPU getters should return values from
     * the same latest runtime sample.
     */

    float cpu_usage =
        process_manager_get_cpu_usage();

    float cpu_core_0 =
        process_manager_get_cpu_core_usage(0);

    float cpu_core_1 =
        process_manager_get_cpu_core_usage(1);

    float cpu_average =
        process_manager_get_cpu_average();

    float cpu_peak =
        process_manager_get_cpu_peak();

    uint32_t cpu_core_count =
        process_manager_get_core_count();

    /*
     * Prevent invalid JSON values if a CPU
     * measurement is unavailable.
     */

    if (cpu_usage < 0.0f || cpu_usage > 100.0f) {
        cpu_usage = 0.0f;
    }

    if (cpu_core_0 < 0.0f || cpu_core_0 > 100.0f) {
        cpu_core_0 = 0.0f;
    }

    if (cpu_core_1 < 0.0f || cpu_core_1 > 100.0f) {
        cpu_core_1 = 0.0f;
    }

    if (cpu_average < 0.0f || cpu_average > 100.0f) {
        cpu_average = 0.0f;
    }

    if (cpu_peak < 0.0f || cpu_peak > 100.0f) {
        cpu_peak = 0.0f;
    }

    if (cpu_core_count == 0) {
        cpu_core_count = 1;
    }

    char json[640];

    snprintf(
        json,
        sizeof(json),

        "{"
            "\"uptime_seconds\":%" PRIu64 ","
            "\"free_heap\":%u,"
            "\"minimum_free_heap\":%u,"
            "\"largest_free_block\":%u,"
            "\"registered_processes\":%u,"
            "\"cpu_usage\":%.2f,"
            "\"cpu_core_0\":%.2f,"
            "\"cpu_core_1\":%.2f,"
            "\"cpu_core_count\":%" PRIu32 ","
            "\"cpu_average\":%.2f,"
            "\"cpu_peak\":%.2f"
        "}",

        uptime_s,

        (unsigned)esp_get_free_heap_size(),

        (unsigned)esp_get_minimum_free_heap_size(),

        (unsigned)heap_caps_get_largest_free_block(
            MALLOC_CAP_8BIT
        ),

        (unsigned)process_manager_count(),

        (double)cpu_usage,
        (double)cpu_core_0,
        (double)cpu_core_1,

        cpu_core_count,

        (double)cpu_average,
        (double)cpu_peak
    );

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    return httpd_resp_sendstr(req, json);
}


/* -------------------------------------------------------
   PROCESS CONTROL

   POST /api/process/control
------------------------------------------------------- */

static esp_err_t control_handler(httpd_req_t *req)
{
    char body[160] = {0};

    if (req->content_len == 0 ||
        req->content_len >= sizeof(body)) {

        httpd_resp_send_err(
            req,
            HTTPD_400_BAD_REQUEST,
            "Invalid request body"
        );

        return ESP_FAIL;
    }

    int total = 0;
    int content_length = (int)req->content_len;

    while (total < content_length) {

        int got = httpd_req_recv(
            req,
            body + total,
            content_length - total
        );

        if (got <= 0) {

            httpd_resp_send_err(
                req,
                HTTPD_400_BAD_REQUEST,
                "Could not read body"
            );

            return ESP_FAIL;
        }

        total += got;
    }

    body[total] = '\0';

    unsigned id = 0;
    char action[20] = {0};

    if (sscanf(
        body,
        "{\"id\":%u,\"action\":\"%19[^\"]\"}",
        &id,
        action
    ) != 2) {

        httpd_resp_send_err(
            req,
            HTTPD_400_BAD_REQUEST,
            "Expected id and action JSON"
        );

        return ESP_FAIL;
    }

    esp_err_t err = process_manager_control(
        (uint32_t)id,
        action
    );

    httpd_resp_set_type(req, "application/json");

    if (err != ESP_OK) {

        httpd_resp_set_status(
            req,
            "400 Bad Request"
        );

        return httpd_resp_sendstr(
            req,
            "{\"ok\":false,\"message\":\"Operation rejected\"}"
        );
    }

    return httpd_resp_sendstr(
        req,
        "{\"ok\":true}"
    );
}


/* -------------------------------------------------------
   FILE SYSTEM HELPERS
------------------------------------------------------- */

static bool get_safe_filename(
    httpd_req_t *req,
    char *name,
    size_t name_size)
{
    size_t query_len =
        httpd_req_get_url_query_len(req);

    if (query_len == 0 || query_len >= 128) {
        return false;
    }

    char query[128];

    if (httpd_req_get_url_query_str(
        req,
        query,
        sizeof(query)
    ) != ESP_OK) {
        return false;
    }

    if (httpd_query_key_value(
        query,
        "name",
        name,
        name_size
    ) != ESP_OK) {
        return false;
    }

    size_t len = strlen(name);

    if (len == 0 ||
        len >= name_size ||
        strcmp(name, ".") == 0 ||
        strcmp(name, "..") == 0) {
        return false;
    }

    for (size_t i = 0; i < len; i++) {

        unsigned char c = (unsigned char)name[i];

        if (!(isalnum(c) ||
              c == '_' ||
              c == '-' ||
              c == '.')) {
            return false;
        }
    }

    return true;
}


static bool build_file_path(
    char *path,
    size_t path_size,
    const char *name)
{
    int result = snprintf(
        path,
        path_size,
        FS_BASE_PATH "/%s",
        name
    );

    return result >= 0 &&
           (size_t)result < path_size;
}


/* -------------------------------------------------------
   LIST FILES

   GET /api/files
------------------------------------------------------- */

static esp_err_t files_list_handler(httpd_req_t *req)
{
    DIR *dir = opendir(FS_BASE_PATH);

    if (dir == NULL) {

        httpd_resp_send_err(
            req,
            HTTPD_500_INTERNAL_SERVER_ERROR,
            "File system unavailable"
        );

        return ESP_FAIL;
    }

    char *json = calloc(1, JSON_BUFFER_SIZE);

    if (json == NULL) {

        closedir(dir);

        httpd_resp_send_err(
            req,
            HTTPD_500_INTERNAL_SERVER_ERROR,
            "Out of memory"
        );

        return ESP_ERR_NO_MEM;
    }

    size_t used = (size_t)snprintf(
        json,
        JSON_BUFFER_SIZE,
        "{\"files\":["
    );

    bool first = true;

    struct dirent *entry;

    while ((entry = readdir(dir)) != NULL) {

        if (entry->d_name[0] == '.') {
            continue;
        }

        char path[FS_PATH_MAX];

        if (!build_file_path(
            path,
            sizeof(path),
            entry->d_name
        )) {
            continue;
        }

        struct stat st;

        if (stat(path, &st) != 0 ||
            !S_ISREG(st.st_mode)) {
            continue;
        }

        if (used >= JSON_BUFFER_SIZE) {
            break;
        }

        int written = snprintf(
            json + used,
            JSON_BUFFER_SIZE - used,

            "%s{\"name\":\"%s\",\"size\":%ld}",

            first ? "" : ",",
            entry->d_name,
            (long)st.st_size
        );

        if (written < 0 ||
            (size_t)written >= JSON_BUFFER_SIZE - used) {
            break;
        }

        used += (size_t)written;

        first = false;
    }

    closedir(dir);

    if (used < JSON_BUFFER_SIZE) {

        snprintf(
            json + used,
            JSON_BUFFER_SIZE - used,
            "]}"
        );
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    esp_err_t err = httpd_resp_sendstr(req, json);

    free(json);

    return err;
}


/* -------------------------------------------------------
   READ FILE

   GET /api/files/read?name=filename.txt
------------------------------------------------------- */

static esp_err_t file_read_handler(httpd_req_t *req)
{
    char name[FS_NAME_MAX] = {0};

    if (!get_safe_filename(
        req,
        name,
        sizeof(name)
    )) {

        httpd_resp_send_err(
            req,
            HTTPD_400_BAD_REQUEST,
            "Invalid filename"
        );

        return ESP_FAIL;
    }

    char path[FS_PATH_MAX];

    if (!build_file_path(
        path,
        sizeof(path),
        name
    )) {

        httpd_resp_send_err(
            req,
            HTTPD_400_BAD_REQUEST,
            "Invalid path"
        );

        return ESP_FAIL;
    }

    FILE *file = fopen(path, "rb");

    if (file == NULL) {

        httpd_resp_send_err(
            req,
            HTTPD_404_NOT_FOUND,
            "File not found"
        );

        return ESP_FAIL;
    }

    fseek(file, 0, SEEK_END);

    long size = ftell(file);

    rewind(file);

    if (size < 0 || size > FS_MAX_FILE_SIZE) {

        fclose(file);

        httpd_resp_set_status(
            req,
            "413 Payload Too Large"
        );

        httpd_resp_sendstr(
            req,
            "File exceeds 8 KB limit"
        );

        return ESP_FAIL;
    }

    char *content = calloc(
        1,
        (size_t)size + 1
    );

    if (content == NULL) {

        fclose(file);

        httpd_resp_send_err(
            req,
            HTTPD_500_INTERNAL_SERVER_ERROR,
            "Out of memory"
        );

        return ESP_ERR_NO_MEM;
    }

    size_t read_count = fread(
        content,
        1,
        (size_t)size,
        file
    );

    fclose(file);

    httpd_resp_set_type(
        req,
        "text/plain; charset=utf-8"
    );

    esp_err_t err = httpd_resp_send(
        req,
        content,
        (ssize_t)read_count
    );

    free(content);

    return err;
}


/* -------------------------------------------------------
   CREATE / WRITE FILE

   POST /api/files/write?name=filename.txt
------------------------------------------------------- */

static esp_err_t file_write_handler(httpd_req_t *req)
{
    char name[FS_NAME_MAX] = {0};

    if (!get_safe_filename(
        req,
        name,
        sizeof(name)
    )) {

        httpd_resp_send_err(
            req,
            HTTPD_400_BAD_REQUEST,
            "Invalid filename"
        );

        return ESP_FAIL;
    }

    if (req->content_len > FS_MAX_FILE_SIZE) {

        httpd_resp_set_status(
            req,
            "413 Payload Too Large"
        );

        httpd_resp_sendstr(
            req,
            "Maximum file size is 8 KB"
        );

        return ESP_FAIL;
    }

    char path[FS_PATH_MAX];

    if (!build_file_path(
        path,
        sizeof(path),
        name
    )) {

        httpd_resp_send_err(
            req,
            HTTPD_400_BAD_REQUEST,
            "Invalid path"
        );

        return ESP_FAIL;
    }

    FILE *file = fopen(path, "wb");

    if (file == NULL) {

        httpd_resp_send_err(
            req,
            HTTPD_500_INTERNAL_SERVER_ERROR,
            "Could not create file"
        );

        return ESP_FAIL;
    }

    char buffer[512];

    int remaining = (int)req->content_len;

    bool failed = false;

    while (remaining > 0) {

        int want =
            remaining > (int)sizeof(buffer)
            ? (int)sizeof(buffer)
            : remaining;

        int got = httpd_req_recv(
            req,
            buffer,
            want
        );

        if (got <= 0) {
            failed = true;
            break;
        }

        if (fwrite(
            buffer,
            1,
            (size_t)got,
            file
        ) != (size_t)got) {

            failed = true;
            break;
        }

        remaining -= got;
    }

    if (fclose(file) != 0) {
        failed = true;
    }

    httpd_resp_set_type(req, "application/json");

    if (failed || remaining != 0) {

        unlink(path);

        httpd_resp_set_status(
            req,
            "500 Internal Server Error"
        );

        return httpd_resp_sendstr(
            req,
            "{\"ok\":false,\"message\":\"Write failed\"}"
        );
    }

    return httpd_resp_sendstr(
        req,
        "{\"ok\":true}"
    );
}


/* -------------------------------------------------------
   DELETE FILE

   POST /api/files/delete?name=filename.txt
------------------------------------------------------- */

static esp_err_t file_delete_handler(httpd_req_t *req)
{
    char name[FS_NAME_MAX] = {0};

    if (!get_safe_filename(
        req,
        name,
        sizeof(name)
    )) {

        httpd_resp_send_err(
            req,
            HTTPD_400_BAD_REQUEST,
            "Invalid filename"
        );

        return ESP_FAIL;
    }

    char path[FS_PATH_MAX];

    if (!build_file_path(
        path,
        sizeof(path),
        name
    )) {

        httpd_resp_send_err(
            req,
            HTTPD_400_BAD_REQUEST,
            "Invalid path"
        );

        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");

    if (unlink(path) != 0) {

        httpd_resp_set_status(
            req,
            "404 Not Found"
        );

        return httpd_resp_sendstr(
            req,
            "{\"ok\":false,\"message\":\"File not found\"}"
        );
    }

    return httpd_resp_sendstr(
        req,
        "{\"ok\":true}"
    );
}


/* -------------------------------------------------------
   START WEB SERVER
------------------------------------------------------- */

esp_err_t web_server_start(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();

    config.server_port = MINIOS_HTTP_PORT;
    config.max_uri_handlers = 16;
    config.stack_size = 10240;

    esp_err_t err = httpd_start(
        &s_server,
        &config
    );

    if (err != ESP_OK) {

        ESP_LOGE(
            TAG,
            "Could not start HTTP server: %s",
            esp_err_to_name(err)
        );

        return err;
    }

    const httpd_uri_t routes[] = {

        {
            .uri = "/",
            .method = HTTP_GET,
            .handler = index_handler
        },

        {
            .uri = "/style.css",
            .method = HTTP_GET,
            .handler = css_handler
        },

        {
            .uri = "/app.js",
            .method = HTTP_GET,
            .handler = js_handler
        },

        {
            .uri = "/api/processes",
            .method = HTTP_GET,
            .handler = processes_handler
        },

        {
            .uri = "/api/system/info",
            .method = HTTP_GET,
            .handler = system_info_handler
        },

        {
            .uri = "/api/process/control",
            .method = HTTP_POST,
            .handler = control_handler
        },

        {
            .uri = "/api/files",
            .method = HTTP_GET,
            .handler = files_list_handler
        },

        {
            .uri = "/api/files/read",
            .method = HTTP_GET,
            .handler = file_read_handler
        },

        {
            .uri = "/api/files/write",
            .method = HTTP_POST,
            .handler = file_write_handler
        },

        {
            .uri = "/api/files/delete",
            .method = HTTP_POST,
            .handler = file_delete_handler
        }
    };

    for (
        size_t i = 0;
        i < sizeof(routes) / sizeof(routes[0]);
        i++
    ) {

        err = httpd_register_uri_handler(
            s_server,
            &routes[i]
        );

        if (err != ESP_OK) {

            ESP_LOGE(
                TAG,
                "Failed to register URI: %s",
                routes[i].uri
            );

            httpd_stop(s_server);

            s_server = NULL;

            return err;
        }
    }

    ESP_LOGI(
        TAG,
        "HTTP server started on port %d",
        MINIOS_HTTP_PORT
    );

    return ESP_OK;
}
