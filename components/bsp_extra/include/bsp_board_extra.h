/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/cdefs.h>
#include "esp_err.h"
#include "driver/i2s_std.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CODEC_DEFAULT_SAMPLE_RATE           (16000)
#define CODEC_DEFAULT_BIT_WIDTH             (16)
#define CODEC_DEFAULT_ADC_VOLUME            (24.0)
#define CODEC_DEFAULT_CHANNEL               (2)
#define CODEC_DEFAULT_VOLUME                (60)

#define BSP_LCD_BACKLIGHT_BRIGHTNESS_MAX    (95)
#define BSP_LCD_BACKLIGHT_BRIGHTNESS_MIN    (0)
#define LCD_LEDC_CH                         (CONFIG_BSP_DISPLAY_BRIGHTNESS_LEDC_CH)

typedef struct file_iterator_instance_t file_iterator_instance_t;
typedef void (*audio_player_cb_t)(void *user_data, int event, void *event_data);

struct file_iterator_instance_t {
    int reserved;
};

static inline esp_err_t bsp_extra_codec_mute_set(bool enable)
{
    (void)enable;
    return ESP_ERR_NOT_SUPPORTED;
}

static inline esp_err_t bsp_extra_codec_volume_set(int volume, int *volume_set)
{
    (void)volume;
    if (volume_set) {
        *volume_set = 0;
    }
    return ESP_ERR_NOT_SUPPORTED;
}

static inline int bsp_extra_codec_volume_get(void)
{
    return 0;
}

static inline esp_err_t bsp_extra_codec_dev_stop(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

static inline esp_err_t bsp_extra_codec_dev_resume(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

static inline esp_err_t bsp_extra_codec_set_fs(uint32_t rate, uint32_t bits_cfg, i2s_slot_mode_t ch)
{
    (void)rate;
    (void)bits_cfg;
    (void)ch;
    return ESP_ERR_NOT_SUPPORTED;
}

static inline esp_err_t bsp_extra_i2s_read(void *audio_buffer, size_t len, size_t *bytes_read, uint32_t timeout_ms)
{
    (void)audio_buffer;
    (void)len;
    if (bytes_read) {
        *bytes_read = 0;
    }
    (void)timeout_ms;
    return ESP_ERR_NOT_SUPPORTED;
}

static inline esp_err_t bsp_extra_i2s_write(void *audio_buffer, size_t len, size_t *bytes_written, uint32_t timeout_ms)
{
    (void)audio_buffer;
    (void)len;
    if (bytes_written) {
        *bytes_written = 0;
    }
    (void)timeout_ms;
    return ESP_ERR_NOT_SUPPORTED;
}

static inline esp_err_t bsp_extra_codec_init(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

static inline esp_err_t bsp_extra_player_init(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

static inline esp_err_t bsp_extra_player_del(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

static inline esp_err_t bsp_extra_file_instance_init(const char *path, file_iterator_instance_t **ret_instance)
{
    (void)path;
    if (ret_instance) {
        *ret_instance = NULL;
    }
    return ESP_ERR_NOT_SUPPORTED;
}

static inline esp_err_t bsp_extra_player_play_index(file_iterator_instance_t *instance, int index)
{
    (void)instance;
    (void)index;
    return ESP_ERR_NOT_SUPPORTED;
}

static inline esp_err_t bsp_extra_player_play_file(const char *file_path)
{
    (void)file_path;
    return ESP_ERR_NOT_SUPPORTED;
}

static inline void bsp_extra_player_register_callback(audio_player_cb_t cb, void *user_data)
{
    (void)cb;
    (void)user_data;
}

static inline bool bsp_extra_player_is_playing_by_path(const char *file_path)
{
    (void)file_path;
    return false;
}

static inline bool bsp_extra_player_is_playing_by_index(file_iterator_instance_t *instance, int index)
{
    (void)instance;
    (void)index;
    return false;
}

#ifdef __cplusplus
}
#endif
