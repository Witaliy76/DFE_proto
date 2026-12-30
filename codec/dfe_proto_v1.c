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

/* ----------------------------------------------------- ACK, bypass, volume */

static int16_t get_i16(const uint8_t *p)
{
    uint16_t u = get_u16(p);
    return (int16_t)(u < 0x8000u ? (int)u : (int)u - 0x10000);
}

size_t dfe_ack_build(const dfe_ack *in, uint8_t *out, size_t cap)
{
    size_t pos = 2;

    if (in == NULL || out == NULL || cap < pos) {
        return 0;
    }
    out[0] = in->seq;
    out[1] = in->result;
    if (in->has_actual_rate &&
        !dfe_proto_tlv_put(out, cap, &pos, DFE_TAG_ACK_ACTUAL_RATE, &in->actual_rate_hz, 1)) {
        return 0;
    }
    return pos;
}

int dfe_ack_parse(const uint8_t *payload, size_t len, dfe_ack *out)
{
    dfe_proto_tlv item;
    size_t pos = 2;
    int rc;

    if (payload == NULL || out == NULL || len < pos) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->seq = payload[0];
    out->result = payload[1];
    while ((rc = dfe_proto_tlv_next(payload, len, &pos, &item)) == 1) {
        if (item.tag == DFE_TAG_ACK_ACTUAL_RATE) {
            if (item.len != 1u || out->has_actual_rate) {
                return 0;
            }
            out->has_actual_rate = 1;
            out->actual_rate_hz = item.value[0];
        }
    }
    return rc == 0;
}

/* Tail of a write command: nothing, or one EXPECTED_REVISION. */
static int get_revision_tail(const uint8_t *p, size_t len, size_t pos,
                             uint8_t *has, uint32_t *revision)
{
    dfe_proto_tlv item;
    int rc;

    while ((rc = dfe_proto_tlv_next(p, len, &pos, &item)) == 1) {
        if (item.tag != DFE_TAG_EXPECTED_REVISION || item.len != 4u || *has) {
            return 0;
        }
        *has = 1;
        *revision = get_u32(item.value);
    }
    return rc == 0;
}

static int put_revision_tail(uint8_t *out, size_t cap, size_t *pos, uint8_t has, uint32_t revision)
{
    uint8_t raw[4];

    if (!has) {
        return 1;
    }
    put_u32(raw, revision);
    return dfe_proto_tlv_put(out, cap, pos, DFE_TAG_EXPECTED_REVISION, raw, 4);
}

int dfe_bypass_cmd_build(const dfe_bypass_cmd *in, uint8_t *out, size_t cap, size_t *len)
{
    size_t pos = 0;

    if (in == NULL || len == NULL) {
        return 0;
    }
    if (in->is_write) {
        if (out == NULL || cap < 1u || in->on > 1u) {
            return 0;
        }
        out[0] = in->on;
        pos = 1;
        if (!put_revision_tail(out, cap, &pos, in->has_expected_revision, in->expected_revision)) {
            return 0;
        }
    }
    *len = pos;
    return 1;
}

int dfe_bypass_cmd_parse(const uint8_t *payload, size_t len, dfe_bypass_cmd *out)
{
    if (out == NULL || (payload == NULL && len != 0u)) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    if (len == 0u) {
        return 1;
    }
    out->is_write = 1;
    out->on = payload[0];
    return out->on <= 1u && get_revision_tail(payload, len, 1, &out->has_expected_revision,
                                              &out->expected_revision);
}

int dfe_volume_cmd_build(const dfe_volume_cmd *in, uint8_t *out, size_t cap, size_t *len)
{
    size_t pos = 0;

    if (in == NULL || len == NULL) {
        return 0;
    }
    if (in->is_write) {
        if (out == NULL || cap < 4u || in->mute > 1u) {
            return 0;
        }
        put_u16(out, (uint16_t)in->volume_cdb);
        out[2] = in->mute;
        out[3] = (uint8_t)in->balance_db;
        pos = 4;
        if (!put_revision_tail(out, cap, &pos, in->has_expected_revision, in->expected_revision)) {
            return 0;
        }
    }
    *len = pos;
    return 1;
}

static int8_t to_i8(uint8_t u)
{
    return (int8_t)(u < 0x80u ? (int)u : (int)u - 0x100);
}

int dfe_volume_cmd_parse(const uint8_t *payload, size_t len, dfe_volume_cmd *out)
{
    if (out == NULL || (payload == NULL && len != 0u)) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    if (len == 0u) {
        return 1;
    }
    if (len < 4u || payload[2] > 1u) {
        return 0;
    }
    out->is_write = 1;
    out->volume_cdb = get_i16(payload);
    out->mute = payload[2];
    out->balance_db = to_i8(payload[3]);
    return get_revision_tail(payload, len, 4, &out->has_expected_revision, &out->expected_revision);
}

size_t dfe_bypass_state_build(const dfe_bypass_state *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < DFE_BYPASS_STATE_SIZE) {
        return 0;
    }
    out[0] = in->on;
    out[1] = in->transitioning;
    put_u32(out + 2, in->state_revision);
    put_u32(out + 6, in->origin_session_id);
    return DFE_BYPASS_STATE_SIZE;
}

int dfe_bypass_state_parse(const uint8_t *payload, size_t len, dfe_bypass_state *out)
{
    if (payload == NULL || out == NULL || len < DFE_BYPASS_STATE_SIZE) {
        return 0;
    }
    out->on = payload[0];
    out->transitioning = payload[1];
    out->state_revision = get_u32(payload + 2);
    out->origin_session_id = get_u32(payload + 6);
    return 1;
}

size_t dfe_volume_state_build(const dfe_volume_state *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < DFE_VOLUME_STATE_SIZE) {
        return 0;
    }
    put_u16(out, (uint16_t)in->volume_cdb);
    out[2] = in->mute;
    out[3] = (uint8_t)in->balance_db;
    out[4] = in->owner;
    put_u32(out + 5, in->state_revision);
    put_u32(out + 9, in->origin_session_id);
    return DFE_VOLUME_STATE_SIZE;
}

int dfe_volume_state_parse(const uint8_t *payload, size_t len, dfe_volume_state *out)
{
    if (payload == NULL || out == NULL || len < DFE_VOLUME_STATE_SIZE) {
        return 0;
    }
    out->volume_cdb = get_i16(payload);
    out->mute = payload[2];
    out->balance_db = to_i8(payload[3]);
    out->owner = payload[4];
    out->state_revision = get_u32(payload + 5);
    out->origin_session_id = get_u32(payload + 9);
    return 1;
}

/* ------------------------------------------------------------------ meters */

size_t dfe_subscribe_build(const dfe_subscribe *in, uint8_t *out, size_t cap)
{
    size_t len = 3;

    if (in == NULL || out == NULL) {
        return 0;
    }
    if (in->streams_mask & DFE_STREAM_BLOCK_METERS) {
        if (in->mask == NULL || in->mask_len == 0u || in->mask_len > 32u) {
            return 0;
        }
        len = 8u + (size_t)in->mask_len;
    }
    if (cap < len) {
        return 0;
    }
    put_u16(out, in->streams_mask);
    out[2] = in->rate_hz;
    if (len > 3u) {
        put_u32(out + 3, in->meters_fp);
        out[7] = in->mask_len;
        memcpy(out + 8, in->mask, in->mask_len);
    }
    return len;
}

int dfe_subscribe_parse(const uint8_t *payload, size_t len, dfe_subscribe *out)
{
    if (payload == NULL || out == NULL || len < 3u) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->streams_mask = get_u16(payload);
    out->rate_hz = payload[2];
    if (!(out->streams_mask & DFE_STREAM_BLOCK_METERS)) {
        return len == 3u;
    }
    if (len < 9u || payload[7] == 0u || payload[7] > 32u || len != 8u + (size_t)payload[7]) {
        return 0;
    }
    out->meters_fp = get_u32(payload + 3);
    out->mask_len = payload[7];
    out->mask = payload + 8;
    return 1;
}

size_t dfe_meter_desc_begin(const dfe_meter_desc_header *header, uint8_t *out, size_t cap)
{
    if (header == NULL || out == NULL || cap < DFE_METER_DESC_HEADER_SIZE) {
        return 0;
    }
    put_u16(out, header->first_index);
    put_u16(out + 2, 0);
    put_u16(out + 4, header->meters_left);
    put_u32(out + 6, header->meters_fp);
    return DFE_METER_DESC_HEADER_SIZE;
}

