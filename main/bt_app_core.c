/*
 * Clean & Stable Core for Music Playback
 * Full Implementation (Fixed Linker Error)
 */
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>
#include <stdlib.h> // Cần thiết cho malloc/free
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "bt_app_core.h"
#include "bt_app_av.h"
#include "freertos/ringbuf.h"

#ifdef CONFIG_EXAMPLE_A2DP_SINK_OUTPUT_INTERNAL_DAC
#include "driver/dac_continuous.h"
#else
#include "driver/i2s_std.h"
#endif

#define RINGBUF_HIGHEST_WATER_LEVEL    (32 * 1024) 

/*******************************
 * STATIC FUNCTION DECLARATIONS
 ******************************/
static void bt_app_task_handler(void *arg);
static void bt_i2s_task_handler(void *arg);
static bool bt_app_send_msg(bt_app_msg_t *msg);
static void bt_app_work_dispatched(bt_app_msg_t *msg);

/*******************************
 * STATIC VARIABLE DEFINITIONS
 ******************************/
static QueueHandle_t s_bt_app_task_queue = NULL;
static TaskHandle_t s_bt_app_task_handle = NULL;
static TaskHandle_t s_bt_i2s_task_handle = NULL;
static RingbufHandle_t s_ringbuf_i2s = NULL;

// Bảng tính Volume Float
static float volume_loga[128] = {
    0.0f, 2.088e-06f, 1.35678e-05f, 4.05469e-05f, 8.81641e-05f, 0.000161046f, 0.000263474f, 0.00039948f, 
    0.000572892f, 0.000787381f, 0.00104648f, 0.0013536f, 0.00171206f, 0.00212509f, 0.00259583f, 0.00312735f, 
    0.00372266f, 0.00438472f, 0.00511641f, 0.00592059f, 0.00680003f, 0.0077575f, 0.00879572f, 0.00991734f, 
    0.011125f, 0.0124213f, 0.0138089f, 0.0152902f, 0.0168677f, 0.018544f, 0.0203216f, 0.0222027f, 
    0.0241899f, 0.0262856f, 0.028492f, 0.0308116f, 0.0332466f, 0.0357993f, 0.0384721f, 0.0412671f, 
    0.0441867f, 0.0472331f, 0.0504084f, 0.0537149f, 0.0571547f, 0.0607301f, 0.0644431f, 0.0682958f, 
    0.0722905f, 0.0764292f, 0.080714f, 0.085147f, 0.0897303f, 0.0944658f, 0.0993558f, 0.104402f, 
    0.109607f, 0.114972f, 0.1205f, 0.126192f, 0.13205f, 0.138077f, 0.144274f, 0.150643f, 
    0.157187f, 0.163906f, 0.170804f, 0.177882f, 0.185142f, 0.192585f, 0.200214f, 0.208031f, 
    0.216037f, 0.224234f, 0.232625f, 0.24121f, 0.249992f, 0.258973f, 0.268155f, 0.277538f, 
    0.287126f, 0.29692f, 0.306922f, 0.317133f, 0.327555f, 0.33819f, 0.34904f, 0.360107f, 
    0.371393f, 0.382898f, 0.394625f, 0.406576f, 0.418752f, 0.431156f, 0.443788f, 0.45665f, 
    0.469745f, 0.483074f, 0.496638f, 0.51044f, 0.524481f, 0.538763f, 0.553287f, 0.568055f, 
    0.583069f, 0.59833f, 0.613841f, 0.629602f, 0.645616f, 0.661883f, 0.678407f, 0.695188f, 
    0.712227f, 0.729528f, 0.74709f, 0.764917f, 0.783009f, 0.801368f, 0.819995f, 0.838893f, 
    0.858063f, 0.877507f, 0.897225f, 0.917221f, 0.937494f, 0.958047f, 0.978882f, 1.0f
};

/*********************************
 * EXTERNAL VARIABLES
 ********************************/
#ifndef CONFIG_EXAMPLE_A2DP_SINK_OUTPUT_INTERNAL_DAC
extern i2s_chan_handle_t tx_chan;
#else
extern dac_continuous_handle_t tx_chan;
#endif

/*******************************
 * IMPLEMENTATION
 ******************************/

static bool bt_app_send_msg(bt_app_msg_t *msg)
{
    if (msg == NULL) return false;
    if (xQueueSend(s_bt_app_task_queue, msg, 10 / portTICK_PERIOD_MS) != pdTRUE) {
        ESP_LOGE(BT_APP_CORE_TAG, "%s xQueue send failed", __func__);
        return false;
    }
    return true;
}

static void bt_app_work_dispatched(bt_app_msg_t *msg)
{
    if (msg->cb) msg->cb(msg->event, msg->param);
}

static void bt_app_task_handler(void *arg)
{
    bt_app_msg_t msg;
    for (;;) {
        if (pdTRUE == xQueueReceive(s_bt_app_task_queue, &msg, (TickType_t)portMAX_DELAY)) {
            switch (msg.sig) {
            case BT_APP_SIG_WORK_DISPATCH:
                bt_app_work_dispatched(&msg);
                break;
            default:
                ESP_LOGW(BT_APP_CORE_TAG, "%s, unhandled signal: %d", __func__, msg.sig);
                break;
            }
            if (msg.param) free(msg.param);
        }
    }
}

