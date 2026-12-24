// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdatomic.h>
#include <stdbool.h>
#include <string.h>

#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "host/ble_att.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include "ble_link.h"

static const char *TAG = "ble";

#define NAME "AHRS"
#define NOBODY BLE_HS_CONN_HANDLE_NONE
#define BUFFER_SIZE 2048 // 0.15 s of packets. More would only make them older when the radio is slow
#define CHUNK_MAX 244    // what fits in one radio packet
#define COLLECT_MS 8     // one radio packet for several of ours
#define INTERVAL_MIN 9     // 11 ms, in steps of 1.25 ms: a lost radio packet is soon sent again
#define INTERVAL_MAX 12    // 15 ms
#define TIMEOUT_10MS 200   // give up a phone that has been silent this long
#define TX_STACK 4096    // bytes
#define TX_PRIORITY 5
#define TX_CORE 0 // with the Bluetooth tasks, away from the sensor loop

// 7b1f0001-5a3e-4c52-9d0c-6f2e8a41c7d6 and 7b1f0002-..., the same as in the Android app
static const ble_uuid128_t s_service_id = BLE_UUID128_INIT(0xd6, 0xc7, 0x41, 0x8a, 0x2e, 0x6f, 0x0c, 0x9d,
                                                    0x52, 0x4c, 0x3e, 0x5a, 0x01, 0x00, 0x1f, 0x7b);
static const ble_uuid128_t s_stream_id = BLE_UUID128_INIT(0xd6, 0xc7, 0x41, 0x8a, 0x2e, 0x6f, 0x0c, 0x9d,
                                                    0x52, 0x4c, 0x3e, 0x5a, 0x02, 0x00, 0x1f, 0x7b);

static atomic_uint s_listener = NOBODY; // connection that has asked for the packets
static uint16_t s_stream_handle;
static uint8_t s_address_type; // used by the Bluetooth task only
static StreamBufferHandle_t s_buffer;
static StaticStreamBuffer_t s_buffer_state;
static uint8_t s_buffer_data[BUFFER_SIZE + 1];
static StaticTask_t s_task;
static StackType_t s_stack[TX_STACK];

static int no_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn, (void)attr, (void)ctxt, (void)arg;
    return BLE_ATT_ERR_UNLIKELY; // the stream can only be subscribed to
}

static const struct ble_gatt_svc_def s_services[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_service_id.u,
        .characteristics = (const struct ble_gatt_chr_def[]) {
            {
                .uuid = &s_stream_id.u,
                .access_cb = no_access,
                .flags = BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &s_stream_handle,
            },
            {0},
        },
    },
    {0},
};

static int on_event(struct ble_gap_event *event, void *arg);

static void advertise(void)
{
    const struct ble_gap_adv_params params = {
        .conn_mode = BLE_GAP_CONN_MODE_UND,
        .disc_mode = BLE_GAP_DISC_MODE_GEN,
    };
    const int err = ble_gap_adv_start(s_address_type, NULL, BLE_HS_FOREVER, &params, on_event, NULL);
    if (err != 0 && err != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "not visible: %d", err);
    }
}

// The attitude must not be old, so ask for short pauses. The phone decides
static void ask_for_speed(uint16_t conn)
{
    const struct ble_gap_upd_params fast = {
        .itvl_min = INTERVAL_MIN,
        .itvl_max = INTERVAL_MAX,
        .supervision_timeout = TIMEOUT_10MS,
    };
    const int err = ble_gap_update_params(conn, &fast);
    if (err != 0) {
        ESP_LOGW(TAG, "slow connection: %d", err);
    }
}

// Runs in the Bluetooth task
static int on_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status != 0) {
            advertise();
        } else { // long radio packets; without them it is only slower
            (void)ble_gap_set_data_len(event->connect.conn_handle, BLE_HCI_SET_DATALEN_TX_OCTETS_MAX,
                                       BLE_HCI_SET_DATALEN_TX_TIME_MAX);
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        atomic_store(&s_listener, NOBODY);
        ESP_LOGI(TAG, "disconnected: %d", event->disconnect.reason);
        advertise();
        break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s_stream_handle) {
            atomic_store(&s_listener, event->subscribe.cur_notify ? event->subscribe.conn_handle : NOBODY);
            ESP_LOGI(TAG, "listener: %d", event->subscribe.cur_notify);
            if (event->subscribe.cur_notify) {
                ask_for_speed(event->subscribe.conn_handle);
            }
        }
        break;
    default:
        break;
    }
    return 0;
}

