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

/* -------------------------------------------------------------- parameters */

static void put_f32(uint8_t *p, float v)
{
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    put_u32(p, bits);
}

static float get_f32(const uint8_t *p)
{
    uint32_t bits = get_u32(p);
    float v;
    memcpy(&v, &bits, sizeof(v));
    return v;
}

static int is_finite_f32(const uint8_t *p)
{
    return (get_u32(p) & 0x7F800000u) != 0x7F800000u;
}

/* n (<= 16), then n x (len, text), nothing left over, 128 bytes at most. */
static int enum_items_valid(const uint8_t *v, size_t len)
{
    size_t pos = 1;

    if (v == NULL || len == 0u || len > 128u || v[0] > 16u) {
        return 0;
    }
    for (unsigned i = 0; i < v[0]; i++) {
        if (pos >= len || len - pos - 1u < v[pos]) {
            return 0;
        }
        pos += 1u + (size_t)v[pos];
    }
    return pos == len;
}

int dfe_enum_item(dfe_str enum_items, unsigned i, dfe_str *out)
{
    const uint8_t *v = (const uint8_t *)enum_items.ptr;
    size_t pos = 1;

    if (out == NULL || !enum_items_valid(v, enum_items.len) || i >= v[0]) {
        return 0;
    }
    while (i-- > 0u) {
        pos += 1u + (size_t)v[pos];
    }
    out->len = v[pos];
    out->ptr = (const char *)(v + pos + 1u);
    return 1;
}

static int identity_valid(const dfe_identity *id)
{
    return id != NULL && id->name.len >= 1u && id->name.len <= caps_max[0] &&
           id->core_version.len >= 1u && id->core_version.len <= caps_max[1] &&
           id->fw_version.len >= 1u && id->fw_version.len <= caps_max[2];
}

int dfe_desc_begin(dfe_desc_writer *w, const dfe_desc_header *header,
                   const dfe_identity *identity, uint8_t *out, size_t cap)
{
    size_t reserve = 0;

    if (w == NULL || header == NULL || out == NULL) {
        return 0;
    }
    if (header->first_index == 0u) {
        if (!identity_valid(identity)) {
            return 0;
        }
        reserve = 6u + (size_t)identity->name.len + identity->core_version.len +
                  identity->fw_version.len;
    }
    if (cap < DFE_DESC_HEADER_SIZE + reserve) {
        return 0;
    }
    put_u16(out, header->first_index);
    put_u16(out + 2, 0);
    put_u16(out + 4, header->params_left);
    put_u32(out + 6, header->layout_fp);
    w->buf = out;
    w->cap = cap;
    w->pos = DFE_DESC_HEADER_SIZE;
    w->reserve = reserve;
    w->identity = header->first_index == 0u ? identity : NULL;
    return 1;
}

static int put_item(uint8_t *tail, size_t cap, size_t *pos, uint8_t tag,
                    dfe_str s, size_t max_len)
{
    if (s.len == 0u) {
        return 1;
    }
    return s.len <= max_len && dfe_proto_tlv_put(tail, cap, pos, tag, s.ptr, s.len);
}

