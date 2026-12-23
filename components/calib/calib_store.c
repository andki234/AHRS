// SPDX-License-Identifier: GPL-3.0-or-later
#include "calib.h"

#include "esp_log.h"
#include "nvs_flash.h"
#include <string.h>

#define CALIB_SPACE "ahs"
#define CALIB_KEY "calib1"

static const char *TAG = "calib";

void calib_load(calib_t *c)
{
    memset(c, 0, sizeof(*c));
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) {
        // Not erased automatically: that would silently throw away a calibration
        ESP_LOGE(TAG, "flash storage: %s", esp_err_to_name(err));
        return;
    }
    nvs_handle_t h;
    if (nvs_open(CALIB_SPACE, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    calib_t t;
    size_t n = sizeof(t);
    err = nvs_get_blob(h, CALIB_KEY, &t, &n);
    nvs_close(h);
    if (err == ESP_OK && n == sizeof(t) && calib_valid(&t)) {
        *c = t;
    }
}

bool calib_save(const calib_t *c)
{
    nvs_handle_t h;
    if (nvs_open(CALIB_SPACE, NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    const bool ok = nvs_set_blob(h, CALIB_KEY, c, sizeof(*c)) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}