int dfe_meter_desc_add(const dfe_meter_record *r, uint8_t *out, size_t cap, size_t *pos)
{
    size_t need;
    uint8_t *o;

    if (r == NULL || out == NULL || pos == NULL || r->id.ptr == NULL ||
        r->id.len == 0u || r->id.len > DFE_ID_MAX || r->unit.len > 15u ||
        (r->unit.len != 0u && r->unit.ptr == NULL)) {
        return 0;
    }
    need = 17u + (size_t)r->id.len + (size_t)r->unit.len;
    if (*pos > cap || cap - *pos < need) {
        return 0;
    }
    o = out + *pos;
    put_u16(o, r->index);
    put_u16(o + 2, r->slot);
    o[4] = r->kind;
    o[5] = r->value_type;
    put_f32(o + 6, r->min);
    put_f32(o + 10, r->max);
    o[14] = r->id.len;
    memcpy(o + 15, r->id.ptr, r->id.len);
    o += 15 + r->id.len;
    o[0] = r->unit.len;
    if (r->unit.len != 0u) {
        memcpy(o + 1, r->unit.ptr, r->unit.len);
    }
    o[1 + r->unit.len] = 0; /* tlv_len */
    put_u16(out + 2, (uint16_t)(get_u16(out + 2) + 1u));
    *pos += need;
    return 1;
}

void dfe_meter_desc_set_left(uint8_t *out, uint16_t meters_left)
{
    if (out != NULL) {
        put_u16(out + 4, meters_left);
    }
}

int dfe_meter_desc_next(const uint8_t *payload, size_t len, size_t *pos, dfe_meter_record *out)
{
    const uint8_t *o;
    dfe_proto_tlv item;
    size_t left;
    size_t id_len;
    size_t unit_len;
    size_t tail;
    size_t tail_pos = 0;
    int rc;

    if (payload == NULL || pos == NULL || out == NULL || *pos > len || len - *pos < 17u) {
        return 0;
    }
    o = payload + *pos;
    left = len - *pos;
    id_len = o[14];
    if (id_len == 0u || id_len > DFE_ID_MAX || left < 17u + id_len) {
        return 0;
    }
    unit_len = o[15 + id_len];
    if (unit_len > 15u || left < 17u + id_len + unit_len) {
        return 0;
    }
    tail = o[16 + id_len + unit_len];
    if (left - 17u - id_len - unit_len < tail) {
        return 0;
    }
    while ((rc = dfe_proto_tlv_next(o + 17 + id_len + unit_len, tail, &tail_pos, &item)) == 1) {
    }
    if (rc != 0) {
        return 0;
    }
    out->index = get_u16(o);
    out->slot = get_u16(o + 2);
    out->kind = o[4];
    out->value_type = o[5];
    out->min = get_f32(o + 6);
    out->max = get_f32(o + 10);
    out->id.ptr = (const char *)(o + 15);
    out->id.len = (uint8_t)id_len;
    out->unit.ptr = (const char *)(o + 16 + id_len);
    out->unit.len = (uint8_t)unit_len;
    *pos += 17u + id_len + unit_len + tail;
    return 1;
}

int dfe_meter_desc_parse(const uint8_t *payload, size_t len, dfe_meter_desc_header *out)
{
    dfe_meter_record record;
    size_t pos = DFE_METER_DESC_HEADER_SIZE;

    if (payload == NULL || out == NULL || len < DFE_METER_DESC_HEADER_SIZE) {
        return 0;
    }
    out->first_index = get_u16(payload);
    out->count = get_u16(payload + 2);
    out->meters_left = get_u16(payload + 4);
    out->meters_fp = get_u32(payload + 6);
    for (uint16_t i = 0; i < out->count; i++) {
        if (!dfe_meter_desc_next(payload, len, &pos, &record)) {
            return 0;
        }
    }
    return 1;
}

float dfe_bits_to_f32(uint32_t bits)
{
    float v;
    memcpy(&v, &bits, sizeof(v));
    return v;
}

uint32_t dfe_f32_to_bits(float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

#define KNOWN_STREAMS (DFE_STREAM_LEVELS | DFE_STREAM_EFFECTIVE | DFE_STREAM_BLOCK_METERS)

static void put_pairs(uint8_t *o, uint32_t fp, uint8_t count, const dfe_meter_value *v)
{
    put_u32(o, fp);
    o[4] = count;
    for (unsigned i = 0; i < count; i++) {
        put_u16(o + 5 + 6u * i, v[i].index);
        put_u32(o + 7 + 6u * i, v[i].bits);
    }
}

size_t dfe_meters_build(const dfe_meters *in, const dfe_meter_value *effective,
                        const dfe_meter_value *block, uint8_t *out, size_t cap)
{
    size_t len = 2;
    size_t pos = 2;
    uint16_t m;

    if (in == NULL || out == NULL) {
        return 0;
    }
    m = in->streams_mask;
    if ((m & ~KNOWN_STREAMS) != 0u ||
        ((m & DFE_STREAM_EFFECTIVE) && effective == NULL && in->effective_count != 0u) ||
        ((m & DFE_STREAM_BLOCK_METERS) && block == NULL && in->block_count != 0u)) {
        return 0;
    }
    len += (m & DFE_STREAM_LEVELS) ? 8u : 0u;
    len += (m & DFE_STREAM_EFFECTIVE) ? 5u + 6u * (size_t)in->effective_count : 0u;
    len += (m & DFE_STREAM_BLOCK_METERS) ? 5u + 6u * (size_t)in->block_count : 0u;
    if (len > cap || len > DFE_PROTO_MAX_PAYLOAD) {
        return 0;
    }
    put_u16(out, m);
    if (m & DFE_STREAM_LEVELS) {
        put_u16(out + pos, (uint16_t)in->peak_l);
        put_u16(out + pos + 2, (uint16_t)in->peak_r);
        put_u16(out + pos + 4, (uint16_t)in->rms_l);
        put_u16(out + pos + 6, (uint16_t)in->rms_r);
        pos += 8;
    }
    if (m & DFE_STREAM_EFFECTIVE) {
        put_pairs(out + pos, in->layout_fp, in->effective_count, effective);
        pos += 5u + 6u * (size_t)in->effective_count;
    }
    if (m & DFE_STREAM_BLOCK_METERS) {
        put_pairs(out + pos, in->meters_fp, in->block_count, block);
    }
    return len;
}

/* Locate one pair list at *pos and step over it. */
static int get_list(const uint8_t *p, size_t len, size_t *pos, uint32_t *fp,
                    uint8_t *count, size_t *first_pair)
{
    if (len - *pos < 5u) {
        return 0;
    }
    *fp = get_u32(p + *pos);
    *count = p[*pos + 4];
    *first_pair = *pos + 5u;
    if (len - *first_pair < 6u * (size_t)*count) {
        return 0;
    }
    *pos = *first_pair + 6u * (size_t)*count;
    return 1;
}

/* Reserved bits 1..4 would shift the data and are refused; bits above 6 would
   follow the known data and are ignored. */
static int walk_meters(const uint8_t *p, size_t len, dfe_meters *out,
                       size_t *effective_at, size_t *block_at)
{
    size_t pos = 2;

    if (p == NULL || len < 2u) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->streams_mask = get_u16(p);
    if (out->streams_mask & 0x001Eu) {
        return 0;
    }
    if (out->streams_mask & DFE_STREAM_LEVELS) {
        if (len - pos < 8u) {
            return 0;
        }
        out->peak_l = get_i16(p + pos);
        out->peak_r = get_i16(p + pos + 2);
        out->rms_l = get_i16(p + pos + 4);
        out->rms_r = get_i16(p + pos + 6);
        pos += 8;
    }
    if ((out->streams_mask & DFE_STREAM_EFFECTIVE) &&
        !get_list(p, len, &pos, &out->layout_fp, &out->effective_count, effective_at)) {
        return 0;
    }
    if ((out->streams_mask & DFE_STREAM_BLOCK_METERS) &&
        !get_list(p, len, &pos, &out->meters_fp, &out->block_count, block_at)) {
        return 0;
    }
    return 1;
}

int dfe_meters_parse(const uint8_t *payload, size_t len, dfe_meters *out)
{
    size_t effective_at = 0;
    size_t block_at = 0;

    return out != NULL && walk_meters(payload, len, out, &effective_at, &block_at);
}

static int pair_at(const uint8_t *payload, size_t len, unsigned i, int block, dfe_meter_value *out)
{
    dfe_meters m;
    size_t effective_at = 0;
    size_t block_at = 0;
    size_t at;

    if (out == NULL || !walk_meters(payload, len, &m, &effective_at, &block_at) ||
        i >= (unsigned)(block ? m.block_count : m.effective_count)) {
        return 0;
    }
    at = (block ? block_at : effective_at) + 6u * (size_t)i;
    out->index = get_u16(payload + at);
    out->bits = get_u32(payload + at + 2);
    return 1;
}

int dfe_meters_effective(const uint8_t *payload, size_t len, unsigned i, dfe_meter_value *out)
{
    return pair_at(payload, len, i, 0, out);
}

int dfe_meters_block(const uint8_t *payload, size_t len, unsigned i, dfe_meter_value *out)
{
    return pair_at(payload, len, i, 1, out);
}

/* ------------------------------------------------------- load and EQ curve */

size_t dfe_load_build(const dfe_load *in, const dfe_slot_load *slots, uint8_t *out, size_t cap)
{
    size_t len = DFE_LOAD_SIZE;

    if (in == NULL || out == NULL) {
        return 0;
    }
    if (in->flags & DFE_LOAD_HAS_SLOTS) {
        if (slots == NULL && in->slot_count != 0u) {
            return 0;
        }
        len += 5u + 6u * (size_t)in->slot_count;
    }
    if (len > cap || len > DFE_PROTO_MAX_PAYLOAD) {
        return 0;
    }
    out[0] = in->flags;
    put_u16(out + 1, in->mean_cdeg);
    put_u16(out + 3, in->peak_cdeg);
    put_u32(out + 5, in->overload_count);
    put_u16(out + 9, in->window_ms);
    if (in->flags & DFE_LOAD_HAS_SLOTS) {
        put_u32(out + 11, in->layout_fp);
        out[15] = in->slot_count;
        for (unsigned i = 0; i < in->slot_count; i++) {
            put_u16(out + 16 + 6u * i, slots[i].slot);
            put_u16(out + 18 + 6u * i, slots[i].mean_cdeg);
            put_u16(out + 20 + 6u * i, slots[i].peak_cdeg);
        }
    }
    return len;
}

int dfe_load_parse(const uint8_t *payload, size_t len, dfe_load *out)
{
    size_t pos = DFE_LOAD_SIZE;
    size_t first = 0;

    if (payload == NULL || out == NULL || len < DFE_LOAD_SIZE) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->flags = payload[0];
    out->mean_cdeg = get_u16(payload + 1);
    out->peak_cdeg = get_u16(payload + 3);
    out->overload_count = get_u32(payload + 5);
    out->window_ms = get_u16(payload + 9);
    if (out->flags & DFE_LOAD_HAS_SLOTS) {
        return get_list(payload, len, &pos, &out->layout_fp, &out->slot_count, &first);
    }
    return 1;
}

int dfe_load_slot(const uint8_t *payload, size_t len, unsigned i, dfe_slot_load *out)
{
    dfe_load load;
    const uint8_t *o;

    if (out == NULL || !dfe_load_parse(payload, len, &load) || i >= load.slot_count) {
        return 0;
    }
    o = payload + 16 + 6u * (size_t)i;
    out->slot = get_u16(o);
    out->mean_cdeg = get_u16(o + 2);
    out->peak_cdeg = get_u16(o + 4);
    return 1;
}

size_t dfe_eq_curve_request_build(const dfe_eq_curve_request *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < 3u ||
        in->n_points == 0u || in->n_points > DFE_EQ_POINTS_MAX) {
        return 0;
    }
    put_u16(out, in->slot);
    out[2] = in->n_points;
    return 3;
}

