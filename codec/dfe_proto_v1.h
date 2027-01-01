/*
 * SPDX-License-Identifier: MIT
 *
 * dfe_proto_v1.h - message payloads of DFE protocol v1.0 (docs/PROTOCOL.md).
 * Covered so far: PING, PONG, PROTOCOL_INFO, DEVICE_INFO, CAPS, BLOCK_DESC,
 * SET_BLOCK, BLOCK_EVENT, DESC, STATE, SET_PARAM, PARAM, their requests, the
 * layout fingerprint, ACK, BYPASS, VOLUME, SUBSCRIBE, METER_DESC, METERS, LOAD,
 * EQ_CURVE, EVENT and LOG: everything of the base level; plus sessions,
 * Coordinator, RESET, STREAM, VOLUME_OWNER, FORMAT, module presets,
 * diagnostics, scope and the jRadio messages: every message of version 1.0. Floats are IEEE 754 binary32.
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

/* ---------------------------------------------------------- parameters */

#define DFE_MSG_GET_DESC 0x41u  /* dfe_range_request */
#define DFE_MSG_GET_STATE 0x42u /* dfe_range_request */
#define DFE_MSG_SET_PARAM 0x43u
#define DFE_MSG_DESC 0xC1u
#define DFE_MSG_STATE 0xC2u
#define DFE_MSG_PARAM 0xC3u

#define DFE_DESC_HEADER_SIZE 10u
#define DFE_STATE_HEADER_SIZE 14u
#define DFE_STATE_MAX_VALUES 126u
#define DFE_PARAM_SIZE 18u
#define DFE_ID_MAX 63u

enum { DFE_TYPE_FLOAT = 0, DFE_TYPE_INT = 1, DFE_TYPE_BOOL = 2, DFE_TYPE_ENUM = 3 };

#define DFE_PARAM_ADVANCED 0x01u
#define DFE_PARAM_READ_ONLY 0x02u
#define DFE_PARAM_REQUIRES_RESTART 0x04u
#define DFE_PARAM_HIDDEN 0x08u
#define DFE_PARAM_VOLATILE 0x10u
#define DFE_PARAM_AUTO_CAPABLE 0x20u

#define DFE_TAG_DESC_LABEL 0x37u
#define DFE_TAG_DESC_ENUM_ITEMS 0x38u
#define DFE_TAG_DESC_GROUP 0x39u
#define DFE_TAG_DESC_UNIT 0x3Au
#define DFE_TAG_DESC_UI_HINT 0x3Cu
#define DFE_TAG_DESC_PRECISION 0x3Du

typedef struct {
    uint16_t first_index;
    uint16_t count;
    uint16_t params_left;
    uint32_t layout_fp;
} dfe_desc_header;

typedef struct {
    uint16_t index;
    uint16_t slot;
    uint8_t type;
    uint8_t scale; /* 0 linear, 1 logarithmic */
    uint8_t flags;
    float min, max, def, step, smooth_ms;
    dfe_str id; /* 1..63 */
    /* optional items; len 0 / has_* 0 means absent */
    dfe_str enum_items; /* raw value: n, then n x (len, text); see dfe_enum_item */
    dfe_str group;      /* ..39 */
    dfe_str label;      /* ..31 */
    dfe_str unit;       /* ..15 */
    uint8_t has_ui_hint, ui_widget, ui_flags;
    uint8_t has_precision, precision;
} dfe_param_desc;

/* Identity strings, repeated after the records of the first DESC answer. */
typedef struct {
    dfe_str name;
    dfe_str core_version;
    dfe_str fw_version;
} dfe_identity;

/* Module side: begin(), add() for each record, then finish(). add() returns 0
   and changes nothing when the record is invalid or does not fit (room for the
   identity is kept). `identity` is required when first_index is 0. */
typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t pos;
    size_t reserve;
    const dfe_identity *identity;
} dfe_desc_writer;

int dfe_desc_begin(dfe_desc_writer *w, const dfe_desc_header *header,
                   const dfe_identity *identity, uint8_t *out, size_t cap);
int dfe_desc_add(dfe_desc_writer *w, const dfe_param_desc *param);
size_t dfe_desc_finish(dfe_desc_writer *w, uint16_t params_left);

/* Host side: parse() validates the whole payload; `identity` is filled when
   first_index is 0 and cleared otherwise. Then call next() `count` times,
   starting with *pos = DFE_DESC_HEADER_SIZE. */
int dfe_desc_parse(const uint8_t *payload, size_t len, dfe_desc_header *out,
                   dfe_identity *identity);
int dfe_desc_next(const uint8_t *payload, size_t len, size_t *pos, dfe_param_desc *out);

/* Item `i` of an ENUM_ITEMS value; 0 when there is no such item. */
int dfe_enum_item(dfe_str enum_items, unsigned i, dfe_str *out);

