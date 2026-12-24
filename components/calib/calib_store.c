// SPDX-License-Identifier: GPL-3.0-or-later
#include "calib_store.h"

#include "esp_check.h"
#include "nvs_flash.h"
#include <string.h>

#define CALIB_SPACE "ahs"
#define CALIB_KEY "calib1"

static const char *TAG = "calib";

esp_err_t calib_load(calib_t *c)
{
    memset(c, 0, sizeof(*c));
    // Not erased when damaged: that would silently throw away a calibration
    ESP_RETURN_ON_ERROR(nvs_flash_init(), TAG, "flash storage");
    nvs_handle_t h;
    esp_err_t err = nvs_open(CALIB_SPACE, NVS_READONLY, &h);
    if (err != ESP_OK) { // normal on a new board, so the caller decides what to log
        return err;
    }
    calib_t t;
    size_t n = sizeof(t);
    err = nvs_get_blob(h, CALIB_KEY, &t, &n);
    nvs_close(h);
    if (err != ESP_OK) {
        return err;
    }
    ESP_RETURN_ON_FALSE(n == sizeof(t) && calib_valid(&t), ESP_ERR_INVALID_RESPONSE, TAG, "stored values not usable");
    *c = t;
    return ESP_OK;
}

esp_err_t calib_save(const calib_t *c)
{
    nvs_handle_t h;
    ESP_RETURN_ON_ERROR(nvs_open(CALIB_SPACE, NVS_READWRITE, &h), TAG, "open");
    esp_err_t err = nvs_set_blob(h, CALIB_KEY, c, sizeof(*c));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}