int dfe_eq_curve_request_parse(const uint8_t *payload, size_t len, dfe_eq_curve_request *out)
{
    if (payload == NULL || out == NULL || len != 3u) {
        return 0;
    }
    out->slot = get_u16(payload);
    out->n_points = payload[2];
    return out->n_points >= 1u && out->n_points <= DFE_EQ_POINTS_MAX;
}

size_t dfe_eq_curve_build(const dfe_eq_curve *in, const int16_t *cdb, uint8_t *out, size_t cap)
{
    size_t len;

    if (in == NULL || out == NULL || in->n_points > DFE_EQ_POINTS_MAX ||
        (cdb == NULL && in->n_points != 0u)) {
        return 0;
    }
    len = 7u + 2u * (size_t)in->n_points;
    if (cap < len) {
        return 0;
    }
    put_u16(out, in->slot);
    put_u16(out + 2, in->f_min_hz);
    put_u16(out + 4, in->f_max_hz);
    out[6] = in->n_points;
    for (unsigned i = 0; i < in->n_points; i++) {
        put_u16(out + 7 + 2u * i, (uint16_t)cdb[i]);
    }
    return len;
}

int dfe_eq_curve_parse(const uint8_t *payload, size_t len, dfe_eq_curve *out)
{
    if (payload == NULL || out == NULL || len < 7u) {
        return 0;
    }
    out->slot = get_u16(payload);
    out->f_min_hz = get_u16(payload + 2);
    out->f_max_hz = get_u16(payload + 4);
    out->n_points = payload[6];
    return out->n_points <= DFE_EQ_POINTS_MAX && len - 7u >= 2u * (size_t)out->n_points;
}

int16_t dfe_eq_curve_point(const uint8_t *payload, unsigned i)
{
    return get_i16(payload + 7 + 2u * (size_t)i);
}

/* ---------------------------------------------------------- events and log */

size_t dfe_event_build(const dfe_event *in, uint8_t *out, size_t cap)
{
    size_t pos = 1;
    uint8_t raw[4];

    if (in == NULL || out == NULL || cap < 1u) {
        return 0;
    }
    out[0] = in->code;
    if (in->has_rate_hz) {
        put_u32(raw, in->rate_hz);
        if (!dfe_proto_tlv_put(out, cap, &pos, 0x32, raw, 4)) return 0;
    }
    if (in->has_slot_bits && !dfe_proto_tlv_put(out, cap, &pos, 0x33, &in->slot_bits, 1)) {
        return 0;
    }
    if (in->has_state_revision) {
        put_u32(raw, in->state_revision);
        if (!dfe_proto_tlv_put(out, cap, &pos, 0x34, raw, 4)) return 0;
    }
    if (in->has_reason && !dfe_proto_tlv_put(out, cap, &pos, 0x35, &in->reason, 1)) {
        return 0;
    }
    if (in->preset_id != NULL && !dfe_proto_tlv_put(out, cap, &pos, 0x36, in->preset_id, 16)) {
        return 0;
    }
    if (in->has_skipped) {
        put_u16(raw, in->skipped);
        if (!dfe_proto_tlv_put(out, cap, &pos, 0x37, raw, 2)) return 0;
    }
    return pos;
}

int dfe_event_parse(const uint8_t *payload, size_t len, dfe_event *out)
{
    static const uint8_t size[6] = { 4, 1, 4, 1, 16, 2 }; /* tags 0x32..0x37 */
    dfe_proto_tlv item;
    size_t pos = 1;
    unsigned seen = 0;
    int rc;

    if (payload == NULL || out == NULL || len < 1u) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->code = payload[0];
    while ((rc = dfe_proto_tlv_next(payload, len, &pos, &item)) == 1) {
        unsigned i;
        if (item.tag < 0x32u || item.tag > 0x37u) {
            continue;
        }
        i = (unsigned)item.tag - 0x32u;
        if (item.len != size[i] || (seen & (1u << i))) {
            return 0;
        }
        seen |= 1u << i;
        switch (item.tag) {
        case 0x32: out->has_rate_hz = 1; out->rate_hz = get_u32(item.value); break;
        case 0x33: out->has_slot_bits = 1; out->slot_bits = item.value[0]; break;
        case 0x34: out->has_state_revision = 1; out->state_revision = get_u32(item.value); break;
        case 0x35: out->has_reason = 1; out->reason = item.value[0]; break;
        case 0x36: out->preset_id = item.value; break;
        default: out->has_skipped = 1; out->skipped = get_u16(item.value); break;
        }
    }
    return rc == 0;
}

size_t dfe_log_build(const dfe_log *in, uint8_t *out, size_t cap)
{
    size_t pos = 1;

    if (in == NULL || out == NULL || cap < 1u) {
        return 0;
    }
    out[0] = in->level;
    if (in->text.len != 0u &&
        !dfe_proto_tlv_put(out, cap, &pos, DFE_TAG_LOG_TEXT, in->text.ptr, in->text.len)) {
        return 0;
    }
    return pos;
}

int dfe_log_parse(const uint8_t *payload, size_t len, dfe_log *out)
{
    dfe_proto_tlv item;
    size_t pos = 1;
    int rc;

    if (payload == NULL || out == NULL || len < 1u) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->level = payload[0];
    while ((rc = dfe_proto_tlv_next(payload, len, &pos, &item)) == 1) {
        if (item.tag == DFE_TAG_LOG_TEXT) {
            out->text.ptr = (const char *)item.value;
            out->text.len = item.len;
        }
    }
    return rc == 0;
}

/* ---------------------------------------------------------------- sessions */

size_t dfe_session_open_build(const dfe_session_open *in, uint8_t *out, size_t cap)
{
    size_t len;
    size_t pos = 17;

    if (in == NULL || out == NULL || in->client_id == NULL ||
        in->requested_role < 1u || in->requested_role > 3u ||
        in->name.ptr == NULL || in->name.len < 1u || in->name.len > 31u ||
        in->version.ptr == NULL || in->version.len < 1u || in->version.len > 23u) {
        return 0;
    }
    len = 23u + (size_t)in->name.len + (size_t)in->version.len;
    if (cap < len) {
        return 0;
    }
    memcpy(out, in->client_id, 16);
    out[16] = in->requested_role;
    out[pos++] = in->name.len;
    memcpy(out + pos, in->name.ptr, in->name.len);
    pos += in->name.len;
    out[pos++] = in->version.len;
    memcpy(out + pos, in->version.ptr, in->version.len);
    pos += in->version.len;
    put_u32(out + pos, in->client_capabilities);
    return len;
}