typedef struct {
    uint16_t first_index;
    uint16_t count;
    uint16_t params_left;
    uint32_t layout_fp;
    uint32_t state_revision;
} dfe_state_header;

size_t dfe_state_build(const dfe_state_header *header, const float *values,
                       uint8_t *out, size_t cap);
int dfe_state_parse(const uint8_t *payload, size_t len, dfe_state_header *out);
/* Value `i` of a payload accepted by dfe_state_parse(), i < count. */
float dfe_state_value(const uint8_t *payload, unsigned i);

typedef struct {
    uint8_t by_id; /* 0: index + layout_fp, 1: id */
    uint16_t index;
    uint32_t layout_fp;
    dfe_str id;
    float value;
    uint8_t has_expected_revision;
    uint32_t expected_revision;
} dfe_set_param;

size_t dfe_set_param_build(const dfe_set_param *in, uint8_t *out, size_t cap);
/* Module side: strict, NaN and Inf included (0 means answer BAD_ARG). */
int dfe_set_param_parse(const uint8_t *payload, size_t len, dfe_set_param *out);

typedef struct {
    uint16_t index;
    float value;
    uint32_t layout_fp;
    uint32_t state_revision;
    uint32_t origin_session_id;
} dfe_param_event;

size_t dfe_param_event_build(const dfe_param_event *in, uint8_t *out, size_t cap);
int dfe_param_event_parse(const uint8_t *payload, size_t len, dfe_param_event *out);

/* ------------------------------------------------- fingerprints (FNV-1a 32) */

/* Start with DFE_FP_INIT; add every name or id in order. The zero byte that
   follows each string is added by the function. */
#define DFE_FP_INIT 0x811C9DC5u
uint32_t dfe_fp_add(uint32_t fp, const char *str, size_t len);
/* Service parameter: the part after the first dot starts with '_'. */
int dfe_id_is_service(const char *id, size_t len);

/* ------------------------------------------- ACK, bypass, volume ------ */

#define DFE_TAG_ACK_ACTUAL_RATE 0x3Fu

typedef struct {
    uint8_t seq; /* of the acknowledged request */
    uint8_t result;
    uint8_t has_actual_rate;
    uint8_t actual_rate_hz;
} dfe_ack;

size_t dfe_ack_build(const dfe_ack *in, uint8_t *out, size_t cap);
int dfe_ack_parse(const uint8_t *payload, size_t len, dfe_ack *out);

#define DFE_MSG_SET_VOLUME_DSP 0x48u
#define DFE_MSG_BYPASS 0x4Cu
#define DFE_MSG_VOLUME_STATE 0xC4u
#define DFE_MSG_BYPASS_STATE 0xCCu
#define DFE_BYPASS_STATE_SIZE 10u
#define DFE_VOLUME_STATE_SIZE 13u

/* The BYPASS and volume commands: an empty payload reads (is_write 0). */
typedef struct {
    uint8_t is_write;
    uint8_t on; /* 0 or 1 */
    uint8_t has_expected_revision;
    uint32_t expected_revision;
} dfe_bypass_cmd;

typedef struct {
    uint8_t is_write;
    int16_t volume_cdb;
    uint8_t mute; /* 0 or 1 */
    int8_t balance_db;
    uint8_t has_expected_revision;
    uint32_t expected_revision;
} dfe_volume_cmd;

/* A read has length 0, so these builders report success as the return value and
   the length through *len. The parsers are the strict module side. */
int dfe_bypass_cmd_build(const dfe_bypass_cmd *in, uint8_t *out, size_t cap, size_t *len);
int dfe_bypass_cmd_parse(const uint8_t *payload, size_t len, dfe_bypass_cmd *out);
int dfe_volume_cmd_build(const dfe_volume_cmd *in, uint8_t *out, size_t cap, size_t *len);
int dfe_volume_cmd_parse(const uint8_t *payload, size_t len, dfe_volume_cmd *out);

typedef struct {
    uint8_t on;
    uint8_t transitioning;
    uint32_t state_revision;
    uint32_t origin_session_id;
} dfe_bypass_state;

typedef struct {
    int16_t volume_cdb;
    uint8_t mute;
    int8_t balance_db;
    uint8_t owner;
    uint32_t state_revision;
    uint32_t origin_session_id;
} dfe_volume_state;

size_t dfe_bypass_state_build(const dfe_bypass_state *in, uint8_t *out, size_t cap);
int dfe_bypass_state_parse(const uint8_t *payload, size_t len, dfe_bypass_state *out);
size_t dfe_volume_state_build(const dfe_volume_state *in, uint8_t *out, size_t cap);
int dfe_volume_state_parse(const uint8_t *payload, size_t len, dfe_volume_state *out);

/* ------------------------------------------------------------- meters */

#define DFE_MSG_SUBSCRIBE 0x49u
#define DFE_MSG_GET_METER_DESC 0x5Cu /* dfe_range_request */
#define DFE_MSG_METERS 0xC6u
#define DFE_MSG_METER_DESC 0xD7u
#define DFE_METER_DESC_HEADER_SIZE 10u

