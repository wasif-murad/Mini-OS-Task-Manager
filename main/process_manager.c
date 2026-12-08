
#include "process_manager.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_timer.h"

#define MAX_PROCESSES          8
#define DEMO_STACK_WORDS       3072
#define DEMO_DELAY_MS          1000
#define CPU_SAMPLE_INTERVAL_US 1000000LL

static const char *TAG = "MiniOS_PROC";

typedef struct {
    minios_process_info_t info;
    TaskHandle_t handle;
    bool active;
    bool stop_requested;
    bool suspended_requested;
    uint32_t counter;

    uint64_t previous_runtime;
    bool runtime_initialized;
} process_entry_t;

static process_entry_t s_processes[MAX_PROCESSES];

static SemaphoreHandle_t s_lock;
static bool s_initialized;

/* Total and per-core idle runtime baselines */
static uint64_t s_previous_total_runtime;
static uint64_t s_previous_idle_runtime[2];

/* CPU initialization and sampling */
static bool s_cpu_initialized;
static int64_t s_last_cpu_sample_us = 0;

/* CPU usage values */
static float s_overall_cpu_usage;
static float s_cpu_core_usage[2];
static float s_cpu_average;
static float s_cpu_peak;

/* Average calculation */
static double s_cpu_usage_sum;
static uint64_t s_cpu_sample_count;


/* -------------------------------------------------------
   HELPER: CLAMP CPU PERCENTAGE
------------------------------------------------------- */

static float clamp_cpu_usage(double value)
{
    if (value < 0.0) {
        return 0.0f;
    }

    if (value > 100.0) {
        return 100.0f;
    }

    return (float)value;
}


/* -------------------------------------------------------
   CPU RUNTIME STATISTICS
------------------------------------------------------- */

