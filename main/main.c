/*
 * Simplified A2DP Sink with Auto-Reconnect + LED & Button
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "esp_system.h"
#include "esp_log.h"
#include "hal/gpio_types.h"
#include "driver/gpio.h"

#include "simple_monitor.h"
#include "esp_bt.h"
#include "bt_app_core.h"
#include "bt_app_av.h"
#include "esp_bt_main.h"
#include "esp_bt_device.h"
#include "esp_gap_bt_api.h"
#include "esp_a2dp_api.h"
#include "esp_avrc_api.h"

/* device name */
static const char local_device_name[] = CONFIG_EXAMPLE_LOCAL_DEVICE_NAME;

/* GPIO pins */
#define LED_GPIO        2
#define BUTTON_GPIO     4

/* Button long press threshold (5 seconds) */
#define BUTTON_LONG_PRESS_MS    5000

/* NVS key for storing last connected device */
#define NVS_NAMESPACE "bt_storage"
#define NVS_KEY_LAST_BDA "last_bda"

/* event for stack up */
enum {
    BT_APP_EVT_STACK_UP = 0,
};

/********************************
 * STATIC VARIABLES
 *******************************/
static esp_bd_addr_t last_connected_bda = {0};
static bool has_last_device = false;
static bool auto_reconnect_enabled = true;  // Only reconnect on boot

/********************************
 * STATIC FUNCTION DECLARATIONS
 *******************************/

static void save_last_connected_device(esp_bd_addr_t bda);
static bool load_last_connected_device(esp_bd_addr_t bda);
static void bt_app_gap_cb(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param);
static void bt_av_hdl_stack_evt(uint16_t event, void *p_param);
static void led_task(void *arg);
static void button_task(void *arg);
static void gpio_init(void);

/*******************************
 * STATIC FUNCTION DEFINITIONS
 ******************************/

static void gpio_init(void)
{
    // Configure LED GPIO
    gpio_config_t led_conf = {
        .pin_bit_mask = (1ULL << LED_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&led_conf);
    gpio_set_level(LED_GPIO, 0);

    // Configure Button GPIO
    gpio_config_t button_conf = {
        .pin_bit_mask = (1ULL << BUTTON_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&button_conf);
}

static void led_task(void *arg)
{
    bool led_state = false;
    
    for (;;) {
        if (bt_app_is_connected()) {
            // Connected: LED always ON
            gpio_set_level(LED_GPIO, 1);
            vTaskDelay(1000 / portTICK_PERIOD_MS);
        } else {
            // Not connected: LED blinking (500ms on/off)
            led_state = !led_state;
            gpio_set_level(LED_GPIO, led_state ? 1 : 0);
            vTaskDelay(500 / portTICK_PERIOD_MS);
        }
    }
}

static void button_task(void *arg)
{
    uint32_t press_time = 0;
    bool button_pressed = false;
    
    for (;;) {
        int button_level = gpio_get_level(BUTTON_GPIO);
        
        // Button is active LOW (pressed = 0)
        if (button_level == 0) {
            if (!button_pressed) {
                button_pressed = true;
                press_time = xTaskGetTickCount() * portTICK_PERIOD_MS;
                ESP_LOGI(BT_AV_TAG, "Button pressed");
            } else {
                // Check if held for 5 seconds
                uint32_t current_time = xTaskGetTickCount() * portTICK_PERIOD_MS;
                if ((current_time - press_time) >= BUTTON_LONG_PRESS_MS) {
                    ESP_LOGI(BT_AV_TAG, "Button long press detected - disconnecting...");
                    auto_reconnect_enabled = false;  // Disable auto-reconnect
                    bt_app_disconnect_device();
                    button_pressed = false;  // Prevent multiple triggers
                    vTaskDelay(1000 / portTICK_PERIOD_MS);  // Debounce
                }
            }
        } else {
            if (button_pressed) {
                ESP_LOGI(BT_AV_TAG, "Button released");
                button_pressed = false;
            }
        }
        
        vTaskDelay(100 / portTICK_PERIOD_MS);
    }
}

static char *bda2str(uint8_t *bda, char *str, size_t size)
{
    if (bda == NULL || str == NULL || size < 18) {
        return NULL;
    }
    sprintf(str, "%02x:%02x:%02x:%02x:%02x:%02x",
            bda[0], bda[1], bda[2], bda[3], bda[4], bda[5]);
    return str;
}

static void save_last_connected_device(esp_bd_addr_t bda)
{
    nvs_handle_t nvs_handle;
    esp_bd_addr_t stored_bda;
    size_t required_size = ESP_BD_ADDR_LEN;
    bool need_save = false;

    // Bước 1: Đọc thử xem có giống cái cũ không
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs_handle);
    if (err != ESP_OK) return;

    err = nvs_get_blob(nvs_handle, NVS_KEY_LAST_BDA, stored_bda, &required_size);
    
    // Nếu chưa có dữ liệu HOẶC dữ liệu mới khác dữ liệu cũ -> Mới ghi
    if (err != ESP_OK || memcmp(stored_bda, bda, ESP_BD_ADDR_LEN) != 0) {
        need_save = true;
    }

    if (need_save) {
        err = nvs_set_blob(nvs_handle, NVS_KEY_LAST_BDA, bda, ESP_BD_ADDR_LEN);
        if (err == ESP_OK) {
            nvs_commit(nvs_handle);
            char bda_str[18];
            ESP_LOGI(BT_AV_TAG, "Saved NEW device to NVS: %s", bda2str(bda, bda_str, sizeof(bda_str)));
        }
    } else {
        ESP_LOGD(BT_AV_TAG, "Device already saved, skipping NVS write to save Flash life.");
    }
    
    nvs_close(nvs_handle);
}

static bool load_last_connected_device(esp_bd_addr_t bda)
{
    nvs_handle_t nvs_handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs_handle);
    if (err == ESP_OK) {
        size_t required_size = ESP_BD_ADDR_LEN;
        err = nvs_get_blob(nvs_handle, NVS_KEY_LAST_BDA, bda, &required_size);
        nvs_close(nvs_handle);
        
        if (err == ESP_OK && required_size == ESP_BD_ADDR_LEN) {
            char bda_str[18];
            ESP_LOGI(BT_AV_TAG, "Loaded last connected device: %s", bda2str(bda, bda_str, sizeof(bda_str)));
            return true;
        }
    }
    return false;
}