#define DFE_STREAM_LEVELS 0x0001u
#define DFE_STREAM_EFFECTIVE 0x0020u
#define DFE_STREAM_BLOCK_METERS 0x0040u

typedef struct {
    uint16_t streams_mask;
    uint8_t rate_hz;
    /* only with DFE_STREAM_BLOCK_METERS */
    uint32_t meters_fp;
    uint8_t mask_len; /* 1..32 */
    const uint8_t *mask;
} dfe_subscribe;

size_t dfe_subscribe_build(const dfe_subscribe *in, uint8_t *out, size_t cap);
int dfe_subscribe_parse(const uint8_t *payload, size_t len, dfe_subscribe *out);

typedef struct {
    uint16_t first_index;
    uint16_t count;
    uint16_t meters_left;
    uint32_t meters_fp;
} dfe_meter_desc_header;

typedef struct {
    uint16_t index;
    uint16_t slot;
    uint8_t kind;
    uint8_t value_type; /* 0 f32, 1 u32 */
    float min, max;
    dfe_str id;   /* 1..63 */
    dfe_str unit; /* 0..15 */
} dfe_meter_record;

/* Same usage as the block list functions. */
size_t dfe_meter_desc_begin(const dfe_meter_desc_header *header, uint8_t *out, size_t cap);
int dfe_meter_desc_add(const dfe_meter_record *record, uint8_t *out, size_t cap, size_t *pos);
void dfe_meter_desc_set_left(uint8_t *out, uint16_t meters_left);
int dfe_meter_desc_parse(const uint8_t *payload, size_t len, dfe_meter_desc_header *out);
int dfe_meter_desc_next(const uint8_t *payload, size_t len, size_t *pos, dfe_meter_record *out);

/* One (index, value) pair; `bits` holds the f32 or u32 as sent. */
typedef struct {
    uint16_t index;
    uint32_t bits;
} dfe_meter_value;

float dfe_bits_to_f32(uint32_t bits);
uint32_t dfe_f32_to_bits(float value);

/* A METERS frame. Only the parts named in streams_mask are used. */
typedef struct {
    uint16_t streams_mask;
    int16_t peak_l, peak_r, rms_l, rms_r;
    uint32_t layout_fp;
    uint8_t effective_count;
    uint32_t meters_fp;
    uint8_t block_count;
} dfe_meters;

size_t dfe_meters_build(const dfe_meters *in, const dfe_meter_value *effective,
                        const dfe_meter_value *block, uint8_t *out, size_t cap);
int dfe_meters_parse(const uint8_t *payload, size_t len, dfe_meters *out);
/* Pair `i` of a payload accepted by dfe_meters_parse(); 0 when out of range. */
int dfe_meters_effective(const uint8_t *payload, size_t len, unsigned i, dfe_meter_value *out);
int dfe_meters_block(const uint8_t *payload, size_t len, unsigned i, dfe_meter_value *out);

/* ------------------------------------------------- load and EQ curve */

#define DFE_MSG_GET_EQ_CURVE 0x4Eu
#define DFE_MSG_GET_LOAD 0x50u /* no payload */
#define DFE_MSG_LOAD 0xC8u
#define DFE_MSG_EQ_CURVE 0xCAu
#define DFE_LOAD_SIZE 11u
#define DFE_LOAD_HAS_SLOTS 0x01u
#define DFE_EQ_POINTS_MAX 128u

typedef struct {
    uint8_t flags;
    uint16_t mean_cdeg;
    uint16_t peak_cdeg;
    uint32_t overload_count;
    uint16_t window_ms;
    /* only with DFE_LOAD_HAS_SLOTS */
    uint32_t layout_fp;
    uint8_t slot_count;
} dfe_load;

typedef struct {
    uint16_t slot;
    uint16_t mean_cdeg;
    uint16_t peak_cdeg;
} dfe_slot_load;

size_t dfe_load_build(const dfe_load *in, const dfe_slot_load *slots, uint8_t *out, size_t cap);
int dfe_load_parse(const uint8_t *payload, size_t len, dfe_load *out);
int dfe_load_slot(const uint8_t *payload, size_t len, unsigned i, dfe_slot_load *out);

typedef struct {
    uint16_t slot;
    uint8_t n_points; /* 1..128 */
} dfe_eq_curve_request;

typedef struct {
    uint16_t slot;
    uint16_t f_min_hz;
    uint16_t f_max_hz;
    uint8_t n_points;
} dfe_eq_curve;

