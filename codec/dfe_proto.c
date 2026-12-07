/*
 * SPDX-License-Identifier: MIT
 *
 * dfe_proto.c — DFE protocol codec: frame envelope and TLV.
 * See dfe_proto.h for the wire format and docs/PROTOCOL.md for the spec.
 */
#include "dfe_proto.h"

/* CRC-16/CCITT-FALSE, bitwise: poly 0x1021, init 0xFFFF, no reflection. */
uint16_t dfe_proto_crc16_update(uint16_t crc, uint8_t byte)
{
    crc ^= (uint16_t)((uint16_t)byte << 8);
    for (unsigned i = 0; i < 8; i++) {
        if (crc & 0x8000u) {
            crc = (uint16_t)((uint16_t)(crc << 1) ^ 0x1021u);
        } else {
            crc = (uint16_t)(crc << 1);
        }
    }
    return crc;
}

uint16_t dfe_proto_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFFu;
    if (data == NULL) {
        return crc;
    }
    for (size_t i = 0; i < len; i++) {
        crc = dfe_proto_crc16_update(crc, data[i]);
    }
    return crc;
}

/* ------------------------------------------------------------------ encode */

/* Escape one byte into out[*pos]; returns 0 when it does not fit. */
static int put_escaped(uint8_t *out, size_t out_cap, size_t *pos, uint8_t byte)
{
    if (byte == DFE_PROTO_END) {
        if (*pos + 2u > out_cap) {
            return 0;
        }
        out[(*pos)++] = DFE_PROTO_ESC;
        out[(*pos)++] = DFE_PROTO_ESC_END;
        return 1;
    }
    if (byte == DFE_PROTO_ESC) {
        if (*pos + 2u > out_cap) {
            return 0;
        }
        out[(*pos)++] = DFE_PROTO_ESC;
        out[(*pos)++] = DFE_PROTO_ESC_ESC;
        return 1;
    }
    if (*pos + 1u > out_cap) {
        return 0;
    }
    out[(*pos)++] = byte;
    return 1;
}

size_t dfe_proto_frame_encode(uint8_t type, uint8_t flags, uint8_t seq,
                              const uint8_t *payload, uint16_t payload_len,
                              uint8_t *out, size_t out_cap)
{
    uint8_t header[DFE_PROTO_HEADER_SIZE];
    size_t pos = 0;
    uint16_t crc;

    if (out == NULL) {
        return 0;
    }
    if (payload_len > DFE_PROTO_MAX_PAYLOAD) {
        return 0;
    }
    if (payload == NULL && payload_len != 0) {
        return 0;
    }

    header[0] = type;
    header[1] = flags;
    header[2] = seq;
    header[3] = (uint8_t)(payload_len & 0xFFu);
    header[4] = (uint8_t)((payload_len >> 8) & 0xFFu);

    /* Leading END: the frame is self-delimiting, a receiver may start mid-stream.
       The delimiter itself is a bare 0xC0, never escaped. */
    if (pos + 1u > out_cap) {
        return 0;
    }
    out[pos++] = DFE_PROTO_END;
    for (size_t i = 0; i < DFE_PROTO_HEADER_SIZE; i++) {
        if (put_escaped(out, out_cap, &pos, header[i]) == 0) {
            return 0;
        }
    }
    for (size_t i = 0; i < (size_t)payload_len; i++) {
        if (put_escaped(out, out_cap, &pos, payload[i]) == 0) {
            return 0;
        }
    }

    crc = dfe_proto_crc16_update(0xFFFFu, header[0]);
    for (size_t i = 1; i < DFE_PROTO_HEADER_SIZE; i++) {
        crc = dfe_proto_crc16_update(crc, header[i]);
    }
    for (size_t i = 0; i < (size_t)payload_len; i++) {
        crc = dfe_proto_crc16_update(crc, payload[i]);
    }
    if (put_escaped(out, out_cap, &pos, (uint8_t)(crc & 0xFFu)) == 0) {
        return 0;
    }
    if (put_escaped(out, out_cap, &pos, (uint8_t)((crc >> 8) & 0xFFu)) == 0) {
        return 0;
    }
    if (pos + 1u > out_cap) {
        return 0;
    }
    out[pos++] = DFE_PROTO_END;
    return pos;
}

/* ------------------------------------------------------------------ decode */

void dfe_proto_dec_reset(dfe_proto_decoder *d)
{
    if (d == NULL) {
        return;
    }
    d->len = 0;
    d->esc = 0;
    d->dropping = 0;
}

void dfe_proto_dec_init(dfe_proto_decoder *d, uint8_t *buf, size_t cap)
{
    if (d == NULL) {
        return;
    }
    d->buf = buf;
    d->cap = (buf == NULL) ? 0u : cap;
    d->stats.frames_ok = 0;
    d->stats.err_crc = 0;
    d->stats.err_len = 0;
    d->stats.err_overlong = 0;
    d->stats.err_escape = 0;
    dfe_proto_dec_reset(d);
}

/* Count an error and drop the current frame. When the failure was detected
   somewhere in the middle of a frame (`at_end` == 0), the rest of the bytes are
   discarded up to the next END; when END itself closed the frame, resync has
   already happened, so the next bytes belong to a new frame. */
