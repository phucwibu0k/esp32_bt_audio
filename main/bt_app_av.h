/*
 * Simplified A2DP Sink Header
 */

#ifndef __BT_APP_AV_H__
#define __BT_APP_AV_H__

#include <stdint.h>
#include "esp_a2dp_api.h"
#include "esp_avrc_api.h"

/* log tags */
#define BT_AV_TAG       "BT_AV"
#define BT_RC_TG_TAG    "RC_TG"

/**
 * @brief  callback function for A2DP sink
 */
void bt_app_a2d_cb(esp_a2d_cb_event_t event, esp_a2d_cb_param_t *param);

/**
 * @brief  callback function for A2DP sink audio data stream
 */
void bt_app_a2d_data_cb(const uint8_t *data, uint32_t len);

/**
 * @brief  callback function for AVRCP target
 */
void bt_app_rc_tg_cb(esp_avrc_tg_cb_event_t event, esp_avrc_tg_cb_param_t *param);

/**
 * @brief  get current volume level
 */
uint8_t bt_app_get_volume(void);

/**
 * @brief  disconnect current device
 */
void bt_app_disconnect_device(void);

/**
 * @brief  check if device is connected
 */
bool bt_app_is_connected(void);

#endif /* __BT_APP_AV_H__*/