size_t dfe_eq_curve_request_build(const dfe_eq_curve_request *in, uint8_t *out, size_t cap);
int dfe_eq_curve_request_parse(const uint8_t *payload, size_t len, dfe_eq_curve_request *out);
size_t dfe_eq_curve_build(const dfe_eq_curve *in, const int16_t *cdb, uint8_t *out, size_t cap);
int dfe_eq_curve_parse(const uint8_t *payload, size_t len, dfe_eq_curve *out);
/* Point `i` in 0.01 dB of a payload accepted by dfe_eq_curve_parse(). */
int16_t dfe_eq_curve_point(const uint8_t *payload, unsigned i);

/* ------------------------------------------------------ events and log */

#define DFE_MSG_EVENT 0x89u
#define DFE_MSG_LOG 0x8Au
#define DFE_TAG_LOG_TEXT 0x20u

#define DFE_EVENT_FORMAT_CHANGED 0x41u
#define DFE_EVENT_PRESET_APPLIED 0x44u
#define DFE_EVENT_STATE_RESYNC 0x4Au
#define DFE_EVENT_PRESET_STORE_STATUS 0x4Bu /* D-136; optional CAPS bit 24 */

typedef struct {
    uint8_t code;
    uint8_t has_rate_hz, has_slot_bits, has_state_revision, has_reason;
    uint32_t rate_hz;       /* tag 0x32 */
    uint8_t slot_bits;      /* tag 0x33 */
    uint32_t state_revision; /* tag 0x34 */
    uint8_t reason;         /* tag 0x35 */
    const uint8_t *preset_id; /* tag 0x36, 16 bytes, NULL when absent */
    uint8_t has_skipped;
    uint16_t skipped; /* tag 0x37 */
} dfe_event;

size_t dfe_event_build(const dfe_event *in, uint8_t *out, size_t cap);
int dfe_event_parse(const uint8_t *payload, size_t len, dfe_event *out);

typedef struct {
    uint8_t level; /* 1 error, 2 warning */
    dfe_str text;
} dfe_log;

size_t dfe_log_build(const dfe_log *in, uint8_t *out, size_t cap);
int dfe_log_parse(const uint8_t *payload, size_t len, dfe_log *out);

/* ------------------------------------------------------------ sessions */

#define DFE_MSG_SESSION_OPEN 0x53u
#define DFE_MSG_SESSION_CLOSE 0x54u /* no payload */
#define DFE_MSG_SESSION_INFO 0xD2u
#define DFE_SESSION_INFO_SIZE 12u

typedef struct {
    const uint8_t *client_id; /* 16 bytes */
    uint8_t requested_role;   /* 1 observer, 2 controller, 3 admin */
    dfe_str name;             /* 1..31 */
    dfe_str version;          /* 1..23 */
    uint32_t client_capabilities;
} dfe_session_open;

typedef struct {
    uint32_t session_id;
    uint8_t granted_role;
    uint8_t max_inflight;
    uint8_t heartbeat_s;
    uint8_t session_flags;
    uint32_t boot_id;
} dfe_session_info;

size_t dfe_session_open_build(const dfe_session_open *in, uint8_t *out, size_t cap);
int dfe_session_open_parse(const uint8_t *payload, size_t len, dfe_session_open *out);
size_t dfe_session_info_build(const dfe_session_info *in, uint8_t *out, size_t cap);
int dfe_session_info_parse(const uint8_t *payload, size_t len, dfe_session_info *out);

/* --------------------------------------------------------- Coordinator */

#define DFE_MSG_AUTO 0x5Au
#define DFE_MSG_COORDINATOR 0x5Bu
#define DFE_MSG_AUTO_STATE 0xD5u
#define DFE_MSG_COORD_STATE 0xD6u
#define DFE_COORD_STATE_SIZE 9u

/* Check boxes: an empty payload reads all (is_write 0). `mask` holds
   (count + 7) / 8 bytes, the lowest bit of the first one is first_index. */
typedef struct {
    uint8_t is_write;
    uint32_t layout_fp;
    uint16_t first_index;
    uint16_t count;
    const uint8_t *mask;
} dfe_auto_cmd;

typedef struct {
    uint32_t layout_fp;
    uint16_t first_index;
    uint16_t count;
    const uint8_t *mask;
    uint32_t state_revision;
    uint32_t origin_session_id;
} dfe_auto_state;

typedef struct {
    uint8_t is_write;
    uint8_t on; /* 0 or 1 */
    uint8_t has_expected_revision;
    uint32_t expected_revision;
} dfe_coord_cmd;

typedef struct {
    uint8_t on;
    uint32_t state_revision;
    uint32_t origin_session_id;
} dfe_coord_state;

int dfe_auto_cmd_build(const dfe_auto_cmd *in, uint8_t *out, size_t cap, size_t *len);
int dfe_auto_cmd_parse(const uint8_t *payload, size_t len, dfe_auto_cmd *out);
size_t dfe_auto_state_build(const dfe_auto_state *in, uint8_t *out, size_t cap);
int dfe_auto_state_parse(const uint8_t *payload, size_t len, dfe_auto_state *out);
int dfe_coord_cmd_build(const dfe_coord_cmd *in, uint8_t *out, size_t cap, size_t *len);
int dfe_coord_cmd_parse(const uint8_t *payload, size_t len, dfe_coord_cmd *out);
size_t dfe_coord_state_build(const dfe_coord_state *in, uint8_t *out, size_t cap);
int dfe_coord_state_parse(const uint8_t *payload, size_t len, dfe_coord_state *out);