static void on_ready(void)
{
    const struct ble_hs_adv_fields fields = {
        .flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP,
        .uuids128 = &s_service_id,
        .num_uuids128 = 1,
        .uuids128_is_complete = 1,
    };
    const struct ble_hs_adv_fields answer = { // no room for the name in the first packet
        .name = (const uint8_t *)NAME,
        .name_len = sizeof(NAME) - 1,
        .name_is_complete = 1,
    };
    int err = ble_hs_util_ensure_addr(0);
    err = err != 0 ? err : ble_hs_id_infer_auto(0, &s_address_type);
    err = err != 0 ? err : ble_gap_adv_set_fields(&fields);
    err = err != 0 ? err : ble_gap_adv_rsp_set_fields(&answer);
    if (err != 0) {
        ESP_LOGE(TAG, "set-up: %d", err);
        return;
    }
    advertise();
}

static void on_reset(int reason)
{
    atomic_store(&s_listener, NOBODY);
    ESP_LOGE(TAG, "restarted: %d", reason); // on_ready follows
}

static void host_task(void *arg)
{
    (void)arg;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

// Waits while the radio has no room: ble_link_send() counts what then does not fit
static void send_chunk(const uint8_t *data, size_t len)
{
    while (true) {
        const uint16_t listener = (uint16_t)atomic_load(&s_listener);
        if (listener == NOBODY) {
            return;
        }
        struct os_mbuf *m = ble_hs_mbuf_from_flat(data, (uint16_t)len);
        // Frees m in every case. A lost chunk is found by the CRC of the packets in it
        if (m != NULL && ble_gatts_notify_custom(listener, s_stream_handle, m) != BLE_HS_ENOMEM) {
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(COLLECT_MS));
    }
}

static void tx_task(void *arg)
{
    (void)arg;
    static uint8_t s_chunk[CHUNK_MAX];
    while (true) {
        const uint16_t listener = (uint16_t)atomic_load(&s_listener);
        const uint16_t mtu = listener == NOBODY ? 0 : ble_att_mtu(listener);
        const size_t room = mtu < BLE_ATT_MTU_DFLT ? BLE_ATT_MTU_DFLT - 3 : mtu - 3;
        // Waiting forever is right: there is nothing to do without packets
        const size_t n = xStreamBufferReceive(s_buffer, s_chunk, room < CHUNK_MAX ? room : CHUNK_MAX, portMAX_DELAY);
        if (n > 0) {
            send_chunk(s_chunk, n);
        }
        vTaskDelay(pdMS_TO_TICKS(COLLECT_MS));
    }
}

bool ble_link_send(const uint8_t *frame, size_t len)
{
    if (atomic_load(&s_listener) == NOBODY) {
        return true;
    }
    if (xStreamBufferSpacesAvailable(s_buffer) < len) { // never half a packet
        return false;
    }
    return xStreamBufferSend(s_buffer, frame, len, 0) == len;
}

esp_err_t ble_link_start(void)
{
    ESP_RETURN_ON_ERROR(nimble_port_init(), TAG, "Bluetooth");
    esp_err_t ret = ESP_OK;
    ble_hs_cfg.sync_cb = on_ready;
    ble_hs_cfg.reset_cb = on_reset;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ESP_GOTO_ON_FALSE(ble_svc_gap_device_name_set(NAME) == 0 && ble_gatts_count_cfg(s_services) == 0 &&
                          ble_gatts_add_svcs(s_services) == 0,
                      ESP_ERR_NO_MEM, failed, TAG, "service");
    s_buffer = xStreamBufferCreateStatic(BUFFER_SIZE, 1, s_buffer_data, &s_buffer_state);
    ESP_GOTO_ON_FALSE(s_buffer != NULL && xTaskCreateStaticPinnedToCore(tx_task, "ble_tx", TX_STACK, NULL, TX_PRIORITY,
                                                                       s_stack, &s_task, TX_CORE) != NULL,
                      ESP_ERR_INVALID_ARG, failed, TAG, "task");
    nimble_port_freertos_init(host_task);
    return ESP_OK;

failed:
    (void)nimble_port_deinit(); // the first error is the one to report
    return ret;
}
