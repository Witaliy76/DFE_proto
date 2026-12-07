/*
 * SPDX-License-Identifier: MIT
 *
 * dfe_proto_v1.h - message payloads of DFE protocol v1.0 (docs/PROTOCOL.md).
 * Covered so far: PING, PONG, PROTOCOL_INFO, DEVICE_INFO and their requests.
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

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* DFE_PROTO_V1_H */