/* ------------------------------ reset, stream, volume owner, format */

#define DFE_MSG_STREAM 0x4Au
#define DFE_MSG_RESET 0x4Bu
#define DFE_MSG_VOLUME_OWNER 0x4Du
#define DFE_MSG_FORMAT 0xC5u
#define DFE_TAG_STATION_ID 0x30u
#define DFE_STATION_ID_MAX 63u
#define DFE_RESET_FACTORY 0x1Fu
#define DFE_FORMAT_SIZE 6u

typedef struct {
    uint32_t mask; /* bits of DFE_RESET_FACTORY, not zero */
    uint8_t has_expected_revision;
    uint32_t expected_revision;
} dfe_reset_cmd;

typedef struct {
    uint8_t kind;       /* 1 start, 2 stop, 3 source change */
    dfe_str station_id; /* len 0 when absent */
} dfe_stream_cmd;

typedef struct {
    uint8_t is_write;
    uint8_t owner; /* 0 shared, 1 module, 2 host */
} dfe_owner_cmd;

typedef struct {
    uint32_t rate_hz; /* 0 unknown */
    uint8_t slot_bits;
    uint8_t state; /* 0 running, 1 no clocks, 2 format error */
} dfe_format;

size_t dfe_reset_cmd_build(const dfe_reset_cmd *in, uint8_t *out, size_t cap);
int dfe_reset_cmd_parse(const uint8_t *payload, size_t len, dfe_reset_cmd *out);
size_t dfe_stream_cmd_build(const dfe_stream_cmd *in, uint8_t *out, size_t cap);
int dfe_stream_cmd_parse(const uint8_t *payload, size_t len, dfe_stream_cmd *out);
int dfe_owner_cmd_build(const dfe_owner_cmd *in, uint8_t *out, size_t cap, size_t *len);
int dfe_owner_cmd_parse(const uint8_t *payload, size_t len, dfe_owner_cmd *out);
size_t dfe_format_build(const dfe_format *in, uint8_t *out, size_t cap);
int dfe_format_parse(const uint8_t *payload, size_t len, dfe_format *out);

/* ------------------------------------------------------ module presets */

#define DFE_MSG_PRESET_BEGIN 0x45u
#define DFE_MSG_PRESET_CHUNK 0x46u
#define DFE_MSG_PRESET_COMMIT 0x47u
#define DFE_MSG_PRESET_LIST_GET 0x55u /* dfe_range_request */
#define DFE_MSG_PRESET_APPLY 0x56u
#define DFE_MSG_PRESET_DELETE 0x57u
#define DFE_MSG_PRESET_GET 0x5Du
#define DFE_MSG_PRESET_LIST 0xD3u
#define DFE_MSG_PRESET_TRANSFER 0xD8u
#define DFE_MSG_PRESET_DATA 0xD9u
#define DFE_MSG_PRESET_SAVE_CURRENT 0x5Eu /* D-136; optional CAPS bit 24 */
#define DFE_CAP_PRESET_CAPTURE_PERSIST (1u << 24) /* requires PRESET_STORAGE bit 15 */
#define DFE_CAP_PRESET_MANAGE (1u << 26)          /* rename, delete; requires bit 24 */
#define DFE_CAP_PRESET_SAVE_NOW (1u << 27)        /* SAVE_MODE; requires bit 24 */

#define DFE_PRESET_ID_SIZE 16u
#define DFE_PRESET_FORMAT 1u
#define DFE_PRESET_CHUNK_MAX 510u
#define DFE_PRESET_LIST_HEADER_SIZE 12u
#define DFE_PRESET_DATA_HEADER_SIZE 24u

typedef struct {
    const uint8_t *preset_id; /* 16 bytes */
    uint16_t format_version;
    uint32_t total_size;
    uint32_t crc32;
    dfe_str name; /* 1..31 */
} dfe_preset_begin;

typedef struct {
    uint32_t transfer_id;
    uint16_t max_chunk;
} dfe_preset_transfer;

typedef struct {
    uint32_t transfer_id;
    uint32_t offset;
    uint16_t len; /* 1..510 */
    const uint8_t *data;
} dfe_preset_chunk;

typedef struct {
    uint32_t transfer_id;
    uint32_t crc32;
} dfe_preset_commit;

typedef struct {
    const uint8_t *preset_id;
    uint32_t offset;
} dfe_preset_get;

typedef struct {
    const uint8_t *preset_id;
    uint32_t total_size;
    uint32_t offset;
    uint16_t len;
    const uint8_t *data;
} dfe_preset_data;