static void update_cpu_statistics(void)
{
#if CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS

    int64_t current_time = esp_timer_get_time();

    /*
     * Sample once per second.
     */
    if (s_cpu_initialized &&
        (current_time - s_last_cpu_sample_us) <
        CPU_SAMPLE_INTERVAL_US) {
        return;
    }

    s_last_cpu_sample_us = current_time;

    UBaseType_t task_count = uxTaskGetNumberOfTasks();

    if (task_count == 0) {
        return;
    }

    TaskStatus_t *tasks =
        calloc(task_count, sizeof(TaskStatus_t));

    if (tasks == NULL) {
        ESP_LOGE(TAG, "Unable to allocate task statistics memory");
        return;
    }

    configRUN_TIME_COUNTER_TYPE total_runtime = 0;

    UBaseType_t actual_count = uxTaskGetSystemState(
        tasks,
        task_count,
        &total_runtime
    );

    if (actual_count == 0) {
        free(tasks);
        return;
    }

    uint64_t idle_runtime[2] = {0, 0};

    bool idle_found[2] = {false, false};

    /*
     * Find the idle-task runtime for each core.
     *
     * ESP32 dual-core task names:
     * IDLE0 = Core 0
     * IDLE1 = Core 1
     */
    for (UBaseType_t i = 0; i < actual_count; i++) {

        const char *task_name = tasks[i].pcTaskName;

        if (strcmp(task_name, "IDLE0") == 0) {

            idle_runtime[0] =
                (uint64_t)tasks[i].ulRunTimeCounter;

            idle_found[0] = true;
        }

        else if (strcmp(task_name, "IDLE1") == 0) {

            idle_runtime[1] =
                (uint64_t)tasks[i].ulRunTimeCounter;

            idle_found[1] = true;
        }
    }

#if CONFIG_FREERTOS_UNICORE
    idle_found[1] = true;
    idle_runtime[1] = 0;
#endif

    uint64_t current_total =
        (uint64_t)total_runtime;

    /*
     * First measurement establishes a baseline.
     */
    if (!s_cpu_initialized ||
        current_total <= s_previous_total_runtime) {

        s_previous_total_runtime = current_total;

        s_previous_idle_runtime[0] = idle_runtime[0];
        s_previous_idle_runtime[1] = idle_runtime[1];

        s_cpu_initialized = true;

        s_overall_cpu_usage = 0.0f;
        s_cpu_core_usage[0] = 0.0f;
        s_cpu_core_usage[1] = 0.0f;

        s_cpu_average = 0.0f;
        s_cpu_peak = 0.0f;

        s_cpu_usage_sum = 0.0;
        s_cpu_sample_count = 0;

        if (xSemaphoreTake(s_lock, portMAX_DELAY) == pdTRUE) {

            for (size_t i = 0; i < MAX_PROCESSES; i++) {

                s_processes[i].runtime_initialized = false;
                s_processes[i].info.cpu_usage = 0.0f;
            }

            xSemaphoreGive(s_lock);
        }

        ESP_LOGI(
            TAG,
            "CPU baseline initialized: Total=%llu "
            "IDLE0=%llu IDLE1=%llu",
            (unsigned long long)current_total,
            (unsigned long long)idle_runtime[0],
            (unsigned long long)idle_runtime[1]
        );

        free(tasks);
        return;
    }

    /*
     * Calculate elapsed runtime.
     */
    uint64_t total_delta =
        current_total - s_previous_total_runtime;

    uint64_t idle_delta[2] = {0, 0};

    for (unsigned int core = 0; core < 2; core++) {

        if (idle_runtime[core] >=
            s_previous_idle_runtime[core]) {

            idle_delta[core] =
                idle_runtime[core] -
                s_previous_idle_runtime[core];
        }
    }

    /*
     * Update baselines.
     */
    s_previous_total_runtime = current_total;

    s_previous_idle_runtime[0] = idle_runtime[0];
    s_previous_idle_runtime[1] = idle_runtime[1];

    if (total_delta == 0) {
        free(tasks);
        return;
    }

    /*
     * Calculate individual core utilization.
     */
    float core_usage[2] = {0.0f, 0.0f};

    for (unsigned int core = 0; core < 2; core++) {

        if (!idle_found[core]) {

            ESP_LOGW(
                TAG,
                "Idle task for Core %u was not found",
                core
            );

            free(tasks);
            return;
        }

        double idle_percent =
            ((double)idle_delta[core] /
             (double)total_delta) * 100.0;

        if (idle_percent > 100.0) {
            idle_percent = 100.0;
        }

        if (idle_percent < 0.0) {
            idle_percent = 0.0;
        }

        core_usage[core] =
            clamp_cpu_usage(100.0 - idle_percent);
    }

#if CONFIG_FREERTOS_UNICORE
    core_usage[1] = 0.0f;

    float overall = core_usage[0];
#else
    /*
     * Overall utilization is the average of both cores.
     */
    float overall =
        (core_usage[0] + core_usage[1]) / 2.0f;
#endif

    overall = clamp_cpu_usage(overall);

    /*
     * Update average and peak CPU usage.
     */
    s_cpu_usage_sum += (double)overall;
    s_cpu_sample_count++;

    s_cpu_average = clamp_cpu_usage(
        s_cpu_usage_sum / (double)s_cpu_sample_count
    );

    if (overall > s_cpu_peak) {
        s_cpu_peak = overall;
    }

    /*
     * Save current measurements.
     */
    s_cpu_core_usage[0] = core_usage[0];
    s_cpu_core_usage[1] = core_usage[1];

    s_overall_cpu_usage = overall;

    /*
     * Diagnostic log.
     */
    ESP_LOGI(
        TAG,
        "CPU: Overall=%.2f%% Core0=%.2f%% Core1=%.2f%% "
        "Average=%.2f%% Peak=%.2f%%",
        overall,
        core_usage[0],
        core_usage[1],
        s_cpu_average,
        s_cpu_peak
    );

    /*
     * Update individual process CPU usage.
     */
    if (xSemaphoreTake(s_lock, portMAX_DELAY) == pdTRUE) {

        for (size_t p = 0; p < MAX_PROCESSES; p++) {

            process_entry_t *entry = &s_processes[p];

            if (!entry->active || entry->handle == NULL) {

                entry->info.cpu_usage = 0.0f;
                entry->runtime_initialized = false;

                continue;
            }

            uint64_t current_process_runtime = 0;
            bool found = false;

            for (UBaseType_t t = 0; t < actual_count; t++) {

                if (tasks[t].xHandle == entry->handle) {

                    current_process_runtime =
                        (uint64_t)tasks[t].ulRunTimeCounter;

                    found = true;
                    break;
                }
            }

            if (!found) {

                entry->info.cpu_usage = 0.0f;
                entry->runtime_initialized = false;

                continue;
            }

            if (entry->runtime_initialized &&
                current_process_runtime >= entry->previous_runtime) {

                uint64_t process_delta =
                    current_process_runtime -
                    entry->previous_runtime;

                double percentage =
                    ((double)process_delta /
                     (double)total_delta) * 100.0;

                entry->info.cpu_usage =
                    clamp_cpu_usage(percentage);

            } else {

                entry->info.cpu_usage = 0.0f;
            }

            entry->previous_runtime =
                current_process_runtime;

            entry->runtime_initialized = true;
        }

        xSemaphoreGive(s_lock);
    }

    free(tasks);

#else

    ESP_LOGW(
        TAG,
        "FreeRTOS runtime statistics are disabled"
    );

#endif
}


/* -------------------------------------------------------
   GET OVERALL CPU USAGE
------------------------------------------------------- */

