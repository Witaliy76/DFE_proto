/* SPDX-License-Identifier: MIT
 * Run every golden vector through the C codec. */
#include <stdio.h>
#include <string.h>

#include "dfe_proto_v1.h"
#include "vectors_data.h"

static int failures;

#define CHECK(v, cond) do { if (!(cond)) { \
    printf("FAIL %s: %s (line %d)\n", (v)->name, #cond, __LINE__); failures++; } } while (0)

static void add_num(char *out, size_t cap, const char *key, unsigned long value)
{
    size_t n = strlen(out);
    snprintf(out + n, cap - n, "%s=%lu\n", key, value);
}

static void add_str(char *out, size_t cap, const char *key, dfe_str s)
{
    size_t n = strlen(out);
    if (s.len != 0u) {
        snprintf(out + n, cap - n, "%s=%.*s\n", key, (int)s.len, s.ptr);
    }
}

/* Parse, print the fields (keys sorted) and rebuild. Returns parse result. */
static int decode(const vector *v, const uint8_t *p, size_t len,
                  char *text, size_t cap, uint8_t *re, size_t *re_len)
{
    text[0] = '\0';
    if (strcmp(v->message, "PONG") == 0) {
        dfe_pong m;
        if (!dfe_pong_parse(p, len, &m)) return 0;
        add_num(text, cap, "fw_build", m.fw_build);
        add_num(text, cap, "fw_major", m.fw_major);
        add_num(text, cap, "fw_minor", m.fw_minor);
        add_num(text, cap, "protocol", m.protocol);
        *re_len = dfe_pong_build(&m, re, DFE_PROTO_MAX_PAYLOAD);
    } else if (strcmp(v->message, "PROTOCOL_INFO") == 0) {
        dfe_protocol_info m;
        if (!dfe_protocol_info_parse(p, len, &m)) return 0;
        add_num(text, cap, "feature_bits", m.feature_bits);
        add_num(text, cap, "major", m.major);
        add_num(text, cap, "max_inflight", m.max_inflight);
        add_num(text, cap, "max_payload", m.max_payload);
        add_num(text, cap, "min_compatible_minor", m.min_compatible_minor);
        add_num(text, cap, "minor", m.minor);
        add_num(text, cap, "patch", m.patch);
        add_num(text, cap, "session_id", m.session_id);
        add_num(text, cap, "state_revision", m.state_revision);
        add_num(text, cap, "transport_bits", m.transport_bits);
        *re_len = dfe_protocol_info_build(&m, re, DFE_PROTO_MAX_PAYLOAD);
    } else if (strcmp(v->message, "DEVICE_INFO") == 0) {
        dfe_device_info m;
        char id[2 * DFE_DEVICE_ID_SIZE + 1];
        dfe_str ids;
        if (!dfe_device_info_parse(p, len, &m)) return 0;
        for (unsigned i = 0; i < DFE_DEVICE_ID_SIZE; i++) {
            snprintf(id + 2 * i, 3, "%02x", m.device_id[i]);
        }
        ids.ptr = id;
        ids.len = 2 * DFE_DEVICE_ID_SIZE;
        add_num(text, cap, "active_sessions", m.active_sessions);
        add_num(text, cap, "boot_id", m.boot_id);
        add_num(text, cap, "device_class", m.device_class);
        add_str(text, cap, "device_id", ids);
        add_num(text, cap, "flags", m.flags);
        add_str(text, cap, "fw_version", m.fw_version);
        add_str(text, cap, "hw_version", m.hw_version);
        add_str(text, cap, "manufacturer", m.manufacturer);
        add_num(text, cap, "max_sessions", m.max_sessions);
        add_str(text, cap, "model", m.model);
        add_str(text, cap, "name", m.name);
        add_str(text, cap, "serial", m.serial);
        *re_len = dfe_device_info_build(&m, re, DFE_PROTO_MAX_PAYLOAD);
    } else { /* requests: no payload */
        *re_len = 0;
        return len == 0u;
    }
    return 1;
}

int main(void)
{
    const size_t count = sizeof(vectors) / sizeof(vectors[0]);

    for (size_t n = 0; n < count; n++) {
        const vector *v = &vectors[n];
        uint8_t wire[DFE_PROTO_MAX_WIRE_SIZE], buf[DFE_PROTO_MAX_FRAME_SIZE];
        uint8_t re[DFE_PROTO_MAX_PAYLOAD];
        dfe_proto_decoder dec;
        dfe_proto_frame frame;
        char text[1024];
        size_t re_len = 0, frames = 0, wire_len;

        wire_len = dfe_proto_frame_encode(v->type, v->flags, v->seq, v->payload,
                                          (uint16_t)v->payload_len, wire, sizeof(wire));
        CHECK(v, wire_len == v->frame_len && memcmp(wire, v->frame, wire_len) == 0);

        dfe_proto_dec_init(&dec, buf, sizeof(buf));
        for (size_t i = 0; i < v->frame_len; i++) {
            if (dfe_proto_dec_feed(&dec, v->frame[i], &frame) != DFE_PROTO_EV_FRAME) continue;
            frames++;
            CHECK(v, frame.type == v->type && frame.flags == v->flags && frame.seq == v->seq);
            CHECK(v, frame.payload_len == v->payload_len);
        }
        CHECK(v, frames == 1u);

        CHECK(v, decode(v, v->payload, v->payload_len, text, sizeof(text), re, &re_len) == v->valid);
        if (v->valid) {
            CHECK(v, strcmp(text, v->fields) == 0);
        }
        if (v->canonical) {
            CHECK(v, re_len == v->payload_len && memcmp(re, v->payload, re_len) == 0);
        }
    }

    /* Builders refuse small buffers and fields outside the specification. */
    {
        const vector *v = &vectors[0];
        uint8_t out[64];
        dfe_pong pong = { 3, 1, 0, 0 };
        dfe_protocol_info info;
        dfe_device_info dev;
        memset(&info, 0, sizeof(info));
        memset(&dev, 0, sizeof(dev));
        CHECK(v, dfe_pong_build(&pong, out, DFE_PONG_SIZE - 1u) == 0u);
        CHECK(v, dfe_protocol_info_build(&info, out, DFE_PROTOCOL_INFO_SIZE - 1u) == 0u);
        CHECK(v, dfe_device_info_build(&dev, out, sizeof(out)) == 0u); /* no name */
        dev.name.ptr = "n";
        dev.name.len = 1;
        dev.fw_version.ptr = "1";
        dev.fw_version.len = 1;
        CHECK(v, dfe_device_info_build(&dev, out, sizeof(out)) == 30u);
        CHECK(v, dfe_device_info_build(&dev, out, 29u) == 0u);
        dev.fw_version.ptr = "123456789012345678901234";
        dev.fw_version.len = 24;
        CHECK(v, dfe_device_info_build(&dev, out, sizeof(out)) == 0u);
    }

    printf("%zu vectors, %d failures\n", count, failures);
    return failures ? 1 : 0;
}