typedef struct {
    const uint8_t *preset_id;
    uint8_t has_expected_revision;
    uint32_t expected_revision;
} dfe_preset_apply; /* DELETE: dfe_preset_delete_*() */

typedef struct {
    uint16_t first_index;
    uint16_t count;
    uint16_t left;
    uint32_t max_size;
    uint16_t max_presets;
} dfe_preset_list_header;

typedef struct {
    const uint8_t *preset_id;
    dfe_str name; /* 1..31 */
} dfe_preset_entry;

size_t dfe_preset_begin_build(const dfe_preset_begin *in, uint8_t *out, size_t cap);
int dfe_preset_begin_parse(const uint8_t *payload, size_t len, dfe_preset_begin *out);
size_t dfe_preset_transfer_build(const dfe_preset_transfer *in, uint8_t *out, size_t cap);
int dfe_preset_transfer_parse(const uint8_t *payload, size_t len, dfe_preset_transfer *out);
size_t dfe_preset_chunk_build(const dfe_preset_chunk *in, uint8_t *out, size_t cap);
int dfe_preset_chunk_parse(const uint8_t *payload, size_t len, dfe_preset_chunk *out);
size_t dfe_preset_commit_build(const dfe_preset_commit *in, uint8_t *out, size_t cap);
int dfe_preset_commit_parse(const uint8_t *payload, size_t len, dfe_preset_commit *out);
size_t dfe_preset_get_build(const dfe_preset_get *in, uint8_t *out, size_t cap);
int dfe_preset_get_parse(const uint8_t *payload, size_t len, dfe_preset_get *out);
size_t dfe_preset_data_build(const dfe_preset_data *in, uint8_t *out, size_t cap);
int dfe_preset_data_parse(const uint8_t *payload, size_t len, dfe_preset_data *out);
size_t dfe_preset_apply_build(const dfe_preset_apply *in, uint8_t *out, size_t cap);
int dfe_preset_apply_parse(const uint8_t *payload, size_t len, dfe_preset_apply *out);
size_t dfe_preset_delete_build(const uint8_t *preset_id, uint8_t *out, size_t cap);
int dfe_preset_delete_parse(const uint8_t *payload, size_t len, const uint8_t **preset_id);

/* Same usage as the block list functions. */
size_t dfe_preset_list_begin(const dfe_preset_list_header *header, uint8_t *out, size_t cap);
int dfe_preset_list_add(const dfe_preset_entry *entry, uint8_t *out, size_t cap, size_t *pos);
void dfe_preset_list_set_left(uint8_t *out, uint16_t left);
int dfe_preset_list_parse(const uint8_t *payload, size_t len, dfe_preset_list_header *out);
int dfe_preset_list_next(const uint8_t *payload, size_t len, size_t *pos, dfe_preset_entry *out);

/* D-136: SB16 can capture the current DSP state to a writable preset.
   This is independent of host-upload BEGIN/CHUNK/COMMIT and changes none
   of their ACK semantics. The device must gate it on CAPS bit 24.
   request_id is a nonzero 16-byte idempotency key (not the preset_id).
   The codec parses wire format; ACL, factory ID protection, D-085 scheduling
   and durability are enforced by the device owner, not by this library. */
typedef struct {
    const uint8_t *preset_id;  /* 16 bytes */
    const uint8_t *request_id; /* 16 bytes, not all zero */
    dfe_str name;              /* 0..31 bytes; empty keeps existing name */
    uint8_t has_expected_revision;
    uint32_t expected_revision;
    uint8_t has_save_mode; /* send only to a device with CAPS bit 27 */
    uint8_t save_mode;     /* DFE_PRESET_SAVE_*; 0 when absent */
} dfe_preset_save_current;

/* SAVE_MODE: when the device writes. 0 waits for a pause; 1 fades the sound
   out, writes, verifies and fades it back in. */
#define DFE_TAG_PRESET_SAVE_MODE 0x44u
#define DFE_PRESET_SAVE_IN_PAUSE 0u
#define DFE_PRESET_SAVE_NOW 1u

size_t dfe_preset_save_current_build(const dfe_preset_save_current *in,
                                     uint8_t *out, size_t cap);
int dfe_preset_save_current_parse(const uint8_t *payload, size_t len,
                                  dfe_preset_save_current *out);

/* EVENT code 0x4B. Terminal SAVED confirms the NVS transaction.
   QUEUED/WAIT_SAFE only confirm progress, not durable storage. */
#define DFE_PRESET_STORE_OP_SNAPSHOT 1u
#define DFE_PRESET_STORE_OP_SELECTION 2u
#define DFE_PRESET_STORE_OP_RENAME 3u /* CAPS bit 26; the rc4 codec rejects 3 and 4 */
#define DFE_PRESET_STORE_OP_DELETE 4u
#define DFE_PRESET_STORE_QUEUED 1u
#define DFE_PRESET_STORE_WAIT_SAFE 2u
#define DFE_PRESET_STORE_SAVED 3u
#define DFE_PRESET_STORE_FAILED 4u

