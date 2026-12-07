/*
 * SPDX-License-Identifier: MIT
 *
 * dfe_proto_v1.h - message payloads of DFE protocol v1.0 (docs/PROTOCOL.md).
 * Covered so far: PING, PONG, PROTOCOL_INFO, DEVICE_INFO, CAPS, BLOCK_DESC,
 * SET_BLOCK, BLOCK_EVENT and their requests.
 *
 * Plain C99: no heap, no globals. Builders and parsers work on payloads; the
 * frame envelope is in dfe_proto.h.
 */
#ifndef DFE_PROTO_V1_H
#define DFE_PROTO_V1_H

#include "dfe_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Message types. GET_PROTOCOL_INFO, GET_DEVICE_INFO and PING carry no payload. */
#define DFE_MSG_PING 0x0Du
#define DFE_MSG_GET_DEVICE_INFO 0x51u
#define DFE_MSG_GET_PROTOCOL_INFO 0x52u
#define DFE_MSG_PONG 0x8Bu
#define DFE_MSG_DEVICE_INFO 0xD0u
#define DFE_MSG_PROTOCOL_INFO 0xD1u

#define DFE_PONG_PROTOCOL 3u
#define DFE_PONG_SIZE 5u
#define DFE_PROTOCOL_INFO_SIZE 21u
#define DFE_DEVICE_INFO_FIXED_SIZE 24u
#define DFE_DEVICE_ID_SIZE 16u

/* DEVICE_INFO TLV tags. */
#define DFE_TAG_DEV_NAME 0x34u
#define DFE_TAG_DEV_FW_VERSION 0x36u
#define DFE_TAG_DEV_MODEL 0x38u
#define DFE_TAG_DEV_HW_VERSION 0x39u
#define DFE_TAG_DEV_MANUFACTURER 0x3Au
#define DFE_TAG_DEV_SERIAL 0x3Bu

typedef struct {
    uint8_t protocol;
    uint8_t fw_major;
    uint8_t fw_minor;
    uint16_t fw_build;
} dfe_pong;

typedef struct {
    uint8_t major;
    uint8_t minor;
    uint8_t patch;
    uint8_t min_compatible_minor;
    uint16_t max_payload;
    uint8_t max_inflight;
    uint16_t transport_bits;
    uint32_t feature_bits;
    uint32_t session_id;
    uint32_t state_revision;
} dfe_protocol_info;

/* UTF-8 text, not NUL-terminated. len 0 means the optional item is absent. */
typedef struct {
    const char *ptr;
    uint8_t len;
} dfe_str;

typedef struct {
    uint8_t device_id[DFE_DEVICE_ID_SIZE];
    uint32_t boot_id;
    uint8_t device_class;
    uint8_t max_sessions;
    uint8_t active_sessions;
    uint8_t flags;
    dfe_str name;         /* mandatory, 1..31 bytes */
    dfe_str fw_version;   /* mandatory, 1..23 */
    dfe_str model;        /* optional, 1..31 */
    dfe_str hw_version;   /* optional, 1..23 */
    dfe_str manufacturer; /* optional, 1..31 */
    dfe_str serial;       /* optional, 1..31 */
} dfe_device_info;

/* Builders return the payload length, or 0 when the buffer is too small or a
   field breaks the specification. */
size_t dfe_pong_build(const dfe_pong *in, uint8_t *out, size_t cap);
size_t dfe_protocol_info_build(const dfe_protocol_info *in, uint8_t *out, size_t cap);
size_t dfe_device_info_build(const dfe_device_info *in, uint8_t *out, size_t cap);

/* Parsers return 1 on success, 0 for a damaged payload (`out` is then
   undefined). Extra trailing bytes of PONG and PROTOCOL_INFO and unknown TLV
   tags of DEVICE_INFO are skipped (section 31). Strings of dfe_device_info
   point into `payload`. */
int dfe_pong_parse(const uint8_t *payload, size_t len, dfe_pong *out);
int dfe_protocol_info_parse(const uint8_t *payload, size_t len, dfe_protocol_info *out);
int dfe_device_info_parse(const uint8_t *payload, size_t len, dfe_device_info *out);

/* -------------------------------------------------------- capabilities */

#define DFE_MSG_GET_CAPS 0x40u /* no payload */
#define DFE_MSG_CAPS 0xC0u
#define DFE_CAPS_FIXED_SIZE 18u
#define DFE_DSP_PROTO_VERSION 3u

