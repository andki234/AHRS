// SPDX-License-Identifier: GPL-3.0-or-later
#include <string.h>

#include "link.h"

uint16_t link_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFF;
    while (len--) {
        crc ^= (uint16_t)(*data++ << 8);
        for (int i = 0; i < 8; i++) {
            crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
        }
    }
    return crc;
}

size_t link_frame(uint8_t *out, size_t cap, link_type_t type, uint16_t seq, uint64_t t_us, const void *payload,
                  size_t len)
{
    uint8_t raw[sizeof(link_header_t) + LINK_MAX_PAYLOAD + 2] = {0};
    if (len > LINK_MAX_PAYLOAD || cap < sizeof(link_header_t) + len + 2 + 3) {
        return 0;
    }
    const link_header_t h = {.version = LINK_VERSION, .type = (uint8_t)type, .seq = seq, .t_us = t_us};
    memcpy(raw, &h, sizeof(h));
    memcpy(raw + sizeof(h), payload, len);
    size_t n = sizeof(h) + len;
    const uint16_t crc = link_crc16(raw, n);
    raw[n++] = (uint8_t)crc;
    raw[n++] = (uint8_t)(crc >> 8);

    // COBS; n < 254, so one code byte per zero is enough
    size_t code = 0, w = 1;
    for (size_t i = 0; i < n; i++) {
        if (raw[i] == 0) {
            out[code] = (uint8_t)(w - code);
            code = w++;
        } else {
            out[w++] = raw[i];
        }
    }
    out[code] = (uint8_t)(w - code);
    out[w++] = 0;
    return w;
}

int link_unframe(uint8_t *f, size_t len, link_header_t *header, const uint8_t **payload)
{
    size_t r = 0, w = 0;
    while (r < len) {
        const uint8_t code = f[r++];
        if (code == 0 || r + code - 1 > len) {
            return -1;
        }
        for (int i = 1; i < code; i++) {
            f[w++] = f[r++]; // w never passes r
        }
        if (r < len && code < 0xFF) {
            f[w++] = 0;
        }
    }
    if (w < sizeof(link_header_t) + 2 || link_crc16(f, w - 2) != (f[w - 2] | f[w - 1] << 8)) {
        return -1;
    }
    if (f[0] != LINK_VERSION) {
        return -1;
    }
    *header = (link_header_t){.version = f[0], .type = f[1], .seq = (uint16_t)(f[2] | f[3] << 8)};
    for (int i = 0; i < 8; i++) {
        header->t_us |= (uint64_t)f[4 + i] << (8 * i);
    }
    *payload = f + sizeof(link_header_t);
    return (int)(w - 2 - sizeof(link_header_t));
}

int link_rx_byte(link_rx_t *rx, uint8_t b, link_header_t *header, const uint8_t **payload)
{
    if (b != 0) {
        rx->len = rx->len < sizeof(rx->frame) ? rx->len + 1 : rx->len; // an overlong frame fails its CRC
        rx->frame[rx->len - 1] = b;
        return -1;
    }
    const size_t len = rx->len;
    rx->len = 0;
    return link_unframe(rx->frame, len, header, payload);
}