static void bt_app_gap_cb(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    uint8_t *bda = NULL;
    char bda_str[18] = {0};

    switch (event) {
    case ESP_BT_GAP_CFM_REQ_EVT: {
        ESP_LOGI(BT_AV_TAG, "ESP_BT_GAP_CFM_REQ_EVT Please compare the numeric value: %d", param->cfm_req.num_val);
        // Tự động chấp nhận ghép đôi (Just Works / Numeric Comparison)
        esp_bt_gap_ssp_confirm_reply(param->cfm_req.bda, true);
        break;
    }
    case ESP_BT_GAP_AUTH_CMPL_EVT: {
        if (param->auth_cmpl.stat == ESP_BT_STATUS_SUCCESS) {
            ESP_LOGI(BT_AV_TAG, "authentication success: %s", param->auth_cmpl.device_name);
            ESP_LOG_BUFFER_HEX(BT_AV_TAG, param->auth_cmpl.bda, ESP_BD_ADDR_LEN);
        } else {
            ESP_LOGE(BT_AV_TAG, "authentication failed, status: %d", param->auth_cmpl.stat);
        }
        break;
    }
    case ESP_BT_GAP_ACL_CONN_CMPL_STAT_EVT: {
        bda = (uint8_t *)param->acl_conn_cmpl_stat.bda;
        ESP_LOGI(BT_AV_TAG, "ACL connection complete to [%s], status: 0x%x",
                 bda2str(bda, bda_str, sizeof(bda_str)), param->acl_conn_cmpl_stat.stat);
        
        if (param->acl_conn_cmpl_stat.stat == ESP_BT_STATUS_SUCCESS) {
            // Save for auto-reconnect
            memcpy(last_connected_bda, bda, ESP_BD_ADDR_LEN);
            has_last_device = true;
            save_last_connected_device(last_connected_bda);
            auto_reconnect_enabled = true;
        }
        break;
    }
    case ESP_BT_GAP_ACL_DISCONN_CMPL_STAT_EVT: {
        bda = (uint8_t *)param->acl_disconn_cmpl_stat.bda;
        ESP_LOGI(BT_AV_TAG, "ACL disconnection complete from [%s], reason: 0x%x",
                 bda2str(bda, bda_str, sizeof(bda_str)), param->acl_disconn_cmpl_stat.reason);
                 
        if(param->acl_disconn_cmpl_stat.reason == 0x113) { // Remote user ended connection
            ESP_LOGI(BT_AV_TAG, "Remote user ended connection, disabling auto-reconnect");
            auto_reconnect_enabled = false;
        }
        // Only reconnect on boot, not after manual disconnect
        if (has_last_device && auto_reconnect_enabled) {
            ESP_LOGI(BT_AV_TAG, "Will attempt reconnection to last device in 3 seconds...");
            vTaskDelay(3000 / portTICK_PERIOD_MS);
            
            esp_err_t ret = esp_a2d_sink_connect(last_connected_bda);
            if (ret == ESP_OK) {
                ESP_LOGI(BT_AV_TAG, "Reconnection initiated to [%s]", 
                         bda2str(last_connected_bda, bda_str, sizeof(bda_str)));
            } else {
                ESP_LOGE(BT_AV_TAG, "Reconnection failed: %s", esp_err_to_name(ret));
            }
        } else {
            ESP_LOGI(BT_AV_TAG, "Waiting for manual connection from device...");
        }
        break;
    }
    case ESP_BT_GAP_MODE_CHG_EVT: {
        ESP_LOGI(BT_AV_TAG, "GAP MODE change: mode=%d", param->mode_chg.mode);
        break;
    }
    default: {
        ESP_LOGD(BT_AV_TAG, "GAP event: %d", event);
        break;
    }
    }
}

