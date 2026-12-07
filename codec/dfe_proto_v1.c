/*
 * SPDX-License-Identifier: MIT
 *
 * dfe_proto_v1.c - see dfe_proto_v1.h. All fields are little-endian and are
 * read and written byte by byte.
 */
#include "dfe_proto_v1.h"

#include <string.h>

static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)(v >> 8);
}

static void put_u32(uint8_t *p, uint32_t v)
{
    put_u16(p, (uint16_t)(v & 0xFFFFu));
    put_u16(p + 2, (uint16_t)(v >> 16));
}

static uint16_t get_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}

static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)get_u16(p) | ((uint32_t)get_u16(p + 2) << 16);
}

size_t dfe_pong_build(const dfe_pong *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < DFE_PONG_SIZE) {
        return 0;
    }
    out[0] = in->protocol;
    out[1] = in->fw_major;
    out[2] = in->fw_minor;
    put_u16(out + 3, in->fw_build);
    return DFE_PONG_SIZE;
}

int dfe_pong_parse(const uint8_t *payload, size_t len, dfe_pong *out)
{
    if (payload == NULL || out == NULL || len < DFE_PONG_SIZE) {
        return 0;
    }
    out->protocol = payload[0];
    out->fw_major = payload[1];
    out->fw_minor = payload[2];
    out->fw_build = get_u16(payload + 3);
    return 1;
}

size_t dfe_protocol_info_build(const dfe_protocol_info *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < DFE_PROTOCOL_INFO_SIZE) {
        return 0;
    }
    out[0] = in->major;
    out[1] = in->minor;
    out[2] = in->patch;
    out[3] = in->min_compatible_minor;
    put_u16(out + 4, in->max_payload);
    out[6] = in->max_inflight;
    put_u16(out + 7, in->transport_bits);
    put_u32(out + 9, in->feature_bits);
    put_u32(out + 13, in->session_id);
    put_u32(out + 17, in->state_revision);
    return DFE_PROTOCOL_INFO_SIZE;
}

int dfe_protocol_info_parse(const uint8_t *payload, size_t len, dfe_protocol_info *out)
{
    if (payload == NULL || out == NULL || len < DFE_PROTOCOL_INFO_SIZE) {
        return 0;
    }
    out->major = payload[0];
    out->minor = payload[1];
    out->patch = payload[2];
    out->min_compatible_minor = payload[3];
    out->max_payload = get_u16(payload + 4);
    out->max_inflight = payload[6];
    out->transport_bits = get_u16(payload + 7);
    out->feature_bits = get_u32(payload + 9);
    out->session_id = get_u32(payload + 13);
    out->state_revision = get_u32(payload + 17);
    return 1;
}

/* DEVICE_INFO string items in the order the builder writes them. */
#define DEV_ITEMS 6

static const struct {
    uint8_t tag;
    uint8_t max_len;
    uint8_t mandatory;
} dev_items[DEV_ITEMS] = {
    { DFE_TAG_DEV_NAME, 31u, 1u },
    { DFE_TAG_DEV_FW_VERSION, 23u, 1u },
    { DFE_TAG_DEV_MODEL, 31u, 0u },
    { DFE_TAG_DEV_HW_VERSION, 23u, 0u },
    { DFE_TAG_DEV_MANUFACTURER, 31u, 0u },
    { DFE_TAG_DEV_SERIAL, 31u, 0u },
};

static dfe_str *dev_field(dfe_device_info *d, int i)
{
    switch (i) {
    case 0: return &d->name;
    case 1: return &d->fw_version;
    case 2: return &d->model;
    case 3: return &d->hw_version;
    case 4: return &d->manufacturer;
    default: return &d->serial;
    }
}

size_t dfe_device_info_build(const dfe_device_info *in, uint8_t *out, size_t cap)
{
    dfe_device_info copy;
    size_t pos = DFE_DEVICE_INFO_FIXED_SIZE;

    if (in == NULL || out == NULL || cap < DFE_DEVICE_INFO_FIXED_SIZE) {
        return 0;
    }
    copy = *in;
    memcpy(out, copy.device_id, DFE_DEVICE_ID_SIZE);
    put_u32(out + 16, copy.boot_id);
    out[20] = copy.device_class;
    out[21] = copy.max_sessions;
    out[22] = copy.active_sessions;
    out[23] = copy.flags;
    for (int i = 0; i < DEV_ITEMS; i++) {
        const dfe_str *s = dev_field(&copy, i);
        if (s->len == 0u) {
            if (dev_items[i].mandatory) {
                return 0;
            }
            continue;
        }
        if (s->len > dev_items[i].max_len ||
            !dfe_proto_tlv_put(out, cap, &pos, dev_items[i].tag, s->ptr, s->len)) {
            return 0;
        }
    }
    return pos;
}

int dfe_device_info_parse(const uint8_t *payload, size_t len, dfe_device_info *out)
{
    dfe_proto_tlv item;
    size_t pos = DFE_DEVICE_INFO_FIXED_SIZE;
    int rc;

    if (payload == NULL || out == NULL || len < DFE_DEVICE_INFO_FIXED_SIZE) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    memcpy(out->device_id, payload, DFE_DEVICE_ID_SIZE);
    out->boot_id = get_u32(payload + 16);
    out->device_class = payload[20];
    out->max_sessions = payload[21];
    out->active_sessions = payload[22];
    out->flags = payload[23];
    while ((rc = dfe_proto_tlv_next(payload, len, &pos, &item)) == 1) {
        for (int i = 0; i < DEV_ITEMS; i++) {
            dfe_str *s;
            if (item.tag != dev_items[i].tag) {
                continue;
            }
            s = dev_field(out, i);
            /* empty, too long or repeated: the frame is damaged */
            if (item.len == 0u || item.len > dev_items[i].max_len || s->len != 0u) {
                return 0;
            }
            s->ptr = (const char *)item.value;
            s->len = item.len;
            break;
        }
    }
    return rc == 0 && out->name.len != 0u && out->fw_version.len != 0u;
}
