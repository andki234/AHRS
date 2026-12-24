// SPDX-License-Identifier: GPL-3.0-or-later
#include <stddef.h>
#include <string.h>

#include "esp_check.h"

#include "mag_lis3mdl.h"

static const char *TAG = "mag";

#define REG_WHO_AM_I 0x0F
#define REG_CTRL1 0x20
#define REG_STATUS 0x27
#define WHO_AM_I_VALUE 0x3D
#define AUTO_INCREMENT 0x80
#define I2C_TIMEOUT_MS 20

static esp_err_t rd(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len)
{
    reg |= AUTO_INCREMENT;
    return i2c_master_transmit_receive(dev, &reg, 1, buf, len, I2C_TIMEOUT_MS);
}

esp_err_t mag_attach(i2c_master_dev_handle_t *dev, i2c_master_bus_handle_t bus, uint8_t addr)
{
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = 400000,
    };
    return i2c_master_bus_add_device(bus, &cfg, dev);
}

esp_err_t mag_start(i2c_master_dev_handle_t dev)
{
    uint8_t who = 0;
    ESP_RETURN_ON_ERROR(rd(dev, REG_WHO_AM_I, &who, 1), TAG, "no answer");
    ESP_RETURN_ON_FALSE(who == WHO_AM_I_VALUE, ESP_ERR_NOT_FOUND, TAG, "WHO_AM_I 0x%02x", who);
    static const uint8_t setup[] = {
        REG_CTRL1 | AUTO_INCREMENT,
        0x7C, // CTRL1: XY ultra-high performance, 80 Hz
        0x00, // CTRL2: +-4 gauss
        0x00, // CTRL3: continuous
        0x0C, // CTRL4: Z ultra-high performance
        0x40, // CTRL5: block data update
    };
    ESP_RETURN_ON_ERROR(i2c_master_transmit(dev, setup, sizeof(setup), I2C_TIMEOUT_MS), TAG, "setup");
    uint8_t got[sizeof(setup) - 1] = {0};
    ESP_RETURN_ON_ERROR(rd(dev, REG_CTRL1, got, sizeof(got)), TAG, "verify");
    ESP_RETURN_ON_FALSE(memcmp(got, &setup[1], sizeof(got)) == 0, ESP_ERR_INVALID_RESPONSE, TAG, "setup did not stick");
    return ESP_OK;
}

esp_err_t mag_read(i2c_master_dev_handle_t dev, int16_t out[3], bool *fresh)
{
    uint8_t b[7] = {0}; // STATUS followed by X, Y, Z
    *fresh = false;
    const esp_err_t err = rd(dev, REG_STATUS, b, sizeof(b));
    if (err != ESP_OK) {
        return err;
    }
    *fresh = (b[0] & 0x08) != 0;
    for (int i = 0; i < 3; i++) {
        out[i] = (int16_t)(b[1 + 2 * i] | b[2 + 2 * i] << 8);
    }
    return ESP_OK;
}