int dfe_session_open_parse(const uint8_t *payload, size_t len, dfe_session_open *out)
{
    size_t name_len;
    size_t ver_len;

    if (payload == NULL || out == NULL || len < 25u ||
        payload[16] < 1u || payload[16] > 3u) {
        return 0;
    }
    name_len = payload[17];
    if (name_len < 1u || name_len > 31u || len < 24u + name_len) {
        return 0;
    }
    ver_len = payload[18 + name_len];
    if (ver_len < 1u || ver_len > 23u || len != 23u + name_len + ver_len) {
        return 0;
    }
    out->client_id = payload;
    out->requested_role = payload[16];
    out->name.ptr = (const char *)(payload + 18);
    out->name.len = (uint8_t)name_len;
    out->version.ptr = (const char *)(payload + 19 + name_len);
    out->version.len = (uint8_t)ver_len;
    out->client_capabilities = get_u32(payload + 19 + name_len + ver_len);
    return 1;
}

size_t dfe_session_info_build(const dfe_session_info *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < DFE_SESSION_INFO_SIZE) {
        return 0;
    }
    put_u32(out, in->session_id);
    out[4] = in->granted_role;
    out[5] = in->max_inflight;
    out[6] = in->heartbeat_s;
    out[7] = in->session_flags;
    put_u32(out + 8, in->boot_id);
    return DFE_SESSION_INFO_SIZE;
}

int dfe_session_info_parse(const uint8_t *payload, size_t len, dfe_session_info *out)
{
    if (payload == NULL || out == NULL || len < DFE_SESSION_INFO_SIZE) {
        return 0;
    }
    out->session_id = get_u32(payload);
    out->granted_role = payload[4];
    out->max_inflight = payload[5];
    out->heartbeat_s = payload[6];
    out->session_flags = payload[7];
    out->boot_id = get_u32(payload + 8);
    return 1;
}

/* ------------------------------------------------------------- Coordinator */

static size_t mask_bytes(uint16_t count)
{
    return ((size_t)count + 7u) / 8u;
}

int dfe_auto_cmd_build(const dfe_auto_cmd *in, uint8_t *out, size_t cap, size_t *len)
{
    size_t need = 0;

    if (in == NULL || len == NULL) {
        return 0;
    }
    if (in->is_write) {
        need = 8u + mask_bytes(in->count);
        if (out == NULL || in->mask == NULL || in->count == 0u ||
            need > cap || need > DFE_PROTO_MAX_PAYLOAD) {
            return 0;
        }
        put_u32(out, in->layout_fp);
        put_u16(out + 4, in->first_index);
        put_u16(out + 6, in->count);
        memcpy(out + 8, in->mask, mask_bytes(in->count));
    }
    *len = need;
    return 1;
}

int dfe_auto_cmd_parse(const uint8_t *payload, size_t len, dfe_auto_cmd *out)
{
    if (out == NULL || (payload == NULL && len != 0u)) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    if (len == 0u) {
        return 1;
    }
    if (len < 9u) {
        return 0;
    }
    out->is_write = 1;
    out->layout_fp = get_u32(payload);
    out->first_index = get_u16(payload + 4);
    out->count = get_u16(payload + 6);
    out->mask = payload + 8;
    return out->count != 0u && len == 8u + mask_bytes(out->count);
}

size_t dfe_auto_state_build(const dfe_auto_state *in, uint8_t *out, size_t cap)
{
    size_t n;
    size_t len;

    if (in == NULL || out == NULL || (in->mask == NULL && in->count != 0u)) {
        return 0;
    }
    n = mask_bytes(in->count);
    len = 16u + n;
    if (len > cap || len > DFE_PROTO_MAX_PAYLOAD) {
        return 0;
    }
    put_u32(out, in->layout_fp);
    put_u16(out + 4, in->first_index);
    put_u16(out + 6, in->count);
    if (n != 0u) {
        memcpy(out + 8, in->mask, n);
    }
    put_u32(out + 8 + n, in->state_revision);
    put_u32(out + 12 + n, in->origin_session_id);
    return len;
}

int dfe_auto_state_parse(const uint8_t *payload, size_t len, dfe_auto_state *out)
{
    size_t n;

    if (payload == NULL || out == NULL || len < 16u) {
        return 0;
    }
    out->layout_fp = get_u32(payload);
    out->first_index = get_u16(payload + 4);
    out->count = get_u16(payload + 6);
    n = mask_bytes(out->count);
    if (len < 16u + n) {
        return 0;
    }
    out->mask = payload + 8;
    out->state_revision = get_u32(payload + 8 + n);
    out->origin_session_id = get_u32(payload + 12 + n);
    return 1;
}

/* The switch has the same shape as the BYPASS command. */
int dfe_coord_cmd_build(const dfe_coord_cmd *in, uint8_t *out, size_t cap, size_t *len)
{
    dfe_bypass_cmd b;

    if (in == NULL) {
        return 0;
    }
    b.is_write = in->is_write;
    b.on = in->on;
    b.has_expected_revision = in->has_expected_revision;
    b.expected_revision = in->expected_revision;
    return dfe_bypass_cmd_build(&b, out, cap, len);
}

int dfe_coord_cmd_parse(const uint8_t *payload, size_t len, dfe_coord_cmd *out)
{
    dfe_bypass_cmd b;

    if (out == NULL || !dfe_bypass_cmd_parse(payload, len, &b)) {
        return 0;
    }
    out->is_write = b.is_write;
    out->on = b.on;
    out->has_expected_revision = b.has_expected_revision;
    out->expected_revision = b.expected_revision;
    return 1;
}

size_t dfe_coord_state_build(const dfe_coord_state *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < DFE_COORD_STATE_SIZE) {
        return 0;
    }
    out[0] = in->on;
    put_u32(out + 1, in->state_revision);
    put_u32(out + 5, in->origin_session_id);
    return DFE_COORD_STATE_SIZE;
}

int dfe_coord_state_parse(const uint8_t *payload, size_t len, dfe_coord_state *out)
{
    if (payload == NULL || out == NULL || len < DFE_COORD_STATE_SIZE) {
        return 0;
    }
    out->on = payload[0];
    out->state_revision = get_u32(payload + 1);
    out->origin_session_id = get_u32(payload + 5);
    return 1;
}

/* ------------------------------------- reset, stream, volume owner, format */

size_t dfe_reset_cmd_build(const dfe_reset_cmd *in, uint8_t *out, size_t cap)
{
    size_t pos = 4;

    if (in == NULL || out == NULL || cap < pos || in->mask == 0u ||
        (in->mask & ~(uint32_t)DFE_RESET_FACTORY) != 0u) {
        return 0;
    }
    put_u32(out, in->mask);
    if (!put_revision_tail(out, cap, &pos, in->has_expected_revision, in->expected_revision)) {
        return 0;
    }
    return pos;
}

int dfe_reset_cmd_parse(const uint8_t *payload, size_t len, dfe_reset_cmd *out)
{
    if (payload == NULL || out == NULL || len < 4u) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->mask = get_u32(payload);
    return out->mask != 0u && (out->mask & ~(uint32_t)DFE_RESET_FACTORY) == 0u &&
           get_revision_tail(payload, len, 4, &out->has_expected_revision, &out->expected_revision);
}

size_t dfe_stream_cmd_build(const dfe_stream_cmd *in, uint8_t *out, size_t cap)
{
    size_t pos = 1;

    if (in == NULL || out == NULL || cap < pos || in->kind < 1u || in->kind > 3u ||
        in->station_id.len > DFE_STATION_ID_MAX) {
        return 0;
    }
    out[0] = in->kind;
    if (in->station_id.len != 0u &&
        !dfe_proto_tlv_put(out, cap, &pos, DFE_TAG_STATION_ID,
                           in->station_id.ptr, in->station_id.len)) {
        return 0;
    }
    return pos;
}

int dfe_stream_cmd_parse(const uint8_t *payload, size_t len, dfe_stream_cmd *out)
{
    dfe_proto_tlv item;
    size_t pos = 1;
    int seen = 0;
    int rc;

    if (payload == NULL || out == NULL || len < 1u || payload[0] < 1u || payload[0] > 3u) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->kind = payload[0];
    while ((rc = dfe_proto_tlv_next(payload, len, &pos, &item)) == 1) {
        if (item.tag != DFE_TAG_STATION_ID || item.len > DFE_STATION_ID_MAX || seen) {
            return 0;
        }
        seen = 1;
        out->station_id.ptr = (const char *)item.value;
        out->station_id.len = item.len;
    }
    return rc == 0;
}

int dfe_owner_cmd_build(const dfe_owner_cmd *in, uint8_t *out, size_t cap, size_t *len)
{
    if (in == NULL || len == NULL) {
        return 0;
    }
    if (in->is_write) {
        if (out == NULL || cap < 1u || in->owner > 2u) {
            return 0;
        }
        out[0] = in->owner;
    }
    *len = in->is_write ? 1u : 0u;
    return 1;
}