typedef struct {
    const uint8_t *preset_id;  /* 16 bytes */
    const uint8_t *request_id; /* 16 bytes */
    uint8_t operation;         /* 1..4 */
    uint8_t phase;             /* 1..4 */
    uint8_t result;            /* ACK result: 0 while queued/waiting */
} dfe_preset_store_status;

size_t dfe_preset_store_status_build(const dfe_preset_store_status *in,
                                     uint8_t *out, size_t cap);
int dfe_preset_store_status_parse(const uint8_t *payload, size_t len,
                                  dfe_preset_store_status *out);

/* Common extension request: u8 section | u8 action | data. A device answers
   UNSUPPORTED to a section or action it does not know, so read this header
   first and only then parse the data (failure: BAD_ARG). */
#define DFE_MSG_EXTENSION 0x5Fu
#define DFE_MSG_EXTENSION_DATA 0xCEu /* section, action, format, data */
#define DFE_EXT_SECTION_CALIBRATION 1u /* reserved, D-182 */
#define DFE_EXT_SECTION_PRESETS 2u     /* CAPS bit 26 */
#define DFE_EXT_HEADER_SIZE 2u

typedef struct {
    uint8_t section;
    uint8_t action;
    const uint8_t *data;
    size_t data_len;
} dfe_extension;

int dfe_extension_parse(const uint8_t *payload, size_t len, dfe_extension *out);

/* Section 2. The result arrives as EVENT 0x4B with operation 3 or 4. */
#define DFE_PRESET_MANAGE_RENAME 1u
#define DFE_PRESET_MANAGE_DELETE 2u

typedef struct {
    uint8_t action;            /* DFE_PRESET_MANAGE_* */
    const uint8_t *preset_id;  /* 16 bytes */
    const uint8_t *request_id; /* 16 bytes, not all zero */
    dfe_str name;              /* RENAME: 1..31 bytes; DELETE: empty.
                                  UTF-8 and control bytes are checked by the device */
    uint8_t has_save_mode;     /* send only to a device with CAPS bit 27 */
    uint8_t save_mode;         /* DFE_PRESET_SAVE_*; 0 when absent */
} dfe_preset_manage;

/* Whole 0x5F payload, header included. */
size_t dfe_preset_manage_build(const dfe_preset_manage *in, uint8_t *out, size_t cap);
int dfe_preset_manage_parse(const uint8_t *payload, size_t len, dfe_preset_manage *out);

/* PRESET_LIST optional TLV tail (after exactly 'count' entries). Fixed
   wire sizes below are for three user slots, the D-136 SB16 profile.
   Existing list header and records remain backwards compatible.
   A device supporting a different number of writable slots must define
   its own profile before advertising the D-136 extension. */
#define DFE_PRESET_D136_SLOTS_BYTES 55u
#define DFE_PRESET_D136_ACTIVE_BYTES 59u
#define DFE_PRESET_D136_JOB_BYTES 35u
#define DFE_PRESET_D136_COMMITTED_BYTES 64u
typedef struct {
    uint8_t user_slots[DFE_PRESET_D136_SLOTS_BYTES];
    uint8_t active_state[DFE_PRESET_D136_ACTIVE_BYTES];
    uint8_t last_job[DFE_PRESET_D136_JOB_BYTES];
    uint8_t last_committed[DFE_PRESET_D136_COMMITTED_BYTES];
} dfe_preset_d136_tail;

/* Parse strict D-136 fields after the list records; unknown TLVs are
   skipped per protocol §31. Valid only on the first list page. */
int dfe_preset_d136_tail_parse(const uint8_t *payload, size_t len,
                               dfe_preset_d136_tail *out);
/* Appends four TLVs at *pos without disturbing the pre-existing entries. */
int dfe_preset_d136_tail_add(const dfe_preset_d136_tail *in,
                             uint8_t *payload, size_t cap, size_t *pos);

/* ---- preset content (not a message: the bytes sent in chunks) ---- */

#define DFE_PRESET_BLOCK 1u
#define DFE_PRESET_PARAM 2u
#define DFE_PRESET_AUTO 3u
#define DFE_PRESET_COORD 4u

typedef struct {
    uint8_t type;
    dfe_str name;  /* BLOCK: slot name 1..31; PARAM, AUTO: full id 1..63 */
    uint8_t on;    /* BLOCK: enabled; COORD: switch */
    float value;   /* PARAM */
} dfe_preset_record;

/* Append one record of a known type at *pos. */
int dfe_preset_record_add(const dfe_preset_record *record, uint8_t *out, size_t cap, size_t *pos);
/* 1: a known record (unknown types are skipped), 0: end, -1: damaged. */
int dfe_preset_record_next(const uint8_t *content, size_t len, size_t *pos, dfe_preset_record *out);
/* 1 when the whole content is well formed. */
int dfe_preset_content_check(const uint8_t *content, size_t len);

