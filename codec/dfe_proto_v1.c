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

/* ------------------------------------------------------------ capabilities */

#define CAPS_ITEMS 3

static const uint8_t caps_tag[CAPS_ITEMS] = {
    DFE_TAG_CAPS_NAME, DFE_TAG_CAPS_CORE_VERSION, DFE_TAG_CAPS_FW_VERSION
};
static const uint8_t caps_max[CAPS_ITEMS] = { 31u, 23u, 23u };

static dfe_str *caps_field(dfe_caps *c, int i)
{
    return i == 0 ? &c->name : i == 1 ? &c->core_version : &c->fw_version;
}

size_t dfe_caps_build(const dfe_caps *in, uint8_t *out, size_t cap)
{
    dfe_caps copy;
    size_t pos = DFE_CAPS_FIXED_SIZE;

    if (in == NULL || out == NULL || cap < DFE_CAPS_FIXED_SIZE) {
        return 0;
    }
    copy = *in;
    out[0] = copy.dsp_proto_version;
    put_u32(out + 1, copy.layout_fp);
    put_u16(out + 5, copy.param_count);
    put_u16(out + 7, copy.slot_count);
    put_u32(out + 9, copy.feature_bits);
    put_u32(out + 13, copy.max_rate_hz);
    out[17] = copy.slot_bits_mask;
    for (int i = 0; i < CAPS_ITEMS; i++) {
        const dfe_str *s = caps_field(&copy, i);
        if (s->len == 0u || s->len > caps_max[i] ||
            !dfe_proto_tlv_put(out, cap, &pos, caps_tag[i], s->ptr, s->len)) {
            return 0;
        }
    }
    return pos;
}

int dfe_caps_parse(const uint8_t *payload, size_t len, dfe_caps *out)
{
    dfe_proto_tlv item;
    size_t pos = DFE_CAPS_FIXED_SIZE;
    int rc;

    if (payload == NULL || out == NULL || len < DFE_CAPS_FIXED_SIZE) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->dsp_proto_version = payload[0];
    out->layout_fp = get_u32(payload + 1);
    out->param_count = get_u16(payload + 5);
    out->slot_count = get_u16(payload + 7);
    out->feature_bits = get_u32(payload + 9);
    out->max_rate_hz = get_u32(payload + 13);
    out->slot_bits_mask = payload[17];
    while ((rc = dfe_proto_tlv_next(payload, len, &pos, &item)) == 1) {
        for (int i = 0; i < CAPS_ITEMS; i++) {
            dfe_str *s;
            if (item.tag != caps_tag[i]) {
                continue;
            }
            s = caps_field(out, i);
            if (item.len == 0u || item.len > caps_max[i] || s->len != 0u) {
                return 0;
            }
            s->ptr = (const char *)item.value;
            s->len = item.len;
            break;
        }
    }
    return rc == 0 && out->name.len != 0u && out->core_version.len != 0u &&
           out->fw_version.len != 0u;
}

/* ------------------------------------------------------------------ blocks */

size_t dfe_range_request_build(const dfe_range_request *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < DFE_RANGE_REQUEST_SIZE) {
        return 0;
    }
    put_u16(out, in->first_index);
    put_u16(out + 2, in->max_count);
    return DFE_RANGE_REQUEST_SIZE;
}

int dfe_range_request_parse(const uint8_t *payload, size_t len, dfe_range_request *out)
{
    if (payload == NULL || out == NULL || len != DFE_RANGE_REQUEST_SIZE) {
        return 0;
    }
    out->first_index = get_u16(payload);
    out->max_count = get_u16(payload + 2);
    return 1;
}

size_t dfe_block_desc_begin(const dfe_block_desc_header *header, uint8_t *out, size_t cap)
{
    if (header == NULL || out == NULL || cap < DFE_BLOCK_DESC_HEADER_SIZE) {
        return 0;
    }
    put_u16(out, header->first_index);
    put_u16(out + 2, 0);
    put_u16(out + 4, header->slots_left);
    put_u32(out + 6, header->layout_fp);
    put_u32(out + 10, header->state_revision);
    return DFE_BLOCK_DESC_HEADER_SIZE;
}

int dfe_block_desc_add(const dfe_block_record *record, uint8_t *out, size_t cap, size_t *pos)
{
    size_t p;
    size_t need;

    if (record == NULL || out == NULL || pos == NULL ||
        record->name.ptr == NULL || record->type_id.ptr == NULL ||
        record->name.len == 0u || record->name.len > DFE_NAME_MAX ||
        record->type_id.len == 0u || record->type_id.len > DFE_NAME_MAX) {
        return 0;
    }
    p = *pos;
    need = 6u + (size_t)record->name.len + (size_t)record->type_id.len;
    if (p > cap || cap - p < need) {
        return 0;
    }
    put_u16(out + p, record->slot);
    out[p + 2] = record->flags;
    p += 3;
    out[p++] = record->name.len;
    memcpy(out + p, record->name.ptr, record->name.len);
    p += record->name.len;
    out[p++] = record->type_id.len;
    memcpy(out + p, record->type_id.ptr, record->type_id.len);
    p += record->type_id.len;
    out[p++] = 0; /* tlv_len */
    put_u16(out + 2, (uint16_t)(get_u16(out + 2) + 1u));
    *pos = p;
    return 1;
}