int dfe_owner_cmd_parse(const uint8_t *payload, size_t len, dfe_owner_cmd *out)
{
    if (out == NULL || len > 1u || (payload == NULL && len != 0u)) {
        return 0;
    }
    out->is_write = (uint8_t)len;
    out->owner = len ? payload[0] : 0u;
    return out->owner <= 2u;
}

size_t dfe_format_build(const dfe_format *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < DFE_FORMAT_SIZE) {
        return 0;
    }
    put_u32(out, in->rate_hz);
    out[4] = in->slot_bits;
    out[5] = in->state;
    return DFE_FORMAT_SIZE;
}

int dfe_format_parse(const uint8_t *payload, size_t len, dfe_format *out)
{
    if (payload == NULL || out == NULL || len < DFE_FORMAT_SIZE) {
        return 0;
    }
    out->rate_hz = get_u32(payload);
    out->slot_bits = payload[4];
    out->state = payload[5];
    return 1;
}

/* ---------------------------------------------------------- module presets */

size_t dfe_preset_begin_build(const dfe_preset_begin *in, uint8_t *out, size_t cap)
{
    size_t len;

    if (in == NULL || out == NULL || in->preset_id == NULL ||
        in->format_version != DFE_PRESET_FORMAT || in->name.ptr == NULL ||
        in->name.len < 1u || in->name.len > DFE_NAME_MAX) {
        return 0;
    }
    len = 27u + (size_t)in->name.len;
    if (cap < len) {
        return 0;
    }
    memcpy(out, in->preset_id, 16);
    put_u16(out + 16, in->format_version);
    put_u32(out + 18, in->total_size);
    put_u32(out + 22, in->crc32);
    out[26] = in->name.len;
    memcpy(out + 27, in->name.ptr, in->name.len);
    return len;
}

int dfe_preset_begin_parse(const uint8_t *payload, size_t len, dfe_preset_begin *out)
{
    if (payload == NULL || out == NULL || len < 28u ||
        get_u16(payload + 16) != DFE_PRESET_FORMAT ||
        payload[26] < 1u || payload[26] > DFE_NAME_MAX || len != 27u + (size_t)payload[26]) {
        return 0;
    }
    out->preset_id = payload;
    out->format_version = get_u16(payload + 16);
    out->total_size = get_u32(payload + 18);
    out->crc32 = get_u32(payload + 22);
    out->name.ptr = (const char *)(payload + 27);
    out->name.len = payload[26];
    return 1;
}

size_t dfe_preset_transfer_build(const dfe_preset_transfer *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < 6u) {
        return 0;
    }
    put_u32(out, in->transfer_id);
    put_u16(out + 4, in->max_chunk);
    return 6;
}

int dfe_preset_transfer_parse(const uint8_t *payload, size_t len, dfe_preset_transfer *out)
{
    if (payload == NULL || out == NULL || len < 6u) {
        return 0;
    }
    out->transfer_id = get_u32(payload);
    out->max_chunk = get_u16(payload + 4);
    return out->max_chunk >= 1u && out->max_chunk <= DFE_PRESET_CHUNK_MAX;
}

size_t dfe_preset_chunk_build(const dfe_preset_chunk *in, uint8_t *out, size_t cap)
{
    size_t len;

    if (in == NULL || out == NULL || in->data == NULL ||
        in->len < 1u || in->len > DFE_PRESET_CHUNK_MAX) {
        return 0;
    }
    len = 10u + (size_t)in->len;
    if (cap < len) {
        return 0;
    }
    put_u32(out, in->transfer_id);
    put_u32(out + 4, in->offset);
    put_u16(out + 8, in->len);
    memcpy(out + 10, in->data, in->len);
    return len;
}

int dfe_preset_chunk_parse(const uint8_t *payload, size_t len, dfe_preset_chunk *out)
{
    if (payload == NULL || out == NULL || len < 11u) {
        return 0;
    }
    out->transfer_id = get_u32(payload);
    out->offset = get_u32(payload + 4);
    out->len = get_u16(payload + 8);
    out->data = payload + 10;
    return out->len >= 1u && out->len <= DFE_PRESET_CHUNK_MAX && len == 10u + (size_t)out->len;
}

size_t dfe_preset_commit_build(const dfe_preset_commit *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < 8u) {
        return 0;
    }
    put_u32(out, in->transfer_id);
    put_u32(out + 4, in->crc32);
    return 8;
}

int dfe_preset_commit_parse(const uint8_t *payload, size_t len, dfe_preset_commit *out)
{
    if (payload == NULL || out == NULL || len != 8u) {
        return 0;
    }
    out->transfer_id = get_u32(payload);
    out->crc32 = get_u32(payload + 4);
    return 1;
}

size_t dfe_preset_get_build(const dfe_preset_get *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || in->preset_id == NULL || cap < 20u) {
        return 0;
    }
    memcpy(out, in->preset_id, 16);
    put_u32(out + 16, in->offset);
    return 20;
}

int dfe_preset_get_parse(const uint8_t *payload, size_t len, dfe_preset_get *out)
{
    if (payload == NULL || out == NULL || len != 20u) {
        return 0;
    }
    out->preset_id = payload;
    out->offset = get_u32(payload + 16);
    return 1;
}

size_t dfe_preset_data_build(const dfe_preset_data *in, uint8_t *out, size_t cap)
{
    size_t len;

    if (in == NULL || out == NULL || in->preset_id == NULL || (in->data == NULL && in->len != 0u) ||
        in->offset > in->total_size || in->total_size - in->offset < in->len) {
        return 0;
    }
    len = DFE_PRESET_DATA_HEADER_SIZE + (size_t)in->len;
    if (len > cap || len > DFE_PROTO_MAX_PAYLOAD) {
        return 0;
    }
    memcpy(out, in->preset_id, 16);
    put_u32(out + 16, in->total_size);
    put_u32(out + 20, in->offset);
    if (in->len != 0u) {
        memcpy(out + 24, in->data, in->len);
    }
    return len;
}

int dfe_preset_data_parse(const uint8_t *payload, size_t len, dfe_preset_data *out)
{
    size_t n;

    if (payload == NULL || out == NULL || len < DFE_PRESET_DATA_HEADER_SIZE ||
        len > DFE_PROTO_MAX_PAYLOAD) {
        return 0;
    }
    n = len - DFE_PRESET_DATA_HEADER_SIZE;
    out->preset_id = payload;
    out->total_size = get_u32(payload + 16);
    out->offset = get_u32(payload + 20);
    out->len = (uint16_t)n;
    out->data = payload + DFE_PRESET_DATA_HEADER_SIZE;
    return out->offset <= out->total_size && out->total_size - out->offset >= n;
}

size_t dfe_preset_apply_build(const dfe_preset_apply *in, uint8_t *out, size_t cap)
{
    size_t pos = 16;

    if (in == NULL || out == NULL || in->preset_id == NULL || cap < pos) {
        return 0;
    }
    memcpy(out, in->preset_id, 16);
    if (!put_revision_tail(out, cap, &pos, in->has_expected_revision, in->expected_revision)) {
        return 0;
    }
    return pos;
}

int dfe_preset_apply_parse(const uint8_t *payload, size_t len, dfe_preset_apply *out)
{
    if (payload == NULL || out == NULL || len < 16u) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->preset_id = payload;
    return get_revision_tail(payload, len, 16, &out->has_expected_revision, &out->expected_revision);
}

size_t dfe_preset_delete_build(const uint8_t *preset_id, uint8_t *out, size_t cap)
{
    if (preset_id == NULL || out == NULL || cap < 16u) {
        return 0;
    }
    memcpy(out, preset_id, 16);
    return 16;
}

int dfe_preset_delete_parse(const uint8_t *payload, size_t len, const uint8_t **preset_id)
{
    if (payload == NULL || preset_id == NULL || len != 16u) {
        return 0;
    }
    *preset_id = payload;
    return 1;
}

size_t dfe_preset_list_begin(const dfe_preset_list_header *header, uint8_t *out, size_t cap)
{
    if (header == NULL || out == NULL || cap < DFE_PRESET_LIST_HEADER_SIZE) {
        return 0;
    }
    put_u16(out, header->first_index);
    put_u16(out + 2, 0);
    put_u16(out + 4, header->left);
    put_u32(out + 6, header->max_size);
    put_u16(out + 10, header->max_presets);
    return DFE_PRESET_LIST_HEADER_SIZE;
}

int dfe_preset_list_add(const dfe_preset_entry *e, uint8_t *out, size_t cap, size_t *pos)
{
    size_t need;

    if (e == NULL || out == NULL || pos == NULL || e->preset_id == NULL || e->name.ptr == NULL ||
        e->name.len < 1u || e->name.len > DFE_NAME_MAX) {
        return 0;
    }
    need = 17u + (size_t)e->name.len;
    if (*pos > cap || cap - *pos < need) {
        return 0;
    }
    memcpy(out + *pos, e->preset_id, 16);
    out[*pos + 16] = e->name.len;
    memcpy(out + *pos + 17, e->name.ptr, e->name.len);
    put_u16(out + 2, (uint16_t)(get_u16(out + 2) + 1u));
    *pos += need;
    return 1;
}

