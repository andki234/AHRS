// SPDX-License-Identifier: GPL-3.0-or-later
// Starts the drivers and connects them to the sensor loop in components/ahrs_task.
#include "driver/i2c_master.h"
#include "driver/usb_serial_jtag.h"
#include "esp_err.h"
#include "esp_log.h"

#include "ahrs_task.h"
#include "ble_link.h"
#include "gnss_ubx.h"

static const char *TAG = "main";

#define PIN_SDA 8
#define PIN_SCL 9
#define PIN_GNSS_TX 16 // to the receiver's RX
#define PIN_GNSS_RX 17 // from the receiver's TX
#define PIN_GNSS_PPS 15

void app_main(void)
{
    usb_serial_jtag_driver_config_t usb = {.tx_buffer_size = 8192, .rx_buffer_size = 256};
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&usb));

    const i2c_master_bus_config_t config = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = PIN_SDA,
        .scl_io_num = PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus = NULL;
    ESP_ERROR_CHECK(i2c_new_master_bus(&config, &bus));
    // Before the sensor loop, because it takes a while. The attitude does not depend on it
    esp_err_t err = ble_link_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "no Bluetooth: %s", esp_err_to_name(err));
    }
    const gnss_pins_t gnss = {.tx = PIN_GNSS_TX, .rx = PIN_GNSS_RX, .pps = PIN_GNSS_PPS};
    err = gnss_start(&gnss);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "no GPS: %s", esp_err_to_name(err));
    }
    ESP_ERROR_CHECK(ahrs_task_start(bus));
}