static void bt_i2s_task_handler(void *arg)
{
    uint8_t *data = NULL;
    size_t item_size = 0;
    const size_t item_size_upto = 512 * 4; 
    size_t bytes_written = 0;

    static float f_data[512 * 4];
    static int32_t int32_data[512 * 4];
    
    // Biến lưu giá trị max hiện tại (dùng static để không bị reset khi lặp task)
    static float current_max_peak = 0.0f;

    for (;;) {
        item_size = 0;
        data = (uint8_t *)xRingbufferReceiveUpTo(s_ringbuf_i2s, &item_size, (TickType_t)pdMS_TO_TICKS(50), item_size_upto);

        if (item_size == 0 || data == NULL) {
            continue; 
        }

        uint8_t volume = bt_app_get_volume();
        int16_t *int16_data = (int16_t *)data;
        size_t sample_count = item_size / 2;

        bool found_new_max = false;

        for (size_t i = 0; i < sample_count; i++) {
            // 1. Chuyển đổi sang float và áp dụng volume
            f_data[i] = ((float)int16_data[i] / 32768.0f) * volume_loga[volume];

            // 2. Kiểm tra giá trị Max mới (dùng trị tuyệt đối để lấy biên độ đỉnh)
            float abs_val = fabsf(f_data[i]);
            if (abs_val > current_max_peak) {
                current_max_peak = abs_val;
                found_new_max = true;
            }

            // 3. Convert sang int32 cho I2S
            int32_data[i] = (int32_t)(f_data[i] * 1247483647.0f); 
        }

        // In log nếu tìm thấy đỉnh mới
        if (found_new_max) {
            printf("New Peak Detected: %.4f\n", current_max_peak);
        }

        // 4. Ghi ra I2S
        #ifdef CONFIG_EXAMPLE_A2DP_SINK_OUTPUT_INTERNAL_DAC
            dac_continuous_write(tx_chan, data, item_size, &bytes_written, -1);
        #else
            i2s_channel_write(tx_chan, (uint8_t *)int32_data, item_size * 2, &bytes_written, portMAX_DELAY);
        #endif

        vRingbufferReturnItem(s_ringbuf_i2s, (void *)data);
    }
}

bool bt_app_work_dispatch(bt_app_cb_t p_cback, uint16_t event, void *p_params, int param_len, bt_app_copy_cb_t p_copy_cback)
{
    ESP_LOGD(BT_APP_CORE_TAG, "%s event: 0x%x, param len: %d", __func__, event, param_len);

    bt_app_msg_t msg;
    memset(&msg, 0, sizeof(bt_app_msg_t));

    msg.sig = BT_APP_SIG_WORK_DISPATCH;
    msg.event = event;
    msg.cb = p_cback;

    if (param_len == 0) {
        return bt_app_send_msg(&msg);
    } else if (p_params && param_len > 0) {
        if ((msg.param = malloc(param_len)) != NULL) {
            memcpy(msg.param, p_params, param_len);
            if (p_copy_cback) {
                p_copy_cback(msg.param, p_params, param_len);
            }
            return bt_app_send_msg(&msg);
        }
    }

    return false;
}

void bt_app_task_start_up(void)
{
    s_bt_app_task_queue = xQueueCreate(10, sizeof(bt_app_msg_t));
    xTaskCreate(bt_app_task_handler, "BtAppTask", 3072, NULL, 10, &s_bt_app_task_handle);
}

void bt_app_task_shut_down(void)
{
    if (s_bt_app_task_handle) {
        vTaskDelete(s_bt_app_task_handle);
        s_bt_app_task_handle = NULL;
    }
    if (s_bt_app_task_queue) {
        vQueueDelete(s_bt_app_task_queue);
        s_bt_app_task_queue = NULL;
    }
}

void bt_i2s_task_start_up(void)
{
    // Tạo Ringbuffer 48KB
    if ((s_ringbuf_i2s = xRingbufferCreate(RINGBUF_HIGHEST_WATER_LEVEL, RINGBUF_TYPE_BYTEBUF)) == NULL) {
        ESP_LOGE(BT_APP_CORE_TAG, "%s, ringbuffer create failed", __func__);
        return;
    }
    
    // Tạo Task I2S
    xTaskCreate(bt_i2s_task_handler, "BtI2STask", 8192, NULL, configMAX_PRIORITIES - 3, &s_bt_i2s_task_handle);
}

void bt_i2s_task_shut_down(void)
{
    if (s_bt_i2s_task_handle) {
        vTaskDelete(s_bt_i2s_task_handle);
        s_bt_i2s_task_handle = NULL;
    }
    if (s_ringbuf_i2s) {
        vRingbufferDelete(s_ringbuf_i2s);
        s_ringbuf_i2s = NULL;
    }
}

size_t write_ringbuf(const uint8_t *data, size_t size)
{
    BaseType_t done = xRingbufferSend(s_ringbuf_i2s, (void *)data, size, 0);

    if (!done) {
        ESP_LOGW(BT_APP_CORE_TAG, "Ringbuffer full! Dropped %zu bytes", size);
        return 0;
    }

    return size;
}