float process_manager_get_cpu_usage(void)
{
    if (!s_initialized) {
        return 0.0f;
    }

    update_cpu_statistics();

    float usage = 0.0f;

    if (xSemaphoreTake(s_lock, portMAX_DELAY) == pdTRUE) {

        usage = s_overall_cpu_usage;

        xSemaphoreGive(s_lock);
    }

    return usage;
}


/* -------------------------------------------------------
   GET INDIVIDUAL CORE CPU USAGE
------------------------------------------------------- */

float process_manager_get_cpu_core_usage(unsigned int core)
{
    if (!s_initialized || core > 1) {
        return 0.0f;
    }

    update_cpu_statistics();

    float usage = 0.0f;

    if (xSemaphoreTake(s_lock, portMAX_DELAY) == pdTRUE) {

        usage = s_cpu_core_usage[core];

        xSemaphoreGive(s_lock);
    }

    return usage;
}


/* -------------------------------------------------------
   GET AVERAGE CPU USAGE
------------------------------------------------------- */

float process_manager_get_cpu_average(void)
{
    if (!s_initialized) {
        return 0.0f;
    }

    update_cpu_statistics();

    float usage = 0.0f;

    if (xSemaphoreTake(s_lock, portMAX_DELAY) == pdTRUE) {

        usage = s_cpu_average;

        xSemaphoreGive(s_lock);
    }

    return usage;
}


/* -------------------------------------------------------
   GET PEAK CPU USAGE
------------------------------------------------------- */

float process_manager_get_cpu_peak(void)
{
    if (!s_initialized) {
        return 0.0f;
    }

    update_cpu_statistics();

    float usage = 0.0f;

    if (xSemaphoreTake(s_lock, portMAX_DELAY) == pdTRUE) {

        usage = s_cpu_peak;

        xSemaphoreGive(s_lock);
    }

    return usage;
}


/* -------------------------------------------------------
   DEMO APPLICATION TASK
------------------------------------------------------- */

static void demo_application_task(void *arg)
{
    process_entry_t *entry =
        (process_entry_t *)arg;

    for (;;) {

        if (xSemaphoreTake(s_lock, portMAX_DELAY) == pdTRUE) {

            bool stop = entry->stop_requested;
            bool suspended = entry->suspended_requested;

            if (!stop && !suspended) {

                entry->info.state = MINIOS_PROC_RUNNING;
                entry->counter++;
            }

            xSemaphoreGive(s_lock);

            if (stop) {
                break;
            }

            if (suspended) {

                ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

                continue;
            }
        }

        ESP_LOGI(
            TAG,
            "%s is active. Counter: %lu",
            entry->info.name,
            (unsigned long)entry->counter
        );

        vTaskDelay(pdMS_TO_TICKS(DEMO_DELAY_MS));
    }

    if (xSemaphoreTake(s_lock, portMAX_DELAY) == pdTRUE) {

        entry->active = false;
        entry->handle = NULL;
        entry->info.state = MINIOS_PROC_STOPPING;
        entry->info.cpu_usage = 0.0f;

        xSemaphoreGive(s_lock);
    }

    ESP_LOGI(TAG, "%s stopped", entry->info.name);

    vTaskDelete(NULL);
}


/* -------------------------------------------------------
   ADD DEMO PROCESS
------------------------------------------------------- */

static esp_err_t add_demo_process(
    uint32_t id,
    const char *name,
    UBaseType_t priority,
    bool protected_task)
{
    process_entry_t *entry = NULL;

    if (xSemaphoreTake(s_lock, portMAX_DELAY) != pdTRUE) {
        return ESP_FAIL;
    }

    for (size_t i = 0; i < MAX_PROCESSES; i++) {

        if (!s_processes[i].active &&
            s_processes[i].handle == NULL) {

            entry = &s_processes[i];

            memset(entry, 0, sizeof(*entry));

            entry->info.id = id;

            strlcpy(
                entry->info.name,
                name,
                sizeof(entry->info.name)
            );

            entry->info.priority = priority;
            entry->info.state = MINIOS_PROC_RUNNING;
            entry->info.protected_task = protected_task;
            entry->active = true;

            break;
        }
    }

    xSemaphoreGive(s_lock);

    if (entry == NULL) {
        return ESP_ERR_NO_MEM;
    }

    BaseType_t created = xTaskCreate(
        demo_application_task,
        name,
        DEMO_STACK_WORDS,
        entry,
        priority,
        &entry->handle
    );

    if (created != pdPASS) {

        if (xSemaphoreTake(s_lock, portMAX_DELAY) == pdTRUE) {

            entry->active = false;
            entry->handle = NULL;

            xSemaphoreGive(s_lock);
        }

        return ESP_ERR_NO_MEM;
    }

    return ESP_OK;
}


/* -------------------------------------------------------
   INITIALIZATION
------------------------------------------------------- */

