// SPDX-License-Identifier: GPL-3.0-or-later
#include <string.h>

#include "nvs.h"
#include "nvs_flash.h"

#include "calib_store.h"

#define CALIB_SPACE "ahs"
#define CALIB_KEY "calib1"

esp_err_t calib_load(calib_t *c)
{
    memset(c, 0, sizeof(*c));
    // Not erased when damaged: that would silently throw away a calibration
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) { // the caller logs it
        return err;
    }
    nvs_handle_t h = 0;
    err = nvs_open(CALIB_SPACE, NVS_READONLY, &h);
    if (err != ESP_OK) { // normal on a new board
        return err;
    }
    calib_t t = {0};
    size_t n = sizeof(t);
    err = nvs_get_blob(h, CALIB_KEY, &t, &n);
    nvs_close(h);
    if (err != ESP_OK) {
        return err;
    }
    if (n != sizeof(t) || !calib_valid(&t)) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    *c = t;
    return ESP_OK;
}

esp_err_t calib_save(const calib_t *c)
{
    nvs_handle_t h = 0;
    esp_err_t err = nvs_open(CALIB_SPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) { // the caller logs it
        return err;
    }
    err = nvs_set_blob(h, CALIB_KEY, c, sizeof(*c));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}
