/**
 * @file simple_monitor.h
 * @brief Simple system monitor for ESP32 - Single line logging for RAM% and CPU%
 * @author Your Name
 * @date 2024
 */

#ifndef SIMPLE_MONITOR_H
#define SIMPLE_MONITOR_H

#ifdef __cplusplus
extern "C" {
#endif

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/**
 * @brief Start the system monitor task
 * 
 * This function creates a task that logs system information (RAM usage and CPU usage)
 * once per second to the ESP logger. The monitor runs on core 0 with low priority.
 * 
 * @note The monitor will:
 *       - Display RAM usage percentage
 *       - Display CPU usage percentage for both cores (Core 0 and Core 1)
 *       - Display free heap in KB
 *       - Log warnings if usage exceeds thresholds (RAM > 85%, CPU > 90%)
 *       - Delay for 2 seconds on startup for system stabilization
 * 
 * @warning The monitor task has a stack size of 2048 bytes and priority 1.
 *          It allocates memory temporarily for task status information.
 */
void start_simple_monitor(void);

#ifdef __cplusplus
}
#endif

#endif /* SIMPLE_MONITOR_H */