esp_err_t process_manager_init(void)
{
    if (s_initialized) {
        return ESP_OK;
    }

    memset(s_processes, 0, sizeof(s_processes));

    s_lock = xSemaphoreCreateMutex();

    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    s_initialized = true;

    ESP_LOGI(TAG, "Process manager initialized");

    return ESP_OK;
}


/* -------------------------------------------------------
   START DEMO APPLICATIONS
------------------------------------------------------- */

esp_err_t process_manager_start_demo_apps(void)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err;

    err = add_demo_process(1, "System Monitor", 3, true);
    if (err != ESP_OK) return err;

    err = add_demo_process(2, "Calculator", 2, false);
    if (err != ESP_OK) return err;

    err = add_demo_process(3, "File Manager", 2, false);
    if (err != ESP_OK) return err;

    return ESP_OK;
}


/* -------------------------------------------------------
   PROCESS SNAPSHOT
------------------------------------------------------- */

size_t process_manager_get_snapshot(
    minios_process_info_t *out,
    size_t capacity)
{
    if (!s_initialized ||
        out == NULL ||
        capacity == 0) {
        return 0;
    }

    update_cpu_statistics();

    size_t count = 0;

    if (xSemaphoreTake(s_lock, portMAX_DELAY) != pdTRUE) {
        return 0;
    }

    for (size_t i = 0;
         i < MAX_PROCESSES && count < capacity;
         i++) {

        if (s_processes[i].active) {

            process_entry_t *entry = &s_processes[i];

            out[count] = entry->info;

            if (entry->handle != NULL) {

                out[count].stack_high_water_bytes =
                    (uint32_t)(
                        uxTaskGetStackHighWaterMark(entry->handle)
                        * sizeof(StackType_t)
                    );
            }

            count++;
        }
    }

    xSemaphoreGive(s_lock);

    return count;
}


/* -------------------------------------------------------
   PROCESS CONTROL
------------------------------------------------------- */

esp_err_t process_manager_control(
    uint32_t id,
    const char *action)
{
    if (!s_initialized || action == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    process_entry_t *entry = NULL;
    TaskHandle_t handle = NULL;

    if (xSemaphoreTake(s_lock, portMAX_DELAY) != pdTRUE) {
        return ESP_FAIL;
    }

    for (size_t i = 0; i < MAX_PROCESSES; i++) {

        if (s_processes[i].active &&
            s_processes[i].info.id == id) {

            entry = &s_processes[i];
            break;
        }
    }

    if (entry == NULL) {

        xSemaphoreGive(s_lock);

        return ESP_ERR_NOT_FOUND;
    }

    if (entry->info.protected_task) {

        xSemaphoreGive(s_lock);

        return ESP_ERR_INVALID_STATE;
    }

    handle = entry->handle;

    if (strcmp(action, "suspend") == 0) {

        if (handle == NULL ||
            entry->info.state == MINIOS_PROC_SUSPENDED) {

            xSemaphoreGive(s_lock);

            return ESP_ERR_INVALID_STATE;
        }

        entry->suspended_requested = true;
        entry->info.state = MINIOS_PROC_SUSPENDED;

        xSemaphoreGive(s_lock);

        return ESP_OK;
    }

    if (strcmp(action, "resume") == 0) {

        if (handle == NULL ||
            entry->info.state != MINIOS_PROC_SUSPENDED) {

            xSemaphoreGive(s_lock);

            return ESP_ERR_INVALID_STATE;
        }

        entry->suspended_requested = false;
        entry->info.state = MINIOS_PROC_RUNNING;

        xSemaphoreGive(s_lock);

        xTaskNotifyGive(handle);

        return ESP_OK;
    }

    if (strcmp(action, "terminate") == 0) {

        if (handle == NULL) {

            xSemaphoreGive(s_lock);

            return ESP_ERR_INVALID_STATE;
        }

        entry->stop_requested = true;
        entry->suspended_requested = false;
        entry->info.state = MINIOS_PROC_STOPPING;

        xSemaphoreGive(s_lock);

        xTaskNotifyGive(handle);

        return ESP_OK;
    }

    xSemaphoreGive(s_lock);

    return ESP_ERR_INVALID_ARG;
}


/* -------------------------------------------------------
   PROCESS COUNT
------------------------------------------------------- */

size_t process_manager_count(void)
{
    if (!s_initialized) {
        return 0;
    }

    size_t count = 0;

    if (xSemaphoreTake(s_lock, portMAX_DELAY) == pdTRUE) {

        for (size_t i = 0; i < MAX_PROCESSES; i++) {

            if (s_processes[i].active) {
                count++;
            }
        }

        xSemaphoreGive(s_lock);
    }

    return count;
}


/* -------------------------------------------------------
   GET CPU CORE COUNT
------------------------------------------------------- */

uint32_t process_manager_get_core_count(void)
{
#if CONFIG_FREERTOS_UNICORE
    return 1;
#else
    return 2;
#endif
}