int dfe_desc_add(dfe_desc_writer *w, const dfe_param_desc *p)
{
    uint8_t tail[255];
    size_t n = 0;
    uint8_t two[2];
    uint8_t *o;
    size_t need;

    if (w == NULL || p == NULL || p->id.ptr == NULL ||
        p->id.len == 0u || p->id.len > DFE_ID_MAX) {
        return 0;
    }
    if (p->enum_items.len != 0u &&
        !enum_items_valid((const uint8_t *)p->enum_items.ptr, p->enum_items.len)) {
        return 0;
    }
    if (p->type == DFE_TYPE_ENUM && p->enum_items.len == 0u) {
        return 0;
    }
    if (!put_item(tail, sizeof(tail), &n, DFE_TAG_DESC_ENUM_ITEMS, p->enum_items, 128u) ||
        !put_item(tail, sizeof(tail), &n, DFE_TAG_DESC_GROUP, p->group, 39u) ||
        !put_item(tail, sizeof(tail), &n, DFE_TAG_DESC_LABEL, p->label, 31u) ||
        !put_item(tail, sizeof(tail), &n, DFE_TAG_DESC_UNIT, p->unit, 15u)) {
        return 0;
    }
    if (p->has_ui_hint) {
        two[0] = p->ui_widget;
        two[1] = p->ui_flags;
        if (!dfe_proto_tlv_put(tail, sizeof(tail), &n, DFE_TAG_DESC_UI_HINT, two, 2)) {
            return 0;
        }
    }
    if (p->has_precision) {
        if (p->precision > 6u ||
            !dfe_proto_tlv_put(tail, sizeof(tail), &n, DFE_TAG_DESC_PRECISION, &p->precision, 1)) {
            return 0;
        }
    }
    need = 29u + (size_t)p->id.len + 1u + n;
    if (w->cap - w->reserve - w->pos < need) {
        return 0;
    }
    o = w->buf + w->pos;
    put_u16(o, p->index);
    put_u16(o + 2, p->slot);
    o[4] = p->type;
    o[5] = p->scale;
    o[6] = p->flags;
    o[7] = 4; /* value_size */
    put_f32(o + 8, p->min);
    put_f32(o + 12, p->max);
    put_f32(o + 16, p->def);
    put_f32(o + 20, p->step);
    put_f32(o + 24, p->smooth_ms);
    o[28] = p->id.len;
    memcpy(o + 29, p->id.ptr, p->id.len);
    o[29 + p->id.len] = (uint8_t)n;
    memcpy(o + 30 + p->id.len, tail, n);
    w->pos += need;
    put_u16(w->buf + 2, (uint16_t)(get_u16(w->buf + 2) + 1u));
    return 1;
}

size_t dfe_desc_finish(dfe_desc_writer *w, uint16_t params_left)
{
    if (w == NULL) {
        return 0;
    }
    put_u16(w->buf + 4, params_left);
    if (w->identity != NULL) {
        const dfe_identity *id = w->identity;
        if (!dfe_proto_tlv_put(w->buf, w->cap, &w->pos, caps_tag[0], id->name.ptr, id->name.len) ||
            !dfe_proto_tlv_put(w->buf, w->cap, &w->pos, caps_tag[1], id->core_version.ptr,
                               id->core_version.len) ||
            !dfe_proto_tlv_put(w->buf, w->cap, &w->pos, caps_tag[2], id->fw_version.ptr,
                               id->fw_version.len)) {
            return 0;
        }
        w->identity = NULL;
    }
    return w->pos;
}

/* Store a known item once, within its size. */
static int take(dfe_str *field, const dfe_proto_tlv *item, size_t max_len)
{
    if (field->len != 0u || item->len == 0u || item->len > max_len) {
        return 0;
    }
    field->ptr = (const char *)item->value;
    field->len = item->len;
    return 1;
}

