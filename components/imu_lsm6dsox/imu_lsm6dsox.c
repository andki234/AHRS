// SPDX-License-Identifier: GPL-3.0-or-later
// Register numbers from ST DS12814 Rev 3.
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "imu_lsm6dsox.h"

static const char *TAG = "imu";

#define REG_FIFO_CTRL3 0x09
#define REG_FIFO_CTRL4 0x0A
#define REG_WHO_AM_I 0x0F
#define REG_CTRL1_XL 0x10
#define REG_CTRL2_G 0x11
#define REG_CTRL3_C 0x12
#define REG_CTRL9_XL 0x18
#define REG_OUT_TEMP_L 0x20
#define REG_FIFO_STATUS1 0x3A
#define REG_FREQ_FINE 0x63
#define REG_FIFO_DATA_TAG 0x78

#define WHO_AM_I_VALUE 0x6C
#define TAG_GYRO 0x01
#define TAG_ACC 0x02
#define FIFO_WORD 7
#define I2C_TIMEOUT_MS 20

static esp_err_t rd(imu_t *imu, uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(imu->dev, &reg, 1, buf, len, I2C_TIMEOUT_MS);
}

static esp_err_t wr(imu_t *imu, uint8_t reg, uint8_t val)
{
    const uint8_t b[2] = {reg, val};
    return i2c_master_transmit(imu->dev, b, sizeof(b), I2C_TIMEOUT_MS);
}

esp_err_t imu_attach(imu_t *imu, i2c_master_bus_handle_t bus, uint8_t addr)
{
    memset(imu, 0, sizeof(*imu));
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = 400000,
    };
    return i2c_master_bus_add_device(bus, &cfg, &imu->dev);
}

esp_err_t imu_start(imu_t *imu)
{
    imu->have = 0;
    imu->who_am_i = 0; // no old answer if there is no new one
    ESP_RETURN_ON_ERROR(rd(imu, REG_WHO_AM_I, &imu->who_am_i, 1), TAG, "no answer");
    ESP_RETURN_ON_FALSE(imu->who_am_i == WHO_AM_I_VALUE, ESP_ERR_NOT_FOUND, TAG, "WHO_AM_I 0x%02x", imu->who_am_i);

    ESP_RETURN_ON_ERROR(wr(imu, REG_CTRL3_C, 0x01), TAG, "reset");
    vTaskDelay(pdMS_TO_TICKS(10));

    uint8_t trim = 0;
    ESP_RETURN_ON_ERROR(rd(imu, REG_FREQ_FINE, &trim, 1), TAG, "trim");
    imu->rate_hz = 6667.0f / 16.0f * (1.0f + 0.0015f * (float)(int8_t)trim);

    static const uint8_t setup[][2] = {
        {REG_CTRL9_XL, 0xE2},   // I3C off, as the data sheet recommends
        {REG_CTRL3_C, 0x44},    // block data update, address auto-increment
        {REG_CTRL1_XL, 0x64},   // 416 Hz, +-16 g
        {REG_CTRL2_G, 0x64},    // 416 Hz, +-500 dps
        {REG_FIFO_CTRL3, 0x66}, // batch both at 417 Hz
        {REG_FIFO_CTRL4, 0x00}, // bypass empties the FIFO
        {REG_FIFO_CTRL4, 0x06}, // continuous
    };
    for (size_t i = 0; i < sizeof(setup) / sizeof(setup[0]); i++) {
        ESP_RETURN_ON_ERROR(wr(imu, setup[i][0], setup[i][1]), TAG, "setup 0x%02x", setup[i][0]);
    }
    for (size_t i = 0; i < sizeof(setup) / sizeof(setup[0]); i++) {
        uint8_t got = 0;
        ESP_RETURN_ON_ERROR(rd(imu, setup[i][0], &got, 1), TAG, "verify");
        const bool replaced = setup[i][0] == REG_FIFO_CTRL4 && setup[i][1] == 0; // written twice
        ESP_RETURN_ON_FALSE(replaced || got == setup[i][1], ESP_ERR_INVALID_RESPONSE, TAG, "0x%02x is 0x%02x",
                            setup[i][0], got);
    }
    return ESP_OK;
}

esp_err_t imu_read(imu_t *imu, imu_sample_t *out, int *count)
{
    *count = 0;
    uint8_t st[2] = {0};
    esp_err_t err = rd(imu, REG_FIFO_STATUS1, st, 2);
    if (err != ESP_OK) {
        return err;
    }
    if (st[1] & 0x48) { // overrun, now or latched
        imu->overruns++;
    }
    int words = st[0] | (st[1] & 0x03) << 8;
    if (words > IMU_BATCH_MAX) {
        words = IMU_BATCH_MAX;
    }
    if (words == 0) {
        return ESP_OK;
    }
    uint8_t buf[IMU_BATCH_MAX * FIFO_WORD] = {0};
    // The address wraps from 0x7E back to 0x78, so one burst reads many words
    err = rd(imu, REG_FIFO_DATA_TAG, buf, (size_t)words * FIFO_WORD);
    if (err != ESP_OK) {
        imu->have = 0; // words may be gone: do not join halves from different times
        return err;
    }

    for (int i = 0; i < words; i++) {
        const uint8_t *w = &buf[i * FIFO_WORD];
        const uint8_t tag = w[0] >> 3;
        if (tag != TAG_GYRO && tag != TAG_ACC) {
            imu->pair_errors++;
            continue;
        }
        const uint8_t bit = tag == TAG_GYRO ? 1 : 2, slot = (w[0] >> 1) & 3;
        if ((imu->have & bit) || (imu->have && slot != imu->slot)) { // the partner sample went missing
            imu->pair_errors++;
            imu->have = 0;
        }
        imu->slot = slot;
        int16_t *dst = &imu->part.raw[tag == TAG_GYRO ? 0 : 3];
        for (int k = 0; k < 3; k++) {
            dst[k] = (int16_t)(w[1 + 2 * k] | w[2 + 2 * k] << 8);
        }
        imu->have |= bit;
        if (imu->have == 3) {
            out[(*count)++] = imu->part;
            imu->have = 0;
        }
    }
    return ESP_OK;
}

esp_err_t imu_temperature(imu_t *imu, float *celsius)
{
    uint8_t b[2] = {0};
    const esp_err_t err = rd(imu, REG_OUT_TEMP_L, b, 2);
    if (err == ESP_OK) {
        *celsius = 25.0f + (float)(int16_t)(b[0] | b[1] << 8) / 256.0f;
    }
    return err;
}