#define DFE_TAG_CAPS_NAME 0x34u
#define DFE_TAG_CAPS_CORE_VERSION 0x35u
#define DFE_TAG_CAPS_FW_VERSION 0x36u

typedef struct {
    uint8_t dsp_proto_version;
    uint32_t layout_fp;
    uint16_t param_count;
    uint16_t slot_count;
    uint32_t feature_bits;
    uint32_t max_rate_hz;
    uint8_t slot_bits_mask;
    dfe_str name;         /* mandatory, 1..31 bytes */
    dfe_str core_version; /* mandatory, 1..23 */
    dfe_str fw_version;   /* mandatory, 1..23 */
} dfe_caps;

size_t dfe_caps_build(const dfe_caps *in, uint8_t *out, size_t cap);
int dfe_caps_parse(const uint8_t *payload, size_t len, dfe_caps *out);

/* -------------------------------------------------------------- blocks */

#define DFE_MSG_SET_BLOCK 0x44u
#define DFE_MSG_GET_BLOCK_DESC 0x4Fu
#define DFE_MSG_BLOCK_DESC 0xCBu
#define DFE_MSG_BLOCK_EVENT 0xCDu

#define DFE_RANGE_REQUEST_SIZE 4u
#define DFE_BLOCK_DESC_HEADER_SIZE 14u
#define DFE_BLOCK_EVENT_SIZE 15u
#define DFE_NAME_MAX 31u

#define DFE_BLOCK_IS_BLOCK 0x01u
#define DFE_BLOCK_PRESENT 0x02u
#define DFE_BLOCK_ENABLED 0x04u
#define DFE_BLOCK_CAN_DISABLE 0x08u
#define DFE_BLOCK_AUTO_OFF 0x10u
#define DFE_BLOCK_PERSISTED 0x20u

#define DFE_TAG_EXPECTED_REVISION 0x3Eu

/* "first_index, max_count" request, used by list requests. */
typedef struct {
    uint16_t first_index;
    uint16_t max_count; /* 0: as many as fit */
} dfe_range_request;

size_t dfe_range_request_build(const dfe_range_request *in, uint8_t *out, size_t cap);
/* Module side: strict, any other length is BAD_ARG. */
int dfe_range_request_parse(const uint8_t *payload, size_t len, dfe_range_request *out);

typedef struct {
    uint16_t first_index;
    uint16_t count;
    uint16_t slots_left;
    uint32_t layout_fp;
    uint32_t state_revision;
} dfe_block_desc_header;

typedef struct {
    uint16_t slot;
    uint8_t flags;
    dfe_str name;    /* 1..31 */
    dfe_str type_id; /* 1..31 */
} dfe_block_record;

/* Module side. begin() writes the header with count 0 and returns its size (0 if
   `cap` is too small). add() appends a record at *pos and increments the count;
   it returns 0 and changes nothing when the record does not fit or is invalid.
   `header->count` is ignored; set_left() stores slots_left once it is known. */
size_t dfe_block_desc_begin(const dfe_block_desc_header *header, uint8_t *out, size_t cap);
int dfe_block_desc_add(const dfe_block_record *record, uint8_t *out, size_t cap, size_t *pos);
void dfe_block_desc_set_left(uint8_t *out, uint16_t slots_left);

/* Host side. parse() validates the whole payload (all `count` records); then
   call next() with *pos = DFE_BLOCK_DESC_HEADER_SIZE, `count` times. */
int dfe_block_desc_parse(const uint8_t *payload, size_t len, dfe_block_desc_header *out);
int dfe_block_desc_next(const uint8_t *payload, size_t len, size_t *pos, dfe_block_record *out);

typedef struct {
    uint16_t slot;
    uint8_t enabled; /* 0 or 1 */
    uint32_t layout_fp;
    uint8_t has_expected_revision;
    uint32_t expected_revision;
} dfe_set_block;

size_t dfe_set_block_build(const dfe_set_block *in, uint8_t *out, size_t cap);
/* Module side: strict (0 means answer BAD_ARG). */
int dfe_set_block_parse(const uint8_t *payload, size_t len, dfe_set_block *out);

typedef struct {
    uint16_t slot;
    uint8_t flags;
    uint32_t layout_fp;
    uint32_t state_revision;
    uint32_t origin_session_id;
} dfe_block_event;

size_t dfe_block_event_build(const dfe_block_event *in, uint8_t *out, size_t cap);
int dfe_block_event_parse(const uint8_t *payload, size_t len, dfe_block_event *out);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* DFE_PROTO_V1_H */
