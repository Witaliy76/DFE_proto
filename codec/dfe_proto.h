/*
 * SPDX-License-Identifier: MIT
 *
 * dfe_proto.h — DFE protocol codec: frame envelope and TLV.
 *
 * Wire format (docs/PROTOCOL.md, section 14), per frame:
 *
 *   0xC0 | type u8 | flags u8 | seq u8 | len16 LE | payload[len] | crc16 LE | 0xC0
 *
 *   0xC0 .......... SLIP END, also the leading delimiter
 *   type, flags, seq, len16 (payload length, 0..DFE_PROTO_MAX_PAYLOAD)
 *   crc16 ......... CRC-16/CCITT-FALSE over type..payload (header + payload), LE
 *   escaping ...... SLIP RFC 1055: 0xC0 -> DB DC, 0xDB -> DB DD
 *
 * Plain C99: no heap, no ESP-IDF, no globals. All buffers are caller-owned.
 * The codec knows nothing about message types; `type`, `flags` and TLV tags are
 * opaque bytes here.
 */
#ifndef DFE_PROTO_H
#define DFE_PROTO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------- constants */

#define DFE_PROTO_MAX_PAYLOAD 520u
#define DFE_PROTO_HEADER_SIZE 5u /* type, flags, seq, len16 */
#define DFE_PROTO_CRC_SIZE 2u

/* Largest unescaped frame: header + payload + CRC (527). */
#define DFE_PROTO_MAX_FRAME_SIZE \
    (DFE_PROTO_HEADER_SIZE + DFE_PROTO_MAX_PAYLOAD + DFE_PROTO_CRC_SIZE)

/* Worst case on the wire: leading END + every raw byte escaped + trailing END. */
#define DFE_PROTO_MAX_WIRE_SIZE (2u + 2u * DFE_PROTO_MAX_FRAME_SIZE)

#define DFE_PROTO_END 0xC0u
#define DFE_PROTO_ESC 0xDBu
#define DFE_PROTO_ESC_END 0xDCu
#define DFE_PROTO_ESC_ESC 0xDDu

/* Frame flags (bit values follow jRadio's jbt_proto, reused with the author's
   permission; numbers only, no code). */
#define DFE_PROTO_FLAG_WANT_ACK 0x01u /* set by the sender that wants an ACK */
#define DFE_PROTO_FLAG_IS_ACK 0x02u   /* this frame is an ACK for `seq` */

/* Message type of the ACK frame (jbt_proto ACK). Its payload is
   `u8 seq acknowledged | u8 result`; see dfe_proto_result. */
#define DFE_PROTO_MSG_ACK 0xFEu

/* ACK results. */
enum dfe_proto_result {
    DFE_PROTO_RESULT_OK = 0,
    DFE_PROTO_RESULT_BAD_ARG = 1,
    DFE_PROTO_RESULT_BUSY = 2,
    DFE_PROTO_RESULT_UNSUPPORTED = 3,
    DFE_PROTO_RESULT_FAILED = 4,
    DFE_PROTO_RESULT_UNAUTHORIZED = 5,
    DFE_PROTO_RESULT_CONFLICT = 6,
    DFE_PROTO_RESULT_NOT_FOUND = 7,
    DFE_PROTO_RESULT_RATE_LIMITED = 8,
    DFE_PROTO_RESULT_STALE_LAYOUT = 9,
    DFE_PROTO_RESULT_TOO_LARGE = 10,
    DFE_PROTO_RESULT_INTERNAL = 11
};

/* ---------------------------------------------------------------------- CRC */

/* CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection, xorout 0.
   Check value: dfe_proto_crc16("123456789", 9) == 0x29B1. */
uint16_t dfe_proto_crc16(const uint8_t *data, size_t len);

/* Incremental form for streaming: start with 0xFFFF. */
uint16_t dfe_proto_crc16_update(uint16_t crc, uint8_t byte);

/* ------------------------------------------------------------------- frames */

/* A decoded frame. `payload` points into the decoder's buffer and is valid only
   until the next dfe_proto_dec_feed() call (with any byte, not just one that
   returns a frame) or dfe_proto_dec_reset(). Copy it out if it is needed later. */