void dfe_block_desc_set_left(uint8_t *out, uint16_t slots_left)
{
    if (out != NULL) {
        put_u16(out + 4, slots_left);
    }
}

/* Length-prefixed name of 1..31 bytes. */
static int get_name(const uint8_t *buf, size_t len, size_t *pos, dfe_str *out)
{
    size_t p = *pos;
    uint8_t n;

    if (p >= len) {
        return 0;
    }
    n = buf[p++];
    if (n == 0u || n > DFE_NAME_MAX || len - p < n) {
        return 0;
    }
    out->ptr = (const char *)(buf + p);
    out->len = n;
    *pos = p + n;
    return 1;
}

int dfe_block_desc_next(const uint8_t *payload, size_t len, size_t *pos, dfe_block_record *out)
{
    dfe_proto_tlv item;
    size_t p;
    size_t tail;
    size_t tail_pos = 0;
    int rc;

    if (payload == NULL || pos == NULL || out == NULL || *pos > len || len - *pos < 3u) {
        return 0;
    }
    p = *pos;
    out->slot = get_u16(payload + p);
    out->flags = payload[p + 2];
    p += 3;
    if (!get_name(payload, len, &p, &out->name) ||
        !get_name(payload, len, &p, &out->type_id) || p >= len) {
        return 0;
    }
    tail = payload[p++];
    if (len - p < tail) {
        return 0;
    }
    /* No tags are defined in 1.0: check the structure and skip. */
    while ((rc = dfe_proto_tlv_next(payload + p, tail, &tail_pos, &item)) == 1) {
    }
    if (rc != 0) {
        return 0;
    }
    *pos = p + tail;
    return 1;
}

int dfe_block_desc_parse(const uint8_t *payload, size_t len, dfe_block_desc_header *out)
{
    dfe_block_record record;
    size_t pos = DFE_BLOCK_DESC_HEADER_SIZE;

    if (payload == NULL || out == NULL || len < DFE_BLOCK_DESC_HEADER_SIZE) {
        return 0;
    }
    out->first_index = get_u16(payload);
    out->count = get_u16(payload + 2);
    out->slots_left = get_u16(payload + 4);
    out->layout_fp = get_u32(payload + 6);
    out->state_revision = get_u32(payload + 10);
    for (uint16_t i = 0; i < out->count; i++) {
        if (!dfe_block_desc_next(payload, len, &pos, &record)) {
            return 0;
        }
    }
    return 1;
}

size_t dfe_set_block_build(const dfe_set_block *in, uint8_t *out, size_t cap)
{
    size_t pos = 7;
    uint8_t revision[4];

    if (in == NULL || out == NULL || cap < pos || in->enabled > 1u) {
        return 0;
    }
    put_u16(out, in->slot);
    out[2] = in->enabled;
    put_u32(out + 3, in->layout_fp);
    if (in->has_expected_revision) {
        put_u32(revision, in->expected_revision);
        if (!dfe_proto_tlv_put(out, cap, &pos, DFE_TAG_EXPECTED_REVISION, revision, 4)) {
            return 0;
        }
    }
    return pos;
}

int dfe_set_block_parse(const uint8_t *payload, size_t len, dfe_set_block *out)
{
    dfe_proto_tlv item;
    size_t pos = 7;
    int rc;

    if (payload == NULL || out == NULL || len < pos || payload[2] > 1u) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->slot = get_u16(payload);
    out->enabled = payload[2];
    out->layout_fp = get_u32(payload + 3);
    while ((rc = dfe_proto_tlv_next(payload, len, &pos, &item)) == 1) {
        if (item.tag != DFE_TAG_EXPECTED_REVISION || item.len != 4u ||
            out->has_expected_revision) {
            return 0;
        }
        out->has_expected_revision = 1;
        out->expected_revision = get_u32(item.value);
    }
    return rc == 0;
}

size_t dfe_block_event_build(const dfe_block_event *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < DFE_BLOCK_EVENT_SIZE) {
        return 0;
    }
    put_u16(out, in->slot);
    out[2] = in->flags;
    put_u32(out + 3, in->layout_fp);
    put_u32(out + 7, in->state_revision);
    put_u32(out + 11, in->origin_session_id);
    return DFE_BLOCK_EVENT_SIZE;
}

int dfe_block_event_parse(const uint8_t *payload, size_t len, dfe_block_event *out)
{
    if (payload == NULL || out == NULL || len < DFE_BLOCK_EVENT_SIZE) {
        return 0;
    }
    out->slot = get_u16(payload);
    out->flags = payload[2];
    out->layout_fp = get_u32(payload + 3);
    out->state_revision = get_u32(payload + 7);
    out->origin_session_id = get_u32(payload + 11);
    return 1;
}