void dfe_preset_list_set_left(uint8_t *out, uint16_t left)
{
    if (out != NULL) {
        put_u16(out + 4, left);
    }
}

int dfe_preset_list_next(const uint8_t *payload, size_t len, size_t *pos, dfe_preset_entry *out)
{
    const uint8_t *o;

    if (payload == NULL || pos == NULL || out == NULL || *pos > len || len - *pos < 18u) {
        return 0;
    }
    o = payload + *pos;
    if (o[16] < 1u || o[16] > DFE_NAME_MAX || len - *pos < 17u + (size_t)o[16]) {
        return 0;
    }
    out->preset_id = o;
    out->name.ptr = (const char *)(o + 17);
    out->name.len = o[16];
    *pos += 17u + (size_t)o[16];
    return 1;
}

int dfe_preset_list_parse(const uint8_t *payload, size_t len, dfe_preset_list_header *out)
{
    dfe_preset_entry entry;
    size_t pos = DFE_PRESET_LIST_HEADER_SIZE;

    if (payload == NULL || out == NULL || len < DFE_PRESET_LIST_HEADER_SIZE) {
        return 0;
    }
    out->first_index = get_u16(payload);
    out->count = get_u16(payload + 2);
    out->left = get_u16(payload + 4);
    out->max_size = get_u32(payload + 6);
    out->max_presets = get_u16(payload + 10);
    for (uint16_t i = 0; i < out->count; i++) {
        if (!dfe_preset_list_next(payload, len, &pos, &entry)) {
            return 0;
        }
    }
    return 1;
}

/* ------------------------------- D-136 optional persistent user presets */

static int dfe_id_nonzero(const uint8_t *id)
{
    uint8_t any = 0;
    if (id == NULL) return 0;
    for (unsigned i = 0; i < DFE_PRESET_ID_SIZE; i++) any |= id[i];
    return any != 0;
}

/* Tail of a preset write: SAVE_MODE at most once, EXPECTED_REVISION at most
   once and only where the caller accepts it (has_revision != NULL). */
static int get_preset_write_tail(const uint8_t *p, size_t len, size_t pos,
                                 uint8_t *has_revision, uint32_t *revision,
                                 uint8_t *has_mode, uint8_t *mode)
{
    dfe_proto_tlv item;
    int rc;

    while ((rc = dfe_proto_tlv_next(p, len, &pos, &item)) == 1) {
        if (item.tag == DFE_TAG_EXPECTED_REVISION && has_revision != NULL) {
            if (item.len != 4u || *has_revision) return 0;
            *has_revision = 1;
            *revision = get_u32(item.value);
        } else if (item.tag == DFE_TAG_PRESET_SAVE_MODE) {
            if (item.len != 1u || *has_mode || item.value[0] > DFE_PRESET_SAVE_NOW) return 0;
            *has_mode = 1;
            *mode = item.value[0];
        } else {
            return 0;
        }
    }
    return rc == 0;
}

static int put_save_mode(uint8_t *out, size_t cap, size_t *pos, uint8_t has, uint8_t mode)
{
    if (!has) return 1;
    return mode <= DFE_PRESET_SAVE_NOW &&
           dfe_proto_tlv_put(out, cap, pos, DFE_TAG_PRESET_SAVE_MODE, &mode, 1u);
}

size_t dfe_preset_save_current_build(const dfe_preset_save_current *in,
                                     uint8_t *out, size_t cap)
{
    size_t pos;
    if (in == NULL || out == NULL || in->preset_id == NULL ||
        !dfe_id_nonzero(in->request_id) || in->name.len > DFE_NAME_MAX ||
        (in->name.len != 0 && in->name.ptr == NULL)) return 0;
    pos = 33u + (size_t)in->name.len;
    if (pos > cap || pos > DFE_PROTO_MAX_PAYLOAD) return 0;
    memcpy(out, in->preset_id, 16u);
    memcpy(out + 16, in->request_id, 16u);
    out[32] = in->name.len;
    if (in->name.len) memcpy(out + 33, in->name.ptr, in->name.len);
    if (!put_revision_tail(out, cap, &pos, in->has_expected_revision,
                           in->expected_revision) ||
        !put_save_mode(out, cap, &pos, in->has_save_mode, in->save_mode)) return 0;
    return pos <= DFE_PROTO_MAX_PAYLOAD ? pos : 0;
}

int dfe_preset_save_current_parse(const uint8_t *payload, size_t len,
                                  dfe_preset_save_current *out)
{
    size_t pos;
    if (payload == NULL || out == NULL || len < 33u ||
        len > DFE_PROTO_MAX_PAYLOAD || payload[32] > DFE_NAME_MAX ||
        !dfe_id_nonzero(payload + 16)) return 0;
    pos = 33u + (size_t)payload[32];
    if (pos > len) return 0;
    memset(out, 0, sizeof(*out));
    out->preset_id = payload;
    out->request_id = payload + 16;
    out->name.ptr = (const char *)(payload + 33);
    out->name.len = payload[32];
    return get_preset_write_tail(payload, len, pos,
                                 &out->has_expected_revision, &out->expected_revision,
                                 &out->has_save_mode, &out->save_mode);
}

int dfe_extension_parse(const uint8_t *payload, size_t len, dfe_extension *out)
{
    if (payload == NULL || out == NULL || len < DFE_EXT_HEADER_SIZE ||
        len > DFE_PROTO_MAX_PAYLOAD) return 0;
    out->section = payload[0];
    out->action = payload[1];
    out->data = payload + DFE_EXT_HEADER_SIZE;
    out->data_len = len - DFE_EXT_HEADER_SIZE;
    return 1;
}

size_t dfe_preset_manage_build(const dfe_preset_manage *in, uint8_t *out, size_t cap)
{
    size_t pos = DFE_EXT_HEADER_SIZE + 32u;
    int rename;

    if (in == NULL || out == NULL || in->preset_id == NULL || !dfe_id_nonzero(in->request_id) ||
        (in->action != DFE_PRESET_MANAGE_RENAME && in->action != DFE_PRESET_MANAGE_DELETE)) return 0;
    rename = in->action == DFE_PRESET_MANAGE_RENAME;
    if (rename ? in->name.ptr == NULL || in->name.len < 1u || in->name.len > DFE_NAME_MAX
               : in->name.len != 0u) return 0;
    if (cap < pos + (rename ? 1u + (size_t)in->name.len : 0u)) return 0;
    out[0] = DFE_EXT_SECTION_PRESETS;
    out[1] = in->action;
    memcpy(out + 2, in->preset_id, 16u);
    memcpy(out + 18, in->request_id, 16u);
    if (rename) {
        out[pos] = in->name.len;
        memcpy(out + pos + 1u, in->name.ptr, in->name.len);
        pos += 1u + (size_t)in->name.len;
    }
    return put_save_mode(out, cap, &pos, in->has_save_mode, in->save_mode) ? pos : 0;
}

int dfe_preset_manage_parse(const uint8_t *payload, size_t len, dfe_preset_manage *out)
{
    dfe_extension ext;
    size_t pos = DFE_EXT_HEADER_SIZE + 32u;

    if (out == NULL || !dfe_extension_parse(payload, len, &ext) ||
        ext.section != DFE_EXT_SECTION_PRESETS ||
        (ext.action != DFE_PRESET_MANAGE_RENAME && ext.action != DFE_PRESET_MANAGE_DELETE) ||
        len < pos || !dfe_id_nonzero(payload + 18)) return 0;
    memset(out, 0, sizeof(*out));
    out->action = ext.action;
    out->preset_id = payload + 2;
    out->request_id = payload + 18;
    if (ext.action == DFE_PRESET_MANAGE_RENAME) {
        if (len < pos + 1u || payload[pos] < 1u || payload[pos] > DFE_NAME_MAX ||
            len - pos - 1u < payload[pos]) return 0;
        out->name.ptr = (const char *)(payload + pos + 1u);
        out->name.len = payload[pos];
        pos += 1u + (size_t)out->name.len;
    }
    return get_preset_write_tail(payload, len, pos, NULL, NULL,
                                 &out->has_save_mode, &out->save_mode);
}