/* The common (zlib) CRC32. Start with 0 and pass the result back to continue. */
uint32_t dfe_crc32(uint32_t crc, const void *data, size_t len);

/* ------------------------------------------------ diagnostics, scope */

#define DFE_MSG_GET_SCOPE 0x58u
#define DFE_MSG_GET_DIAGNOSTICS 0x59u /* no payload */
#define DFE_MSG_SCOPE 0xC7u
#define DFE_MSG_DIAGNOSTICS 0xD4u

#define DFE_SCOPE_CHANNEL_PAIR 3u
#define DFE_CAP_SCOPE_PAIR (1u << 25)
#define DFE_CAP_SPECTRUM_BANDS (1u << 30) /* kind 2, channel 2, 64 points only */
#define DFE_CAP_EXT_SECTIONS (1u << 31) /* 0x5F section 0 lists the sections */

#define DFE_DIAG_COUNT 14u
#define DFE_DIAG_SIZE (DFE_DIAG_COUNT * 4u)
#define DFE_DIAG_NO_DATA 0xFFFFFFFFu
#define DFE_SCOPE_HEADER_SIZE 18u
#define DFE_SCOPE_POINTS_MAX 1024u

typedef struct {
    uint32_t uptime_s;
    uint32_t rx_frames_ok;
    uint32_t crc_errors;
    uint32_t length_errors;
    uint32_t overlong_errors;
    uint32_t escape_errors;
    uint32_t tx_dropped;
    uint32_t rx_overflows;
    uint32_t tx_overflows;
    uint32_t audio_overload_count;
    uint32_t free_heap_bytes;
    uint32_t min_free_heap_bytes;
    uint32_t last_process_us;
    uint32_t peak_process_us;
} dfe_diagnostics;

typedef struct {
    uint8_t kind;    /* 1 waveform, 2 spectrum */
    uint8_t channel; /* 0 left, 1 right, 2 sum */
    uint16_t points; /* 1..1024 */
} dfe_scope_request;

typedef struct {
    uint16_t capture_id;
    uint8_t kind;
    uint8_t channel;
    uint8_t encoding; /* 1 i16 samples, 2 i16 in 0.01 dB */
    uint8_t flags;    /* bit 0: last part */
    uint32_t rate_hz;
    uint16_t total_points;
    uint16_t first_point;
    uint16_t point_count;
    uint16_t data_len;
    const uint8_t *data;
} dfe_scope;

size_t dfe_diagnostics_build(const dfe_diagnostics *in, uint8_t *out, size_t cap);
int dfe_diagnostics_parse(const uint8_t *payload, size_t len, dfe_diagnostics *out);
size_t dfe_scope_request_build(const dfe_scope_request *in, uint8_t *out, size_t cap);
int dfe_scope_request_parse(const uint8_t *payload, size_t len, dfe_scope_request *out);
size_t dfe_scope_build(const dfe_scope *in, uint8_t *out, size_t cap);
int dfe_scope_parse(const uint8_t *payload, size_t len, dfe_scope *out);
/* Point `i` of a part with encoding 1 or 2 accepted by dfe_scope_parse(). */
int16_t dfe_scope_point(const dfe_scope *scope, unsigned i);

/* ------------------------------------------------------------- jRadio */

#define DFE_MSG_JR_SET_VOLUME 0x08u
#define DFE_MSG_JR_I2S_FORMAT 0x09u
#define DFE_MSG_JR_VOLUME 0x85u
#define DFE_MSG_JR_LEVEL 0x8Du
#define DFE_JR_VOLUME_MAX 127u

typedef struct {
    uint32_t rate_hz;
    uint8_t bits;
    uint8_t channels;
} dfe_jr_i2s_format;

typedef struct {
    uint16_t rms_l, rms_r; /* 0..32768 */
} dfe_jr_level;

/* One byte 0..127 in both directions. The request is exact (module side),
   the event may be longer (host side). */
size_t dfe_jr_volume_build(uint8_t volume, uint8_t *out, size_t cap);
int dfe_jr_set_volume_parse(const uint8_t *payload, size_t len, uint8_t *volume);
int dfe_jr_volume_parse(const uint8_t *payload, size_t len, uint8_t *volume);
size_t dfe_jr_i2s_format_build(const dfe_jr_i2s_format *in, uint8_t *out, size_t cap);
int dfe_jr_i2s_format_parse(const uint8_t *payload, size_t len, dfe_jr_i2s_format *out);
size_t dfe_jr_level_build(const dfe_jr_level *in, uint8_t *out, size_t cap);
int dfe_jr_level_parse(const uint8_t *payload, size_t len, dfe_jr_level *out);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* DFE_PROTO_V1_H */
