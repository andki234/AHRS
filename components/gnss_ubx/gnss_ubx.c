// SPDX-License-Identifier: GPL-3.0-or-later
#include <math.h>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#include "gnss_ubx.h"

static const char *TAG = "gnss";

#define PORT UART_NUM_1
#define BAUD 38400 // the receiver's default; a fix is 100 bytes and takes 26 ms
#define PERIOD_MS 200 // the engine is made and simulated for 5 Hz
#define RX_BUFFER 1024
#define TX_BUFFER 256
#define SETUP_US 1000000 // between attempts
#define SILENT_US 2000000
#define ASSUMED_AGE_S 0.1f   // without time pulse
#define ASSUMED_SIGMA 0.5f   // m/s: what a wrong age does to the velocity in a turn

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static int64_t s_pps_us = INT64_MIN / 2; // shared with the ISR
static bool s_started;                   // the rest belongs to the task that polls
static ubx_rx_t s_rx;
static bool s_set_up;
static int64_t s_last_fix_us = INT64_MIN / 2;
static int64_t s_last_setup_us = INT64_MIN / 2;

static void on_pulse(void *arg)
{
    (void)arg;
    const int64_t t = esp_timer_get_time();
    portENTER_CRITICAL_ISR(&s_lock);
    s_pps_us = t;
    portEXIT_CRITICAL_ISR(&s_lock);
}

static esp_err_t start_pulse(gpio_num_t pin)
{
    const gpio_config_t pulse = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_INPUT,
        .pull_down_en = GPIO_PULLDOWN_ENABLE, // quiet when nothing is connected
        .intr_type = GPIO_INTR_POSEDGE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&pulse), TAG, "pulse pin");
    ESP_RETURN_ON_ERROR(gpio_install_isr_service(0), TAG, "interrupt");
    const esp_err_t err = gpio_isr_handler_add(pin, on_pulse, NULL);
    if (err != ESP_OK) {
        gpio_uninstall_isr_service();
    }
    return err;
}

esp_err_t gnss_start(const gnss_pins_t *pins)
{
    const uart_config_t config = {
        .baud_rate = BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_RETURN_ON_ERROR(uart_driver_install(PORT, RX_BUFFER, TX_BUFFER, 0, NULL, 0), TAG, "UART");
    esp_err_t ret = ESP_OK;
    ESP_GOTO_ON_ERROR(uart_param_config(PORT, &config), fail, TAG, "UART settings");
    ESP_GOTO_ON_ERROR(uart_set_pin(PORT, pins->tx, pins->rx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE), fail, TAG,
                      "UART pins");
    ESP_GOTO_ON_ERROR(start_pulse((gpio_num_t)pins->pps), fail, TAG, "time pulse");
    s_started = true;
    return ESP_OK;

fail:
    (void)uart_driver_delete(PORT); // the first error is the one to report
    return ret;
}

// The receiver forgets the setup when it loses power, so it is repeated until the receiver has said yes
static void set_up(int64_t now)
{
    if (now - s_last_fix_us > SILENT_US) {
        s_set_up = false;
    }
    if (s_set_up || now - s_last_setup_us < SETUP_US) {
        return;
    }
    s_last_setup_us = now;
    uint8_t b[UBX_MAX_PAYLOAD + UBX_OVERHEAD] = {0};
    const size_t n = ubx_setup(b, sizeof(b), PERIOD_MS);
    size_t room = 0;
    if (uart_get_tx_buffer_free_size(PORT, &room) == ESP_OK && room >= n) { // otherwise the write would wait
        (void)uart_write_bytes(PORT, b, n); // a lost message is sent again in a second
    }
}

static void to_engine(gnss_fix_t *f, int64_t now)
{
    portENTER_CRITICAL(&s_lock);
    const int64_t pps = s_pps_us;
    portEXIT_CRITICAL(&s_lock);
    float age = ASSUMED_AGE_S;
    f->pps = ubx_age(f->pvt.itow_ms, pps, now, &age);
    f->m = (ahrs_gnss_t){
        .valid = f->pvt.usable,
        .lat_deg = f->pvt.lat_e7 * 1e-7,
        .lon_deg = f->pvt.lon_e7 * 1e-7,
        .alt_m = f->pvt.alt_m,
        .vel_ned = {f->pvt.vel_ned[0], f->pvt.vel_ned[1], f->pvt.vel_ned[2]},
        .pos_sigma_m = f->pvt.hacc_m,
        .vel_sigma_mps = f->pps ? f->pvt.sacc_mps : hypotf(f->pvt.sacc_mps, ASSUMED_SIGMA),
        .age_s = age,
    };
}

bool gnss_poll(gnss_fix_t *out)
{
    if (!s_started) {
        return false;
    }
    const int64_t now = esp_timer_get_time();
    uint8_t b[128] = {0}; // 5 ms at this speed is 20 bytes
    const int n = uart_read_bytes(PORT, b, sizeof(b), 0);
    bool fresh = false;
    for (int i = 0; i < n; i++) {
        ubx_msg_t msg = {0};
        if (!ubx_rx_byte(&s_rx, b[i], &msg)) {
            continue;
        }
        if (ubx_pvt(&msg, &out->pvt)) {
            fresh = true;
            s_last_fix_us = now;
        } else if (msg.cls == UBX_CLASS_ACK && msg.len == 2 && msg.payload[0] == UBX_CLASS_CFG &&
                   msg.payload[1] == UBX_CFG_VALSET) {
            s_set_up = msg.id == UBX_ACK_ACK;
            s_last_fix_us = now; // time for the first fix to arrive
            if (!s_set_up) {
                ESP_LOGW(TAG, "the receiver refuses its setup");
            }
        }
    }
    if (fresh) {
        to_engine(out, now);
    }
    set_up(now);
    return fresh;
}

bool gnss_answers(void)
{
    return s_started && esp_timer_get_time() - s_last_fix_us < SILENT_US;
}