int dfe_desc_next(const uint8_t *payload, size_t len, size_t *pos, dfe_param_desc *out)
{
    const uint8_t *o;
    dfe_proto_tlv item;
    size_t id_len;
    size_t tail_len;
    size_t tail_pos = 0;
    int rc;

    if (payload == NULL || pos == NULL || out == NULL || *pos > len || len - *pos < 30u) {
        return 0;
    }
    o = payload + *pos;
    id_len = o[28];
    if (o[7] != 4u || id_len == 0u || id_len > DFE_ID_MAX || len - *pos < 30u + id_len) {
        return 0;
    }
    tail_len = o[29 + id_len];
    if (len - *pos - 30u - id_len < tail_len) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->index = get_u16(o);
    out->slot = get_u16(o + 2);
    out->type = o[4];
    out->scale = o[5];
    out->flags = o[6];
    out->min = get_f32(o + 8);
    out->max = get_f32(o + 12);
    out->def = get_f32(o + 16);
    out->step = get_f32(o + 20);
    out->smooth_ms = get_f32(o + 24);
    out->id.ptr = (const char *)(o + 29);
    out->id.len = (uint8_t)id_len;
    while ((rc = dfe_proto_tlv_next(o + 30 + id_len, tail_len, &tail_pos, &item)) == 1) {
        int ok = 1;
        switch (item.tag) {
        case DFE_TAG_DESC_ENUM_ITEMS:
            ok = take(&out->enum_items, &item, 128u) && enum_items_valid(item.value, item.len);
            break;
        case DFE_TAG_DESC_GROUP:
            ok = take(&out->group, &item, 39u);
            break;
        case DFE_TAG_DESC_LABEL:
            ok = take(&out->label, &item, 31u);
            break;
        case DFE_TAG_DESC_UNIT:
            ok = take(&out->unit, &item, 15u);
            break;
        case DFE_TAG_DESC_UI_HINT:
            ok = !out->has_ui_hint && item.len == 2u;
            if (ok) {
                out->has_ui_hint = 1;
                out->ui_widget = item.value[0];
                out->ui_flags = item.value[1];
            }
            break;
        case DFE_TAG_DESC_PRECISION:
            ok = !out->has_precision && item.len == 1u && item.value[0] <= 6u;
            if (ok) {
                out->has_precision = 1;
                out->precision = item.value[0];
            }
            break;
        default:
            break;
        }
        if (!ok) {
            return 0;
        }
    }
    if (rc != 0 || (out->type == DFE_TYPE_ENUM && out->enum_items.len == 0u)) {
        return 0;
    }
    *pos += 30u + id_len + tail_len;
    return 1;
}

int dfe_desc_parse(const uint8_t *payload, size_t len, dfe_desc_header *out,
                   dfe_identity *identity)
{
    dfe_param_desc param;
    dfe_proto_tlv item;
    size_t pos = DFE_DESC_HEADER_SIZE;
    int rc;

    if (payload == NULL || out == NULL || identity == NULL || len < DFE_DESC_HEADER_SIZE) {
        return 0;
    }
    memset(identity, 0, sizeof(*identity));
    out->first_index = get_u16(payload);
    out->count = get_u16(payload + 2);
    out->params_left = get_u16(payload + 4);
    out->layout_fp = get_u32(payload + 6);
    for (uint16_t i = 0; i < out->count; i++) {
        if (!dfe_desc_next(payload, len, &pos, &param)) {
            return 0;
        }
    }
    if (out->first_index != 0u) {
        return 1;
    }
    while ((rc = dfe_proto_tlv_next(payload, len, &pos, &item)) == 1) {
        int ok = 1;
        if (item.tag == caps_tag[0]) {
            ok = take(&identity->name, &item, caps_max[0]);
        } else if (item.tag == caps_tag[1]) {
            ok = take(&identity->core_version, &item, caps_max[1]);
        } else if (item.tag == caps_tag[2]) {
            ok = take(&identity->fw_version, &item, caps_max[2]);
        }
        if (!ok) {
            return 0;
        }
    }
    return rc == 0 && identity_valid(identity);
}

size_t dfe_state_build(const dfe_state_header *header, const float *values,
                       uint8_t *out, size_t cap)
{
    size_t len;

    if (header == NULL || out == NULL || header->count > DFE_STATE_MAX_VALUES ||
        (values == NULL && header->count != 0u)) {
        return 0;
    }
    len = DFE_STATE_HEADER_SIZE + 4u * (size_t)header->count;
    if (cap < len) {
        return 0;
    }
    put_u16(out, header->first_index);
    put_u16(out + 2, header->count);
    put_u16(out + 4, header->params_left);
    put_u32(out + 6, header->layout_fp);
    put_u32(out + 10, header->state_revision);
    for (unsigned i = 0; i < header->count; i++) {
        put_f32(out + DFE_STATE_HEADER_SIZE + 4u * i, values[i]);
    }
    return len;
}

int dfe_state_parse(const uint8_t *payload, size_t len, dfe_state_header *out)
{
    if (payload == NULL || out == NULL || len < DFE_STATE_HEADER_SIZE) {
        return 0;
    }
    out->first_index = get_u16(payload);
    out->count = get_u16(payload + 2);
    out->params_left = get_u16(payload + 4);
    out->layout_fp = get_u32(payload + 6);
    out->state_revision = get_u32(payload + 10);
    return out->count <= DFE_STATE_MAX_VALUES &&
           len - DFE_STATE_HEADER_SIZE >= 4u * (size_t)out->count;
}

