// SPDX-License-Identifier: GPL-3.0-or-later
#include "link.h"

#include <string.h>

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
    uint8_t raw[sizeof(link_header_t) + LINK_MAX_PAYLOAD + 2];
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
