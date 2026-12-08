
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"

typedef enum {
    MINIOS_PROC_RUNNING = 0,
    MINIOS_PROC_BLOCKED,
    MINIOS_PROC_SUSPENDED,
    MINIOS_PROC_STOPPING,
    MINIOS_PROC_UNKNOWN
} minios_process_state_t;

typedef struct {
    uint32_t id;
    char name[20];
    uint32_t priority;
    uint32_t stack_high_water_bytes;
    minios_process_state_t state;
    bool protected_task;
    float cpu_usage;
} minios_process_info_t;


/* -------------------------------------------------------
   PROCESS MANAGER
------------------------------------------------------- */

esp_err_t process_manager_init(void);

esp_err_t process_manager_start_demo_apps(void);

size_t process_manager_get_snapshot(
    minios_process_info_t *out,
    size_t capacity
);

esp_err_t process_manager_control(
    uint32_t id,
    const char *action
);

size_t process_manager_count(void);


/* -------------------------------------------------------
   CPU MONITORING
------------------------------------------------------- */

/* Overall CPU utilization across enabled cores */
float process_manager_get_cpu_usage(void);

/* Individual CPU core utilization: core 0 or core 1 */
float process_manager_get_cpu_core_usage(unsigned int core);

/* Average CPU utilization */
float process_manager_get_cpu_average(void);

/* Peak CPU utilization */
float process_manager_get_cpu_peak(void);

/* Number of enabled CPU cores */
uint32_t process_manager_get_core_count(void);