float dfe_state_value(const uint8_t *payload, unsigned i)
{
    return get_f32(payload + DFE_STATE_HEADER_SIZE + 4u * i);
}

size_t dfe_set_param_build(const dfe_set_param *in, uint8_t *out, size_t cap)
{
    size_t pos;
    uint8_t revision[4];

    if (in == NULL || out == NULL || in->by_id > 1u) {
        return 0;
    }
    if (in->by_id) {
        if (in->id.ptr == NULL || in->id.len == 0u || in->id.len > DFE_ID_MAX ||
            cap < 6u + (size_t)in->id.len) {
            return 0;
        }
        out[1] = in->id.len;
        memcpy(out + 2, in->id.ptr, in->id.len);
        pos = 2u + (size_t)in->id.len;
    } else {
        if (cap < 11u) {
            return 0;
        }
        put_u16(out + 1, in->index);
        put_u32(out + 3, in->layout_fp);
        pos = 7;
    }
    out[0] = in->by_id;
    put_f32(out + pos, in->value);
    if (!is_finite_f32(out + pos)) {
        return 0;
    }
    pos += 4;
    if (in->has_expected_revision) {
        put_u32(revision, in->expected_revision);
        if (!dfe_proto_tlv_put(out, cap, &pos, DFE_TAG_EXPECTED_REVISION, revision, 4)) {
            return 0;
        }
    }
    return pos;
}

int dfe_set_param_parse(const uint8_t *payload, size_t len, dfe_set_param *out)
{
    dfe_proto_tlv item;
    size_t pos;
    int rc;

    if (payload == NULL || out == NULL || len < 2u || payload[0] > 1u) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->by_id = payload[0];
    if (out->by_id) {
        size_t n = payload[1];
        if (n == 0u || n > DFE_ID_MAX || len < 6u + n) {
            return 0;
        }
        out->id.ptr = (const char *)(payload + 2);
        out->id.len = (uint8_t)n;
        pos = 2u + n;
    } else {
        if (len < 11u) {
            return 0;
        }
        out->index = get_u16(payload + 1);
        out->layout_fp = get_u32(payload + 3);
        pos = 7;
    }
    if (!is_finite_f32(payload + pos)) {
        return 0;
    }
    out->value = get_f32(payload + pos);
    pos += 4;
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

size_t dfe_param_event_build(const dfe_param_event *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < DFE_PARAM_SIZE) {
        return 0;
    }
    put_u16(out, in->index);
    put_f32(out + 2, in->value);
    put_u32(out + 6, in->layout_fp);
    put_u32(out + 10, in->state_revision);
    put_u32(out + 14, in->origin_session_id);
    return DFE_PARAM_SIZE;
}

int dfe_param_event_parse(const uint8_t *payload, size_t len, dfe_param_event *out)
{
    if (payload == NULL || out == NULL || len < DFE_PARAM_SIZE) {
        return 0;
    }
    out->index = get_u16(payload);
    out->value = get_f32(payload + 2);
    out->layout_fp = get_u32(payload + 6);
    out->state_revision = get_u32(payload + 10);
    out->origin_session_id = get_u32(payload + 14);
    return 1;
}

/* ------------------------------------------------------------ fingerprints */

uint32_t dfe_fp_add(uint32_t fp, const char *str, size_t len)
{
    for (size_t i = 0; str != NULL && i < len; i++) {
        fp = (fp ^ (uint8_t)str[i]) * 0x01000193u;
    }
    return fp * 0x01000193u; /* the terminating zero byte */
}

int dfe_id_is_service(const char *id, size_t len)
{
    for (size_t i = 0; id != NULL && i + 1u < len; i++) {
        if (id[i] == '.') {
            return id[i + 1u] == '_';
        }
    }
    return 0;
}