size_t dfe_preset_store_status_build(const dfe_preset_store_status *in,
                                     uint8_t *out, size_t cap)
{
    size_t pos = 1u;
    if (in == NULL || out == NULL || cap < 46u ||
        in->preset_id == NULL || !dfe_id_nonzero(in->request_id) ||
        in->operation < DFE_PRESET_STORE_OP_SNAPSHOT ||
        in->operation > DFE_PRESET_STORE_OP_DELETE ||
        in->phase < DFE_PRESET_STORE_QUEUED ||
        in->phase > DFE_PRESET_STORE_FAILED ||
        in->result > DFE_PROTO_RESULT_INTERNAL ||
        (in->phase != DFE_PRESET_STORE_FAILED && in->result != 0u) ||
        (in->phase == DFE_PRESET_STORE_FAILED && in->result == 0u)) return 0;
    out[0] = DFE_EVENT_PRESET_STORE_STATUS;
    if (!dfe_proto_tlv_put(out, cap, &pos, 0x36u, in->preset_id, 16u) ||
        !dfe_proto_tlv_put(out, cap, &pos, 0x40u, in->request_id, 16u) ||
        !dfe_proto_tlv_put(out, cap, &pos, 0x41u, &in->operation, 1u) ||
        !dfe_proto_tlv_put(out, cap, &pos, 0x42u, &in->phase, 1u) ||
        !dfe_proto_tlv_put(out, cap, &pos, 0x43u, &in->result, 1u)) return 0;
    return pos;
}

int dfe_preset_store_status_parse(const uint8_t *payload, size_t len,
                                  dfe_preset_store_status *out)
{
    dfe_proto_tlv item;
    size_t pos = 1u;
    unsigned seen = 0;
    int rc;
    if (payload == NULL || out == NULL || len < 46u ||
        len > DFE_PROTO_MAX_PAYLOAD || payload[0] != DFE_EVENT_PRESET_STORE_STATUS)
        return 0;
    memset(out, 0, sizeof(*out));
    while ((rc = dfe_proto_tlv_next(payload, len, &pos, &item)) == 1) {
        unsigned bit;
        size_t expected;
        if (item.tag != 0x36u && (item.tag < 0x40u || item.tag > 0x43u))
            continue; /* compatible future EVENT fields */
        bit = item.tag == 0x36u ? 0u : (unsigned)(item.tag - 0x3Fu);
        expected = bit <= 1u ? 16u : 1u;
        if (item.len != expected || (seen & (1u << bit))) return 0;
        seen |= (1u << bit);
        switch (item.tag) {
        case 0x36u: out->preset_id = item.value; break;
        case 0x40u: out->request_id = item.value; break;
        case 0x41u: out->operation = item.value[0]; break;
        case 0x42u: out->phase = item.value[0]; break;
        case 0x43u: out->result = item.value[0]; break;
        default: break;
        }
    }
    return rc == 0 && seen == 0x1Fu && dfe_id_nonzero(out->request_id) &&
           out->operation >= DFE_PRESET_STORE_OP_SNAPSHOT &&
           out->operation <= DFE_PRESET_STORE_OP_DELETE &&
           out->phase >= DFE_PRESET_STORE_QUEUED &&
           out->phase <= DFE_PRESET_STORE_FAILED &&
           out->result <= DFE_PROTO_RESULT_INTERNAL &&
           (out->phase == DFE_PRESET_STORE_FAILED ?
            out->result != 0u : out->result == 0u);
}

int dfe_preset_d136_tail_add(const dfe_preset_d136_tail *in,
                             uint8_t *payload, size_t cap, size_t *pos)
{
    size_t p;
    const size_t need = 2u + DFE_PRESET_D136_SLOTS_BYTES +
                        2u + DFE_PRESET_D136_ACTIVE_BYTES +
                        2u + DFE_PRESET_D136_JOB_BYTES +
                        2u + DFE_PRESET_D136_COMMITTED_BYTES;
    if (in == NULL || payload == NULL || pos == NULL ||
        *pos > cap || cap - *pos < need || *pos > DFE_PROTO_MAX_PAYLOAD ||
        DFE_PROTO_MAX_PAYLOAD - *pos < need ||
        *pos < DFE_PRESET_LIST_HEADER_SIZE ||
        get_u16(payload) != 0u ||
        in->user_slots[0] != 3u || in->last_committed[0] != 3u)
        return 0;
    for (unsigned i = 0; i < 3u; i++) {
        if (in->user_slots[1u + 18u * i] != i + 1u ||
            in->user_slots[18u + 18u * i] > 1u ||
            in->last_committed[1u + 21u * i] != i + 1u) return 0;
    }
    p = *pos;
    if (!dfe_proto_tlv_put(payload, cap, &p, 0x40u, in->user_slots,
                           DFE_PRESET_D136_SLOTS_BYTES) ||
        !dfe_proto_tlv_put(payload, cap, &p, 0x41u, in->active_state,
                           DFE_PRESET_D136_ACTIVE_BYTES) ||
        !dfe_proto_tlv_put(payload, cap, &p, 0x42u, in->last_job,
                           DFE_PRESET_D136_JOB_BYTES) ||
        !dfe_proto_tlv_put(payload, cap, &p, 0x43u, in->last_committed,
                           DFE_PRESET_D136_COMMITTED_BYTES)) return 0;
    *pos = p;
    return 1;
}

int dfe_preset_d136_tail_parse(const uint8_t *payload, size_t len,
                               dfe_preset_d136_tail *out)
{
    dfe_preset_list_header header;
    dfe_preset_entry entry;
    dfe_proto_tlv item;
    size_t pos = DFE_PRESET_LIST_HEADER_SIZE;
    unsigned seen = 0;
    int rc;
    if (payload == NULL || out == NULL || len > DFE_PROTO_MAX_PAYLOAD ||
        !dfe_preset_list_parse(payload, len, &header) ||
        header.first_index != 0u) return 0;
    for (uint16_t i = 0; i < header.count; i++) {
        if (!dfe_preset_list_next(payload, len, &pos, &entry)) return 0;
    }
    memset(out, 0, sizeof(*out));
    while ((rc = dfe_proto_tlv_next(payload, len, &pos, &item)) == 1) {
        unsigned bit;
        size_t expected;
        uint8_t *dest;
        if (item.tag < 0x40u || item.tag > 0x43u) continue;
        bit = (unsigned)item.tag - 0x40u;
        if (seen & (1u << bit)) return 0;
        switch (bit) {
        case 0: expected = DFE_PRESET_D136_SLOTS_BYTES;
                dest = out->user_slots; break;
        case 1: expected = DFE_PRESET_D136_ACTIVE_BYTES;
                dest = out->active_state; break;
        case 2: expected = DFE_PRESET_D136_JOB_BYTES;
                dest = out->last_job; break;
        default: expected = DFE_PRESET_D136_COMMITTED_BYTES;
                 dest = out->last_committed; break;
        }
        if (item.len != expected) return 0;
        memcpy(dest, item.value, expected);
        seen |= 1u << bit;
    }
    if (rc != 0 || seen != 0xFu ||
        out->user_slots[0] != 3u || out->last_committed[0] != 3u) return 0;
    for (unsigned i = 0; i < 3u; i++) {
        if (out->user_slots[1u + 18u * i] != i + 1u ||
            out->user_slots[18u + 18u * i] > 1u ||
            out->last_committed[1u + 21u * i] != i + 1u) return 0;
    }
    return 1;
}

/* ---------------------------------------------------------- preset content */

int dfe_preset_record_add(const dfe_preset_record *r, uint8_t *out, size_t cap, size_t *pos)
{
    size_t data;
    uint8_t *o;

    if (r == NULL || out == NULL || pos == NULL) {
        return 0;
    }
    if (r->type == DFE_PRESET_COORD) {
        if (r->on > 1u) {
            return 0;
        }
        data = 1;
    } else {
        size_t max = r->type == DFE_PRESET_BLOCK ? DFE_NAME_MAX : DFE_ID_MAX;
        if (r->type < DFE_PRESET_BLOCK || r->type > DFE_PRESET_AUTO || r->name.ptr == NULL ||
            r->name.len < 1u || r->name.len > max) {
            return 0;
        }
        data = 1u + (size_t)r->name.len;
        if (r->type == DFE_PRESET_BLOCK) {
            if (r->on > 1u) {
                return 0;
            }
            data += 1;
        } else if (r->type == DFE_PRESET_PARAM) {
            uint8_t raw[4];
            put_f32(raw, r->value);
            if (!is_finite_f32(raw)) {
                return 0;
            }
            data += 4;
        }
    }
    if (*pos > cap || cap - *pos < 3u + data) {
        return 0;
    }
    o = out + *pos;
    o[0] = r->type;
    put_u16(o + 1, (uint16_t)data);
    o += 3;
    if (r->type == DFE_PRESET_COORD) {
        o[0] = r->on;
    } else {
        o[0] = r->name.len;
        memcpy(o + 1, r->name.ptr, r->name.len);
        if (r->type == DFE_PRESET_BLOCK) {
            o[1 + r->name.len] = r->on;
        } else if (r->type == DFE_PRESET_PARAM) {
            put_f32(o + 1 + r->name.len, r->value);
        }
    }
    *pos += 3u + data;
    return 1;
}