static void bt_av_hdl_stack_evt(uint16_t event, void *p_param)
{
    ESP_LOGD(BT_AV_TAG, "%s event: %d", __func__, event);

    switch (event) {
    case BT_APP_EVT_STACK_UP: {
        char bda_str[18] = {0};
        
        esp_bt_gap_set_device_name(local_device_name);
        esp_bt_gap_register_callback(bt_app_gap_cb);

        // Initialize AVRCP Target only (for volume control)
        esp_avrc_tg_register_callback(bt_app_rc_tg_cb);
        assert(esp_avrc_tg_init() == ESP_OK);

        esp_avrc_rn_evt_cap_mask_t evt_set = {0};
        esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &evt_set, ESP_AVRC_RN_VOLUME_CHANGE);
        assert(esp_avrc_tg_set_rn_evt_cap(&evt_set) == ESP_OK);

        // Initialize A2DP Sink
        esp_a2d_register_callback(&bt_app_a2d_cb);
        assert(esp_a2d_sink_init() == ESP_OK);
        esp_a2d_sink_register_data_callback(bt_app_a2d_data_cb);

        // Set discoverable and connectable mode
        esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_GENERAL_DISCOVERABLE);
        
        // Try to reconnect to last device if available
        if (load_last_connected_device(last_connected_bda)) {
            has_last_device = true;
            ESP_LOGI(BT_AV_TAG, "Attempting to reconnect to last device: %s",
                     bda2str(last_connected_bda, bda_str, sizeof(bda_str)));
            
            vTaskDelay(2000 / portTICK_PERIOD_MS);
            esp_err_t ret = esp_a2d_sink_connect(last_connected_bda);
            if (ret != ESP_OK) {
                ESP_LOGW(BT_AV_TAG, "Auto-reconnect failed: %s. Waiting for manual connection...", 
                         esp_err_to_name(ret));
            }
        } else {
            ESP_LOGI(BT_AV_TAG, "No previous device found. Waiting for connection...");
        }
        break;
    }
    default:
        ESP_LOGE(BT_AV_TAG, "%s unhandled event: %d", __func__, event);
        break;
    }
}

/*******************************
 * MAIN ENTRY POINT
 ******************************/

void app_main(void)
{
    char bda_str[18] = {0};
    
    /* initialize NVS */
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    start_simple_monitor();

    /* Release BLE memory */
    ESP_ERROR_CHECK(esp_bt_controller_mem_release(ESP_BT_MODE_BLE));

    /* Initialize BT controller */
    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if ((err = esp_bt_controller_init(&bt_cfg)) != ESP_OK) {
        ESP_LOGE(BT_AV_TAG, "initialize controller failed: %s", esp_err_to_name(err));
        return;
    }
    if ((err = esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT)) != ESP_OK) {
        ESP_LOGE(BT_AV_TAG, "enable controller failed: %s", esp_err_to_name(err));
        return;
    }

    /* Initialize Bluedroid */
    esp_bluedroid_config_t bluedroid_cfg = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
    if ((err = esp_bluedroid_init_with_cfg(&bluedroid_cfg)) != ESP_OK) {
        ESP_LOGE(BT_AV_TAG, "initialize bluedroid failed: %s", esp_err_to_name(err));
        return;
    }
    if ((err = esp_bluedroid_enable()) != ESP_OK) {
        ESP_LOGE(BT_AV_TAG, "enable bluedroid failed: %s", esp_err_to_name(err));
        return;
    }

    /* Set default pin code for pairing */
    esp_bt_sp_param_t param_type = ESP_BT_SP_IOCAP_MODE;
    esp_bt_io_cap_t iocap = ESP_BT_IO_CAP_NONE;
    esp_bt_gap_set_security_param(param_type, &iocap, sizeof(uint8_t));

    ESP_LOGI(BT_AV_TAG, "Own address: [%s]", 
             bda2str((uint8_t *)esp_bt_dev_get_address(), bda_str, sizeof(bda_str)));
    
    /* Initialize GPIO */
    gpio_init();
    
    /* Start LED task */
    xTaskCreate(led_task, "ledTask", 2048, NULL, 5, NULL);
    
    /* Start Button task */
    xTaskCreate(button_task, "buttonTask", 2048, NULL, 5, NULL);
    
    bt_app_task_start_up();
    bt_app_work_dispatch(bt_av_hdl_stack_evt, BT_APP_EVT_STACK_UP, NULL, 0, NULL);
    
    ESP_LOGI(BT_AV_TAG, "=== A2DP Sink Ready ===");
    ESP_LOGI(BT_AV_TAG, "Device name: %s", local_device_name);
    ESP_LOGI(BT_AV_TAG, "Audio: 44.1kHz, 16-bit, Stereo");
    ESP_LOGI(BT_AV_TAG, "LED GPIO: %d", LED_GPIO);
    ESP_LOGI(BT_AV_TAG, "Button GPIO: %d (Hold 5s to disconnect)", BUTTON_GPIO);
}