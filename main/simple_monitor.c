/*
 * SIMPLE SYSTEM MONITOR - FIXED VERSION
 * Chỉ in 1 dòng log mỗi giây: RAM% và CPU%
 */

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "esp_log.h"
#include "esp_heap_caps.h"

#define MONITOR_TAG "MON"
#define CPU_CORE_COUNT 2

// Biến lưu trạng thái trước đó cho TỪNG CORE
typedef struct {
    uint32_t last_idle_time;
    uint32_t last_total_time;
} cpu_core_state_t;

static cpu_core_state_t cpu_states[CPU_CORE_COUNT] = {0};
static size_t total_heap_size = 0;

// Hàm lấy idle task handle cho từng core
static TaskHandle_t get_idle_task_handle_for_core(int core_id) {
    char task_name[16];
    snprintf(task_name, sizeof(task_name), "IDLE%d", core_id);
    
    // Tìm task theo tên (FreeRTOS không có API trực tiếp)
    UBaseType_t task_count = uxTaskGetNumberOfTasks();
    TaskStatus_t *task_array = pvPortMalloc(task_count * sizeof(TaskStatus_t));
    TaskHandle_t idle_handle = NULL;
    
    if (task_array != NULL) {
        uint32_t total_runtime;
        task_count = uxTaskGetSystemState(task_array, task_count, &total_runtime);
        
        for (int i = 0; i < task_count; i++) {
            if (strncmp(task_array[i].pcTaskName, "IDLE", 4) == 0) {
                // Kiểm tra core ID qua thuộc tính xCoreID (nếu có)
                // Hoặc dựa vào tên task
                if (strcmp(task_array[i].pcTaskName, "IDLE0") == 0 && core_id == 0) {
                    idle_handle = task_array[i].xHandle;
                    break;
                } else if (strcmp(task_array[i].pcTaskName, "IDLE1") == 0 && core_id == 1) {
                    idle_handle = task_array[i].xHandle;
                    break;
                }
            }
        }
        vPortFree(task_array);
    }
    return idle_handle;
}

void simple_monitor_task(void *arg)
{
    // Lấy tổng heap size 1 lần
    total_heap_size = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
    
    ESP_LOGI(MONITOR_TAG, "Monitor started - Total RAM: %zu KB", total_heap_size / 1024);
    
    // Lấy idle task handles
    TaskHandle_t idle_handles[CPU_CORE_COUNT];
    for (int core = 0; core < CPU_CORE_COUNT; core++) {
        idle_handles[core] = get_idle_task_handle_for_core(core);
        if (idle_handles[core] == NULL) {
            ESP_LOGW(MONITOR_TAG, "Cannot find IDLE task for core %d", core);
        }
    }
    
    // Đợi 2 giây để hệ thống ổn định
    vTaskDelay(2000 / portTICK_PERIOD_MS);
    
    for (;;) {
        // 1. TÍNH RAM %
        size_t free_heap = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        uint32_t ram_used_percent = ((total_heap_size - free_heap) * 100) / total_heap_size;
        
        // 2. TÍNH CPU % CHO TỪNG CORE VÀ TỔNG
        uint32_t cpu_percent[CPU_CORE_COUNT] = {0};
        uint32_t cpu_total_percent = 0;
        
        UBaseType_t task_count = uxTaskGetNumberOfTasks();
        TaskStatus_t *task_array = pvPortMalloc(task_count * sizeof(TaskStatus_t));
        
        if (task_array != NULL) {
            uint32_t total_runtime;
            task_count = uxTaskGetSystemState(task_array, task_count, &total_runtime);
            
            // Tìm runtime của idle tasks cho từng core
            uint32_t idle_time[CPU_CORE_COUNT] = {0};
            
            for (int i = 0; i < task_count; i++) {
                for (int core = 0; core < CPU_CORE_COUNT; core++) {
                    if (idle_handles[core] && task_array[i].xHandle == idle_handles[core]) {
                        idle_time[core] = task_array[i].ulRunTimeCounter;
                        break;
                    }
                }
            }
            
            // Tính % CPU cho từng core
            for (int core = 0; core < CPU_CORE_COUNT; core++) {
                if (cpu_states[core].last_total_time > 0 && idle_handles[core]) {
                    uint32_t total_delta = total_runtime - cpu_states[core].last_total_time;
                    uint32_t idle_delta = idle_time[core] - cpu_states[core].last_idle_time;
                    
                    if (total_delta > 0) {
                        // CPU% = 100 - (thời gian idle/thời gian tổng * 100)
                        cpu_percent[core] = 100 - ((idle_delta * 100) / total_delta);
                        
                        // Đảm bảo trong khoảng 0-100%
                        if (cpu_percent[core] > 100) cpu_percent[core] = 100;
                    }
                }
                
                // Lưu trạng thái cho lần sau
                cpu_states[core].last_idle_time = idle_time[core];
                cpu_states[core].last_total_time = total_runtime;
            }
            
            // Tính CPU tổng (trung bình 2 core)
            if (cpu_percent[0] > 0 || cpu_percent[1] > 0) {
                cpu_total_percent = (cpu_percent[0] + cpu_percent[1]) / 2;
            }
            
            vPortFree(task_array);
        }
        
        // 3. IN LOG - HIỂN THỊ CẢ TỪNG CORE VÀ TỔNG
        ESP_LOGI(MONITOR_TAG, "RAM: %2d%% | CPU0: %2d%% | CPU1: %2d%% | Total: %2d%% | Free: %zu KB",
                 ram_used_percent, cpu_percent[0], cpu_percent[1], cpu_total_percent, free_heap / 1024);
        
        // Cảnh báo nếu quá cao
        if (ram_used_percent > 85) {
            ESP_LOGW(MONITOR_TAG, "⚠️  HIGH RAM USAGE!");
        }
        if (cpu_total_percent > 90) {
            ESP_LOGW(MONITOR_TAG, "⚠️  HIGH CPU USAGE!");
        }
        
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }
}

/*******************************
 * KHỞI ĐỘNG MONITOR
 ******************************/
void start_simple_monitor(void)
{
    xTaskCreatePinnedToCore(
        simple_monitor_task,
        "Monitor",
        4096,           // Stack size
        NULL,
        1,              // Priority thấp
        NULL,
        0               // Core 0
    );
}