int dfe_preset_record_next(const uint8_t *content, size_t len, size_t *pos, dfe_preset_record *out)
{
    if (pos == NULL || out == NULL || (content == NULL && len != 0u) || *pos > len) {
        return -1;
    }
    while (*pos < len) {
        const uint8_t *d;
        size_t n;
        size_t name_len;
        size_t tail;
        uint8_t type;

        if (len - *pos < 3u) {
            return -1;
        }
        type = content[*pos];
        n = get_u16(content + *pos + 1);
        if (len - *pos - 3u < n) {
            return -1;
        }
        d = content + *pos + 3;
        *pos += 3u + n;
        if (type < DFE_PRESET_BLOCK || type > DFE_PRESET_COORD) {
            continue;
        }
        memset(out, 0, sizeof(*out));
        out->type = type;
        if (type == DFE_PRESET_COORD) {
            if (n != 1u || d[0] > 1u) {
                return -1;
            }
            out->on = d[0];
            return 1;
        }
        if (n < 1u) {
            return -1;
        }
        name_len = d[0];
        tail = type == DFE_PRESET_BLOCK ? 1u : type == DFE_PRESET_PARAM ? 4u : 0u;
        if (name_len < 1u ||
            name_len > (type == DFE_PRESET_BLOCK ? DFE_NAME_MAX : DFE_ID_MAX) ||
            n != 1u + name_len + tail) {
            return -1;
        }
        out->name.ptr = (const char *)(d + 1);
        out->name.len = (uint8_t)name_len;
        if (type == DFE_PRESET_BLOCK) {
            out->on = d[1 + name_len];
            if (out->on > 1u) {
                return -1;
            }
        } else if (type == DFE_PRESET_PARAM) {
            if (!is_finite_f32(d + 1 + name_len)) {
                return -1;
            }
            out->value = get_f32(d + 1 + name_len);
        }
        return 1;
    }
    return 0;
}

int dfe_preset_content_check(const uint8_t *content, size_t len)
{
    dfe_preset_record record;
    size_t pos = 0;
    int rc;

    while ((rc = dfe_preset_record_next(content, len, &pos, &record)) == 1) {
    }
    return rc == 0;
}

uint32_t dfe_crc32(uint32_t crc, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;

    crc = ~crc;
    while (len-- != 0u) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

/* ------------------------------------------------------ diagnostics, scope */

#define DIAG_FIELDS(X) \
    X(0, uptime_s) X(1, rx_frames_ok) X(2, crc_errors) X(3, length_errors) \
    X(4, overlong_errors) X(5, escape_errors) X(6, tx_dropped) X(7, rx_overflows) \
    X(8, tx_overflows) X(9, audio_overload_count) X(10, free_heap_bytes) \
    X(11, min_free_heap_bytes) X(12, last_process_us) X(13, peak_process_us)

size_t dfe_diagnostics_build(const dfe_diagnostics *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < DFE_DIAG_SIZE) {
        return 0;
    }
#define PUT(i, f) put_u32(out + 4 * (i), in->f);
    DIAG_FIELDS(PUT)
#undef PUT
    return DFE_DIAG_SIZE;
}

int dfe_diagnostics_parse(const uint8_t *payload, size_t len, dfe_diagnostics *out)
{
    if (payload == NULL || out == NULL || len < DFE_DIAG_SIZE) {
        return 0;
    }
#define GET(i, f) out->f = get_u32(payload + 4 * (i));
    DIAG_FIELDS(GET)
#undef GET
    return 1;
}

static int scope_pair_points_valid(uint16_t points)
{
    return points >= 2u && points <= DFE_SCOPE_POINTS_MAX && (points & 1u) == 0u;
}

static int scope_request_valid(const dfe_scope_request *r)
{
    if (r->kind < 1u || r->kind > 2u || r->points < 1u || r->points > DFE_SCOPE_POINTS_MAX) {
        return 0;
    }
    if (r->channel == DFE_SCOPE_CHANNEL_PAIR) {
        return r->kind == 1u && scope_pair_points_valid(r->points);
    }
    return r->channel <= 2u;
}

static int scope_pair_counts_even(uint16_t n)
{
    return (n & 1u) == 0u;
}

size_t dfe_scope_request_build(const dfe_scope_request *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < 4u || !scope_request_valid(in)) {
        return 0;
    }
    out[0] = in->kind;
    out[1] = in->channel;
    put_u16(out + 2, in->points);
    return 4;
}

int dfe_scope_request_parse(const uint8_t *payload, size_t len, dfe_scope_request *out)
{
    if (payload == NULL || out == NULL || len != 4u) {
        return 0;
    }
    out->kind = payload[0];
    out->channel = payload[1];
    out->points = get_u16(payload + 2);
    return scope_request_valid(out);
}

/* Part bounds, and two bytes per point for the known encodings. */
static int scope_valid(const dfe_scope *s)
{
    if ((uint32_t)s->first_point + s->point_count > s->total_points) {
        return 0;
    }
    if (s->channel == DFE_SCOPE_CHANNEL_PAIR) {
        return s->kind == 1u && s->encoding == 1u &&
               scope_pair_counts_even(s->total_points) &&
               scope_pair_counts_even(s->first_point) &&
               scope_pair_counts_even(s->point_count) &&
               (uint32_t)s->data_len == 2u * (uint32_t)s->point_count;
    }
    return (s->encoding != 1u && s->encoding != 2u) ||
           (uint32_t)s->data_len == 2u * (uint32_t)s->point_count;
}

size_t dfe_scope_build(const dfe_scope *in, uint8_t *out, size_t cap)
{
    size_t len;

    if (in == NULL || out == NULL || (in->data == NULL && in->data_len != 0u) || !scope_valid(in)) {
        return 0;
    }
    len = DFE_SCOPE_HEADER_SIZE + (size_t)in->data_len;
    if (len > cap || len > DFE_PROTO_MAX_PAYLOAD) {
        return 0;
    }
    put_u16(out, in->capture_id);
    out[2] = in->kind;
    out[3] = in->channel;
    out[4] = in->encoding;
    out[5] = in->flags;
    put_u32(out + 6, in->rate_hz);
    put_u16(out + 10, in->total_points);
    put_u16(out + 12, in->first_point);
    put_u16(out + 14, in->point_count);
    put_u16(out + 16, in->data_len);
    if (in->data_len != 0u) {
        memcpy(out + DFE_SCOPE_HEADER_SIZE, in->data, in->data_len);
    }
    return len;
}

int dfe_scope_parse(const uint8_t *payload, size_t len, dfe_scope *out)
{
    if (payload == NULL || out == NULL || len < DFE_SCOPE_HEADER_SIZE) {
        return 0;
    }
    out->capture_id = get_u16(payload);
    out->kind = payload[2];
    out->channel = payload[3];
    out->encoding = payload[4];
    out->flags = payload[5];
    out->rate_hz = get_u32(payload + 6);
    out->total_points = get_u16(payload + 10);
    out->first_point = get_u16(payload + 12);
    out->point_count = get_u16(payload + 14);
    out->data_len = get_u16(payload + 16);
    out->data = payload + DFE_SCOPE_HEADER_SIZE;
    return len - DFE_SCOPE_HEADER_SIZE >= out->data_len && scope_valid(out);
}

int16_t dfe_scope_point(const dfe_scope *scope, unsigned i)
{
    return get_i16(scope->data + 2u * (size_t)i);
}

/* ------------------------------------------------------------------ jRadio */

size_t dfe_jr_volume_build(uint8_t volume, uint8_t *out, size_t cap)
{
    if (out == NULL || cap < 1u || volume > DFE_JR_VOLUME_MAX) {
        return 0;
    }
    out[0] = volume;
    return 1;
}

int dfe_jr_volume_parse(const uint8_t *payload, size_t len, uint8_t *volume)
{
    if (payload == NULL || volume == NULL || len < 1u || payload[0] > DFE_JR_VOLUME_MAX) {
        return 0;
    }
    *volume = payload[0];
    return 1;
}

int dfe_jr_set_volume_parse(const uint8_t *payload, size_t len, uint8_t *volume)
{
    return len == 1u && dfe_jr_volume_parse(payload, len, volume);
}

size_t dfe_jr_i2s_format_build(const dfe_jr_i2s_format *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < 6u) {
        return 0;
    }
    put_u32(out, in->rate_hz);
    out[4] = in->bits;
    out[5] = in->channels;
    return 6;
}

int dfe_jr_i2s_format_parse(const uint8_t *payload, size_t len, dfe_jr_i2s_format *out)
{
    if (payload == NULL || out == NULL || len != 6u) {
        return 0;
    }
    out->rate_hz = get_u32(payload);
    out->bits = payload[4];
    out->channels = payload[5];
    return 1;
}

size_t dfe_jr_level_build(const dfe_jr_level *in, uint8_t *out, size_t cap)
{
    if (in == NULL || out == NULL || cap < 4u) {
        return 0;
    }
    put_u16(out, in->rms_l);
    put_u16(out + 2, in->rms_r);
    return 4;
}

int dfe_jr_level_parse(const uint8_t *payload, size_t len, dfe_jr_level *out)
{
    if (payload == NULL || out == NULL || len < 4u) {
        return 0;
    }
    out->rms_l = get_u16(payload);
    out->rms_r = get_u16(payload + 2);
    return 1;
}