static dfe_proto_event fail(dfe_proto_decoder *d, dfe_proto_event ev, int at_end)
{
    switch (ev) {
    case DFE_PROTO_EV_ERR_CRC:
        d->stats.err_crc++;
        break;
    case DFE_PROTO_EV_ERR_LEN:
        d->stats.err_len++;
        break;
    case DFE_PROTO_EV_ERR_OVERLONG:
        d->stats.err_overlong++;
        break;
    case DFE_PROTO_EV_ERR_ESCAPE:
    default:
        d->stats.err_escape++;
        break;
    }
    d->len = 0;
    d->esc = 0;
    d->dropping = at_end ? 0u : 1u;
    return ev;
}

/* END seen: validate the accumulated bytes, if any. */
static dfe_proto_event finish(dfe_proto_decoder *d, dfe_proto_frame *frame)
{
    uint16_t len16;
    uint16_t want;
    uint16_t got;
    size_t body;

    if (d->dropping) { /* tail of a frame already reported as bad */
        d->dropping = 0;
        d->len = 0;
        d->esc = 0;
        return DFE_PROTO_EV_NONE;
    }
    if (d->esc) { /* 0xDB just before END: the escaped byte was lost */
        return fail(d, DFE_PROTO_EV_ERR_ESCAPE, 1);
    }
    if (d->len == 0) { /* idle delimiter, or END right after another END */
        return DFE_PROTO_EV_NONE;
    }
    if (d->len < DFE_PROTO_HEADER_SIZE + DFE_PROTO_CRC_SIZE) {
        return fail(d, DFE_PROTO_EV_ERR_LEN, 1);
    }

    len16 = (uint16_t)((uint16_t)d->buf[3] | (uint16_t)((uint16_t)d->buf[4] << 8));
    if (len16 > DFE_PROTO_MAX_PAYLOAD) {
        return fail(d, DFE_PROTO_EV_ERR_OVERLONG, 1);
    }
    body = DFE_PROTO_HEADER_SIZE + (size_t)len16;
    if (d->len != body + DFE_PROTO_CRC_SIZE) { /* truncated or padded frame */
        return fail(d, DFE_PROTO_EV_ERR_LEN, 1);
    }

    got = (uint16_t)((uint16_t)d->buf[body] | (uint16_t)((uint16_t)d->buf[body + 1u] << 8));
    want = dfe_proto_crc16(d->buf, body);
    if (got != want) {
        return fail(d, DFE_PROTO_EV_ERR_CRC, 1);
    }

    d->stats.frames_ok++;
    d->len = 0;
    d->esc = 0;
    if (frame != NULL) {
        frame->type = d->buf[0];
        frame->flags = d->buf[1];
        frame->seq = d->buf[2];
        frame->payload_len = len16;
        frame->payload = (len16 != 0u) ? (const uint8_t *)(d->buf + DFE_PROTO_HEADER_SIZE) : NULL;
    }
    return DFE_PROTO_EV_FRAME;
}

dfe_proto_event dfe_proto_dec_feed(dfe_proto_decoder *d, uint8_t byte,
                                   dfe_proto_frame *frame)
{
    if (d == NULL) {
        return DFE_PROTO_EV_NONE;
    }
    if (byte == DFE_PROTO_END) {
        return finish(d, frame);
    }
    if (d->dropping) { /* discarding the rest of a bad frame */
        return DFE_PROTO_EV_NONE;
    }
    if (d->esc) {
        d->esc = 0;
        if (byte == DFE_PROTO_ESC_END) {
            byte = DFE_PROTO_END;
        } else if (byte == DFE_PROTO_ESC_ESC) {
            byte = DFE_PROTO_ESC;
        } else {
            return fail(d, DFE_PROTO_EV_ERR_ESCAPE, 0);
        }
    } else if (byte == DFE_PROTO_ESC) {
        d->esc = 1;
        return DFE_PROTO_EV_NONE;
    }

    if (d->len >= d->cap || d->len >= DFE_PROTO_MAX_FRAME_SIZE) {
        return fail(d, DFE_PROTO_EV_ERR_OVERLONG, 0);
    }
    d->buf[d->len++] = byte;
    return DFE_PROTO_EV_NONE;
}

/* --------------------------------------------------------------------- TLV */

int dfe_proto_tlv_put(uint8_t *buf, size_t cap, size_t *pos, uint8_t tag,
                      const void *value, size_t len)
{
    const uint8_t *src = (const uint8_t *)value;
    size_t p;

    if (buf == NULL || pos == NULL || len > 0xFFu) {
        return 0;
    }
    if (len != 0 && src == NULL) {
        return 0;
    }
    p = *pos;
    if (p > cap || cap - p < len + 2u) {
        return 0;
    }
    buf[p++] = tag;
    buf[p++] = (uint8_t)len;
    for (size_t i = 0; i < len; i++) {
        buf[p++] = src[i];
    }
    *pos = p;
    return 1;
}

int dfe_proto_tlv_next(const uint8_t *buf, size_t len, size_t *pos,
                       dfe_proto_tlv *out)
{
    size_t p;
    size_t item_len;

    if (buf == NULL || pos == NULL || out == NULL) {
        return 0;
    }
    p = *pos;
    if (p >= len) {
        return 0; /* end of buffer */
    }
    if (len - p < 2u) {
        *pos = len;
        return -1; /* header cut short */
    }
    item_len = (size_t)buf[p + 1u];
    if (len - p - 2u < item_len) {
        *pos = len;
        return -1; /* value runs past the end */
    }
    out->tag = buf[p];
    out->len = (uint8_t)item_len;
    out->value = (item_len != 0u) ? (const uint8_t *)(buf + p + 2u) : NULL;
    *pos = p + 2u + item_len;
    return 1;
}