typedef struct {
    uint8_t type;
    uint8_t flags;
    uint8_t seq;
    uint16_t payload_len;
    const uint8_t *payload;
} dfe_proto_frame;

/* Encode one frame into `out`: header + payload + CRC, SLIP-escaped, with a
   leading and a trailing 0xC0. `payload` may be NULL when `payload_len` is 0.
   Returns the number of bytes written, or 0 when `payload_len` exceeds
   DFE_PROTO_MAX_PAYLOAD or `out_cap` is too small (contents of `out` are then
   undefined). A valid frame is never empty, so 0 always means failure. */
size_t dfe_proto_frame_encode(uint8_t type, uint8_t flags, uint8_t seq,
                              const uint8_t *payload, uint16_t payload_len,
                              uint8_t *out, size_t out_cap);

/* ---------------------------------------------------------------- decoding */

typedef enum {
    DFE_PROTO_EV_NONE = 0,     /* byte consumed, nothing to report */
    DFE_PROTO_EV_FRAME,        /* good frame, `frame` filled */
    DFE_PROTO_EV_ERR_CRC,      /* frame complete, CRC mismatch */
    DFE_PROTO_EV_ERR_LEN,      /* frame shorter than header+CRC, or len16 does not match */
    DFE_PROTO_EV_ERR_OVERLONG, /* frame longer than the buffer or than MAX_PAYLOAD */
    DFE_PROTO_EV_ERR_ESCAPE    /* 0xDB followed by something other than 0xDC/0xDD */
} dfe_proto_event;

/* Error counters, never reset by the decoder itself. */
typedef struct {
    uint32_t frames_ok;
    uint32_t err_crc;
    uint32_t err_len;
    uint32_t err_overlong;
    uint32_t err_escape;
} dfe_proto_stats;

typedef struct {
    uint8_t *buf;   /* caller-owned frame buffer */
    size_t cap;     /* its size in bytes; DFE_PROTO_MAX_FRAME_SIZE covers every legal frame */
    size_t len;     /* bytes of the frame being assembled */
    uint8_t esc;    /* previous byte was 0xDB */
    uint8_t dropping; /* frame already reported as bad, discard until next END */
    dfe_proto_stats stats;
} dfe_proto_decoder;

/* `buf` must stay alive for the lifetime of the decoder; `cap` 0 is allowed
   (every frame is then reported as overlong). */
void dfe_proto_dec_init(dfe_proto_decoder *d, uint8_t *buf, size_t cap);

/* Drop the partial frame and clear the SLIP state; statistics are kept. */
void dfe_proto_dec_reset(dfe_proto_decoder *d);

/* Feed one byte. On DFE_PROTO_EV_FRAME the header fields are copied into
   `frame` (ignored when `frame` is NULL) and its payload points into `d->buf`.
   An error event increments the matching counter and drops the frame: the rest
   of it is discarded up to the next END, after which the decoder is back in
   sync. A single bad frame is reported once, not once per following byte. */
dfe_proto_event dfe_proto_dec_feed(dfe_proto_decoder *d, uint8_t byte,
                                   dfe_proto_frame *frame);

/* --------------------------------------------------------------------- TLV */

/* TLV item: tag u8 | len u8 | value[len]. Unknown tags are skipped by the
   caller simply by calling dfe_proto_tlv_next() again. */
typedef struct {
    uint8_t tag;
    uint8_t len;
    const uint8_t *value;
} dfe_proto_tlv;

/* Append one item at buf[*pos]. Bounds-checked: returns 1 on success, 0 when
   the value is longer than 255 bytes or does not fit into `cap`. `*pos` is
   unchanged on failure. `value` may be NULL when `len` is 0. */
int dfe_proto_tlv_put(uint8_t *buf, size_t cap, size_t *pos, uint8_t tag,
                      const void *value, size_t len);

/* Read the item at buf[*pos]. Returns 1 and advances `*pos` when an item was
   read, 0 at the end of the buffer, -1 when the buffer ends inside an item
   (`*pos` is then left at the end of the buffer). */
int dfe_proto_tlv_next(const uint8_t *buf, size_t len, size_t *pos,
                       dfe_proto_tlv *out);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* DFE_PROTO_H */
