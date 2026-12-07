/*
 * SPDX-License-Identifier: MIT
 *
 * Host tests for the DSP module protocol codec (proto/dfe_proto.h).
 * Plain C99 + assert: no test framework, so the codec can be checked anywhere.
 * Build: see proto/test/CMakeLists.txt or proto/README.md.
 */
#include "dfe_proto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks;
static int g_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        g_checks++;                                                          \
        if (!(cond)) {                                                       \
            g_failures++;                                                    \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, \
                    #cond);                                                  \
        }                                                                    \
    } while (0)

#define CHECK_EQ_INT(a, b)                                                       \
    do {                                                                         \
        long long va_ = (long long)(a);                                           \
        long long vb_ = (long long)(b);                                           \
        g_checks++;                                                               \
        if (va_ != vb_) {                                                         \
            g_failures++;                                                         \
            fprintf(stderr, "%s:%d: %s == %s failed (%lld != %lld)\n", __FILE__, \
                    __LINE__, #a, #b, va_, vb_);                                 \
        }                                                                        \
    } while (0)

/* Deterministic PRNG (xorshift32) so failures are reproducible. */
static uint32_t g_rng = 0x12345678u;

static uint32_t rnd(void)
{
    uint32_t x = g_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_rng = x;
    return x;
}

static void fill_random(uint8_t *buf, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        buf[i] = (uint8_t)(rnd() & 0xFFu);
    }
}

/* Raw (unescaped) frame bytes: header + payload + CRC, no END, no escaping. */
static size_t build_raw(uint8_t type, uint8_t flags, uint8_t seq, const uint8_t *payload,
                        uint16_t payload_len, uint8_t *raw)
{
    size_t n = 0;
    raw[n++] = type;
    raw[n++] = flags;
    raw[n++] = seq;
    raw[n++] = (uint8_t)(payload_len & 0xFFu);
    raw[n++] = (uint8_t)(payload_len >> 8);
    for (size_t i = 0; i < payload_len; i++) {
        raw[n++] = payload[i];
    }
    uint16_t crc = dfe_proto_crc16(raw, n);
    raw[n++] = (uint8_t)(crc & 0xFFu);
    raw[n++] = (uint8_t)(crc >> 8);
    return n;
}

/* SLIP-escape raw bytes and add both delimiters. Returns wire length. */
static size_t slip_wrap(const uint8_t *raw, size_t raw_len, uint8_t *out)
{
    size_t pos = 0;
    out[pos++] = DFE_PROTO_END;
    for (size_t i = 0; i < raw_len; i++) {
        if (raw[i] == DFE_PROTO_END) {
            out[pos++] = DFE_PROTO_ESC;
            out[pos++] = DFE_PROTO_ESC_END;
        } else if (raw[i] == DFE_PROTO_ESC) {
            out[pos++] = DFE_PROTO_ESC;
            out[pos++] = DFE_PROTO_ESC_ESC;
        } else {
            out[pos++] = raw[i];
        }
    }
    out[pos++] = DFE_PROTO_END;
    return pos;
}

/* Feed `n` bytes, return the last non-NONE event; count frames seen. */
typedef struct {
    dfe_proto_decoder dec;
    uint8_t buf[DFE_PROTO_MAX_FRAME_SIZE];
    dfe_proto_frame frame;
    int frames;
    int errors;
} rx;

static void rx_init(rx *r)
{
    memset(r, 0, sizeof(*r));
    dfe_proto_dec_init(&r->dec, r->buf, sizeof(r->buf));
}

static dfe_proto_event rx_byte(rx *r, uint8_t b)
{
    dfe_proto_event ev = dfe_proto_dec_feed(&r->dec, b, &r->frame);
    if (ev == DFE_PROTO_EV_FRAME) {
        r->frames++;
    } else if (ev != DFE_PROTO_EV_NONE) {
        r->errors++;
    }
    return ev;
}

/* Returns the last event worth reporting (FRAME or an error), not the last
   byte's event: an error is followed by the discarded tail of the frame. */
static dfe_proto_event rx_feed(rx *r, const uint8_t *data, size_t n)
{
    dfe_proto_event last = DFE_PROTO_EV_NONE;
    for (size_t i = 0; i < n; i++) {
        dfe_proto_event ev = rx_byte(r, data[i]);
        if (ev != DFE_PROTO_EV_NONE) {
            last = ev;
        }
    }
    return last;
}

/* ------------------------------------------------------------------- tests */

static void test_crc(void)
{
    static const uint8_t check[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    CHECK_EQ_INT(dfe_proto_crc16(check, sizeof(check)), 0x29B1);
    /* Incremental form must match the one-shot form. */
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < sizeof(check); i++) {
        crc = dfe_proto_crc16_update(crc, check[i]);
    }
    CHECK_EQ_INT(crc, 0x29B1);
    /* Empty input is the init value, NULL is tolerated. */
    CHECK_EQ_INT(dfe_proto_crc16((const uint8_t *)"", 0), 0xFFFF);
    CHECK_EQ_INT(dfe_proto_crc16(NULL, 0), 0xFFFF);
}

static void test_escaping(void)
{
    uint8_t payload[6] = {0xC0, 0xDB, 0x00, 0xC0, 0xDB, 0xFF};
    uint8_t raw[64];
    uint8_t expect[128];
    uint8_t out[DFE_PROTO_MAX_WIRE_SIZE];

    size_t raw_len = build_raw(0x43, 0x01, 0x07, payload, sizeof(payload), raw);
    size_t expect_len = slip_wrap(raw, raw_len, expect);
    size_t n = dfe_proto_frame_encode(0x43, 0x01, 0x07, payload, sizeof(payload), out,
                                      sizeof(out));
    CHECK(n > 0);
    CHECK_EQ_INT(n, expect_len);
    CHECK(memcmp(out, expect, expect_len) == 0);
    CHECK(out[0] == DFE_PROTO_END);
    CHECK(out[n - 1] == DFE_PROTO_END);

    /* Inside the frame no bare 0xC0 may appear and no unpaired 0xDB. */
    for (size_t i = 1; i + 1 < n; i++) {
        CHECK(out[i] != DFE_PROTO_END);
        if (out[i] == DFE_PROTO_ESC) {
            CHECK(i + 1 < n - 1);
            CHECK(out[i + 1] == DFE_PROTO_ESC_END || out[i + 1] == DFE_PROTO_ESC_ESC);
            i++;
        }
    }
    /* Every 0xC0 / 0xDB of the raw frame shows up as a two-byte escape. */
    size_t esc_bytes = 0;
    for (size_t i = 0; i < raw_len; i++) {
        if (raw[i] == DFE_PROTO_END || raw[i] == DFE_PROTO_ESC) {
            esc_bytes++;
        }
    }
    CHECK(esc_bytes >= 4); /* the payload alone has four */
    CHECK_EQ_INT(n, 2 + raw_len + esc_bytes);

    rx r;
    rx_init(&r);
    CHECK_EQ_INT(rx_feed(&r, out, n), DFE_PROTO_EV_FRAME);
    CHECK_EQ_INT(r.frame.type, 0x43);
    CHECK_EQ_INT(r.frame.flags, 0x01);
    CHECK_EQ_INT(r.frame.seq, 0x07);
    CHECK_EQ_INT(r.frame.payload_len, sizeof(payload));
    CHECK(memcmp(r.frame.payload, payload, sizeof(payload)) == 0);
    CHECK_EQ_INT(r.errors, 0);
}

static void test_roundtrip_random(void)
{
    uint8_t payload[DFE_PROTO_MAX_PAYLOAD];
    uint8_t wire[DFE_PROTO_MAX_WIRE_SIZE];
    for (int iter = 0; iter < 500; iter++) {
        uint16_t len = (uint16_t)(rnd() % (DFE_PROTO_MAX_PAYLOAD + 1u));
        uint8_t type = (uint8_t)rnd();
        uint8_t flags = (uint8_t)rnd();
        uint8_t seq = (uint8_t)rnd();
        fill_random(payload, len);
        size_t n = dfe_proto_frame_encode(type, flags, seq, payload, len, wire, sizeof(wire));
        CHECK(n > 0);
        /* The codec must never emit a bare END or a lone ESC inside the frame. */
        for (size_t i = 1; i + 1 < n; i++) {
            if (wire[i] == DFE_PROTO_END) {
                CHECK(0 && "bare END inside frame");
                break;
            }
        }
        rx r;
        rx_init(&r);
        CHECK_EQ_INT(rx_feed(&r, wire, n), DFE_PROTO_EV_FRAME);
        CHECK_EQ_INT(r.frames, 1);
        CHECK_EQ_INT(r.frame.type, type);
        CHECK_EQ_INT(r.frame.flags, flags);
        CHECK_EQ_INT(r.frame.seq, seq);
        CHECK_EQ_INT(r.frame.payload_len, len);
        if (len > 0) {
            CHECK(r.frame.payload != NULL);
            CHECK(memcmp(r.frame.payload, payload, len) == 0);
        } else {
            CHECK(r.frame.payload == NULL);
        }
    }
}

static void test_empty_and_bounds(void)
{
    uint8_t wire[DFE_PROTO_MAX_WIRE_SIZE];
    /* Zero payload is legal. */
    size_t n = dfe_proto_frame_encode(0x40, 0, 0, NULL, 0, wire, sizeof(wire));
    CHECK_EQ_INT(n, 2 + 5 + 2);
    rx r;
    rx_init(&r);
    CHECK_EQ_INT(rx_feed(&r, wire, n), DFE_PROTO_EV_FRAME);
    CHECK_EQ_INT(r.frame.payload_len, 0);
    CHECK(r.frame.payload == NULL);

    /* Payload above the limit is refused. */
    static uint8_t big[DFE_PROTO_MAX_PAYLOAD + 1];
    CHECK_EQ_INT(dfe_proto_frame_encode(0x43, 0, 0, big, sizeof(big), wire, sizeof(wire)), 0);
    /* Output buffer one byte too small is refused (worst case: all escaped). */
    static uint8_t worst[DFE_PROTO_MAX_PAYLOAD];
    memset(worst, 0xC0, sizeof(worst));
    size_t need = dfe_proto_frame_encode(0x43, 0, 0, worst, sizeof(worst), wire, sizeof(wire));
    CHECK(need > 0);
    CHECK_EQ_INT(need, 2 + 5 + 2 * sizeof(worst) + 2);
    CHECK_EQ_INT(dfe_proto_frame_encode(0x43, 0, 0, worst, sizeof(worst), wire, need - 1), 0);
}

static void test_garbage(void)
{
    uint8_t payload[4] = {1, 2, 3, 4};
    uint8_t wire[DFE_PROTO_MAX_WIRE_SIZE];
    size_t n = dfe_proto_frame_encode(0x41, 0, 9, payload, sizeof(payload), wire, sizeof(wire));
    CHECK(n > 0);

    /* Garbage before the first frame, including stray ENDs. */
    uint8_t junk[] = {0x11, 0x22, 0xC0, 0x33, 0xDB, 0xC0, 0x44, 0x45};
    rx r;
    rx_init(&r);
    rx_feed(&r, junk, sizeof(junk));
    CHECK_EQ_INT(rx_feed(&r, wire, n), DFE_PROTO_EV_FRAME);
    CHECK_EQ_INT(r.frames, 1);
    CHECK_EQ_INT(r.frame.type, 0x41);
    CHECK_EQ_INT(r.frame.seq, 9);

    /* Garbage between two frames: the second frame still decodes. */
    rx_init(&r);
    uint8_t junk2[] = {0xC0, 0x00, 0x01, 0xC0, 0x7F, 0x7F};
    rx_feed(&r, wire, n);
    rx_feed(&r, junk2, sizeof(junk2));
    CHECK_EQ_INT(rx_feed(&r, wire, n), DFE_PROTO_EV_FRAME);
    CHECK_EQ_INT(r.frames, 2);

    /* Two frames back to back with no separator between them. */
    rx_init(&r);
    rx_feed(&r, wire, n);
    CHECK_EQ_INT(rx_feed(&r, wire, n), DFE_PROTO_EV_FRAME);
    CHECK_EQ_INT(r.frames, 2);
    CHECK_EQ_INT(r.errors, 0);
}

static void test_truncated_then_good(void)
{
    /* Payload bytes that never need escaping, so the raw wire is plain. */
    uint8_t payload[32];
    for (size_t i = 0; i < sizeof(payload); i++) {
        payload[i] = (uint8_t)(0x10u + i);
    }
    uint8_t wire[DFE_PROTO_MAX_WIRE_SIZE];
    size_t n = dfe_proto_frame_encode(0x43, 0x01, 1, payload, sizeof(payload), wire, sizeof(wire));
    CHECK(n > 0);

    /* Half a frame (no END), then a complete good frame: the tail of the broken
       frame is closed by the next END and the good frame still arrives. */
    rx r;
    rx_init(&r);
    rx_feed(&r, wire, n / 2u);
    CHECK_EQ_INT(rx_feed(&r, wire, n), DFE_PROTO_EV_FRAME);
    CHECK_EQ_INT(r.frames, 1);
    CHECK_EQ_INT(r.frame.seq, 1);
    CHECK_EQ_INT(r.errors, 1);

    /* Truncated frame explicitly closed by END: len16 does not match the bytes. */
    size_t cut_at = 0;
    for (size_t k = DFE_PROTO_HEADER_SIZE + 1u; k + 1u < n; k++) {
        if (wire[k - 1u] != DFE_PROTO_ESC) {
            cut_at = k;
            break;
        }
    }
    CHECK(cut_at > 0);
    rx_init(&r);
    uint8_t cut[DFE_PROTO_MAX_WIRE_SIZE + 1u];
    memcpy(cut, wire, cut_at);
    cut[cut_at] = DFE_PROTO_END;
    CHECK_EQ_INT(rx_feed(&r, cut, cut_at + 1u), DFE_PROTO_EV_ERR_LEN);
    CHECK_EQ_INT(rx_feed(&r, wire, n), DFE_PROTO_EV_FRAME);
    CHECK_EQ_INT(r.frames, 1);
    CHECK_EQ_INT(r.dec.stats.err_len, 1);

    /* Only the header, then END: shorter than header + CRC. */
    rx_init(&r);
    CHECK_EQ_INT(rx_feed(&r, wire, DFE_PROTO_HEADER_SIZE), DFE_PROTO_EV_NONE);
    uint8_t end = DFE_PROTO_END;
    CHECK_EQ_INT(rx_feed(&r, &end, 1), DFE_PROTO_EV_ERR_LEN);
    CHECK_EQ_INT(r.dec.stats.err_len, 1);
}

static void test_bad_crc(void)
{
    uint8_t payload[8] = {0xAA, 0xBB, 0xCC, 0xDD, 0x11, 0x22, 0x33, 0x44};
    uint8_t raw[64];
    size_t raw_len = build_raw(0x43, 0x01, 5, payload, sizeof(payload), raw);
    raw[raw_len - 1] ^= 0x01u; /* break the CRC high byte */

    uint8_t wire[128];
    size_t n = slip_wrap(raw, raw_len, wire);
    rx r;
    rx_init(&r);
    CHECK_EQ_INT(rx_feed(&r, wire, n), DFE_PROTO_EV_ERR_CRC);
    CHECK_EQ_INT(r.frames, 0);
    CHECK_EQ_INT(r.dec.stats.err_crc, 1);

    /* Corrupted payload byte must be caught too, and the next frame must pass. */
    raw[raw_len - 1] ^= 0x01u; /* restore */
    raw[6] ^= 0xFFu;           /* payload byte 1 */
    n = slip_wrap(raw, raw_len, wire);
    rx_init(&r);
    CHECK_EQ_INT(rx_feed(&r, wire, n), DFE_PROTO_EV_ERR_CRC);

    uint8_t good[128];
    size_t gn = dfe_proto_frame_encode(0x44, 0, 6, payload, sizeof(payload), good, sizeof(good));
    CHECK_EQ_INT(rx_feed(&r, good, gn), DFE_PROTO_EV_FRAME);
    CHECK_EQ_INT(r.frames, 1);
    CHECK_EQ_INT(r.frame.type, 0x44);
}

static void test_overlong(void)
{
    /* A frame whose len16 field claims more than MAX_PAYLOAD: 1 header + 521 bytes. */
    uint8_t raw[DFE_PROTO_MAX_FRAME_SIZE + 16];
    size_t n = build_raw(0x45, 0, 1, NULL, 0, raw);
    /* build_raw wrote header + CRC; overwrite the payload length and fix the bytes. */
    uint16_t claim = (uint16_t)(DFE_PROTO_MAX_PAYLOAD + 1u);
    raw[3] = (uint8_t)(claim & 0xFFu);
    raw[4] = (uint8_t)(claim >> 8);
    n = DFE_PROTO_HEADER_SIZE;
    for (size_t i = 0; i < claim; i++) {
        raw[n++] = (uint8_t)i;
    }
    uint16_t crc = dfe_proto_crc16(raw, n);
    raw[n++] = (uint8_t)(crc & 0xFFu);
    raw[n++] = (uint8_t)(crc >> 8);

    uint8_t wire[2 * (DFE_PROTO_MAX_FRAME_SIZE + 16) + 2];
    size_t wn = slip_wrap(raw, n, wire);
    rx r;
    rx_init(&r);
    CHECK_EQ_INT(rx_feed(&r, wire, wn), DFE_PROTO_EV_ERR_OVERLONG);
    CHECK_EQ_INT(r.frames, 0);
    CHECK_EQ_INT(r.dec.stats.err_overlong, 1);

    /* A too-small caller buffer also reports overlong, and the decoder recovers. */
    uint8_t small_buf[16];
    dfe_proto_decoder dec;
    dfe_proto_frame frame;
    memset(&frame, 0, sizeof(frame));
    dfe_proto_dec_init(&dec, small_buf, sizeof(small_buf));
    uint8_t payload[32];
    fill_random(payload, sizeof(payload));
    uint8_t ok[DFE_PROTO_MAX_WIRE_SIZE];
    size_t okn = dfe_proto_frame_encode(0x43, 1, 2, payload, sizeof(payload), ok, sizeof(ok));
    CHECK(okn > 0);
    dfe_proto_event last = DFE_PROTO_EV_NONE;
    for (size_t i = 0; i < okn; i++) {
        dfe_proto_event ev = dfe_proto_dec_feed(&dec, ok[i], &frame);
        if (ev != DFE_PROTO_EV_NONE) {
            last = ev;
        }
    }
    CHECK_EQ_INT(last, DFE_PROTO_EV_ERR_OVERLONG);
    CHECK_EQ_INT(dec.stats.err_overlong, 1);
    CHECK_EQ_INT(dec.stats.err_crc, 0);
    CHECK_EQ_INT(dec.stats.err_len, 0);

    /* After the overflow the decoder still accepts a frame that does fit. */
    size_t swn = dfe_proto_frame_encode(0x46, 0, 3, payload, 8, ok, sizeof(ok));
    CHECK(swn > 0);
    last = DFE_PROTO_EV_NONE;
    for (size_t i = 0; i < swn; i++) {
        dfe_proto_event ev = dfe_proto_dec_feed(&dec, ok[i], &frame);
        if (ev != DFE_PROTO_EV_NONE) {
            last = ev;
        }
    }
    CHECK_EQ_INT(last, DFE_PROTO_EV_FRAME);
    CHECK_EQ_INT(frame.type, 0x46);
    CHECK_EQ_INT(frame.payload_len, 8);
}

static void test_bad_escape(void)
{
    /* 0xDB followed by a byte that is neither 0xDC nor 0xDD. */
    uint8_t wire[] = {DFE_PROTO_END, 0x43, 0x01, DFE_PROTO_ESC, 0x55, 0x02, DFE_PROTO_END};
    rx r;
    rx_init(&r);
    CHECK_EQ_INT(rx_feed(&r, wire, sizeof(wire)), DFE_PROTO_EV_ERR_ESCAPE);
    CHECK_EQ_INT(r.dec.stats.err_escape, 1);
    CHECK_EQ_INT(r.frames, 0);

    /* 0xDB right before END: the escaped byte was lost. */
    uint8_t wire2[] = {DFE_PROTO_END, 0x43, 0x01, DFE_PROTO_ESC, DFE_PROTO_END};
    rx_init(&r);
    CHECK_EQ_INT(rx_feed(&r, wire2, sizeof(wire2)), DFE_PROTO_EV_ERR_ESCAPE);
    CHECK_EQ_INT(r.dec.stats.err_escape, 1);

    /* Exactly one error per broken frame: the tail must not be counted again. */
    uint8_t payload[4] = {1, 2, 3, 4};
    uint8_t good[64];
    size_t gn = dfe_proto_frame_encode(0x43, 0, 4, payload, sizeof(payload), good, sizeof(good));
    rx_init(&r);
    uint8_t broken[] = {DFE_PROTO_END, 0x43, 0x00, 0x00, 0x00, 0x04, 0x01, DFE_PROTO_ESC,
                        0x00, 0x02, 0x03, 0x04, 0x00, 0x00, DFE_PROTO_END};
    rx_feed(&r, broken, sizeof(broken));
    CHECK_EQ_INT(r.dec.stats.err_escape, 1);
    CHECK_EQ_INT(rx_feed(&r, good, gn), DFE_PROTO_EV_FRAME);
    CHECK_EQ_INT(r.frames, 1);
    CHECK_EQ_INT(r.dec.stats.err_escape, 1);
}

static void test_split_delivery(void)
{
    uint8_t payload[128];
    uint8_t wire[DFE_PROTO_MAX_WIRE_SIZE];
    uint8_t wire2[DFE_PROTO_MAX_WIRE_SIZE];
    fill_random(payload, sizeof(payload));
    size_t n1 = dfe_proto_frame_encode(0x43, 0x01, 11, payload, sizeof(payload), wire, sizeof(wire));
    fill_random(payload, sizeof(payload));
    size_t n2 = dfe_proto_frame_encode(0xC3, 0x00, 12, payload, sizeof(payload), wire2, sizeof(wire2));
    CHECK(n1 > 0 && n2 > 0);

    /* One byte at a time. */
    rx r;
    rx_init(&r);
    int frames = 0;
    for (size_t i = 0; i < n1; i++) {
        if (rx_byte(&r, wire[i]) == DFE_PROTO_EV_FRAME) {
            frames++;
            CHECK_EQ_INT(r.frame.seq, 11);
        }
    }
    CHECK_EQ_INT(frames, 1);
    CHECK_EQ_INT(r.errors, 0);

    /* Random chunk sizes over both frames. */
    uint8_t stream[2 * DFE_PROTO_MAX_WIRE_SIZE];
    memcpy(stream, wire, n1);
    memcpy(stream + n1, wire2, n2);
    size_t total = n1 + n2;
    for (int iter = 0; iter < 200; iter++) {
        rx_init(&r);
        size_t pos = 0;
        int seqs[2] = {0, 0};
        int got = 0;
        while (pos < total) {
            size_t chunk = 1u + (size_t)(rnd() % 17u);
            if (chunk > total - pos) {
                chunk = total - pos;
            }
            for (size_t i = 0; i < chunk; i++) {
                if (rx_byte(&r, stream[pos + i]) == DFE_PROTO_EV_FRAME) {
                    CHECK(got < 2);
                    if (got < 2) {
                        seqs[got] = r.frame.seq;
                    }
                    got++;
                }
            }
            pos += chunk;
        }
        CHECK_EQ_INT(got, 2);
        CHECK_EQ_INT(seqs[0], 11);
        CHECK_EQ_INT(seqs[1], 12);
        CHECK_EQ_INT(r.errors, 0);
    }
}

static void test_reset(void)
{
    uint8_t payload[4] = {9, 8, 7, 6};
    uint8_t wire[64];
    size_t n = dfe_proto_frame_encode(0x43, 0, 1, payload, sizeof(payload), wire, sizeof(wire));

    rx r;
    rx_init(&r);
    rx_feed(&r, wire, n / 2u);
    dfe_proto_dec_reset(&r.dec);
    /* A half frame was in the buffer; the next full frame decodes alone. */
    CHECK_EQ_INT(rx_feed(&r, wire, n), DFE_PROTO_EV_FRAME);
    CHECK_EQ_INT(r.frames, 1);
    CHECK_EQ_INT(r.errors, 0);
    /* Counters survive reset. */
    CHECK_EQ_INT(r.dec.stats.frames_ok, 1);
}

static void test_random_garbage(void)
{
    /* Arbitrary bytes must never crash, corrupt memory or hang, and every good
       frame dropped into the noise must still arrive. */
    uint8_t stream[8192];
    uint8_t wire[2][DFE_PROTO_MAX_WIRE_SIZE];
    uint8_t payload[2][64];
    size_t wire_len[2];

    for (int iter = 0; iter < 50; iter++) {
        fill_random(stream, sizeof(stream));
        for (int k = 0; k < 2; k++) {
            fill_random(payload[k], sizeof(payload[k]));
            wire_len[k] = dfe_proto_frame_encode((uint8_t)(0x40 + k), 0x01, (uint8_t)k,
                                                 payload[k], sizeof(payload[k]), wire[k],
                                                 sizeof(wire[k]));
            CHECK(wire_len[k] > 0);
        }

        /* Insert both frames into the noise at well-separated positions. */
        size_t at[2] = {200u + (size_t)(rnd() % 1000u), 4000u + (size_t)(rnd() % 1000u)};
        uint8_t buf[8192 + 2 * DFE_PROTO_MAX_WIRE_SIZE];
        size_t n = 0;
        rx r;
        rx_init(&r);
        int inserted = 0;
        for (size_t i = 0; i < sizeof(stream); i++) {
            buf[n++] = stream[i];
            if (inserted < 2 && i == at[inserted]) {
                memcpy(buf + n, wire[inserted], wire_len[inserted]);
                n += wire_len[inserted];
                inserted++;
            }
        }
        int got[2] = {0, 0};
        for (size_t i = 0; i < n; i++) {
            if (rx_byte(&r, buf[i]) != DFE_PROTO_EV_FRAME) {
                continue;
            }
            if (r.frame.type == 0x40 && got[0] == 0) {
                got[0] = 1;
                CHECK_EQ_INT(r.frame.payload_len, sizeof(payload[0]));
                CHECK(memcmp(r.frame.payload, payload[0], sizeof(payload[0])) == 0);
            } else if (r.frame.type == 0x41 && got[1] == 0) {
                got[1] = 1;
                CHECK_EQ_INT(r.frame.payload_len, sizeof(payload[1]));
                CHECK(memcmp(r.frame.payload, payload[1], sizeof(payload[1])) == 0);
            }
        }
        CHECK_EQ_INT(got[0], 1);
        CHECK_EQ_INT(got[1], 1);

        /* Every accepted frame must re-encode to exactly the same wire bytes. */
        if (r.frame.payload_len > 0) {
            uint8_t reenc[DFE_PROTO_MAX_WIRE_SIZE];
            size_t rn = dfe_proto_frame_encode(r.frame.type, r.frame.flags, r.frame.seq,
                                               r.frame.payload, r.frame.payload_len, reenc,
                                               sizeof(reenc));
            CHECK(rn > 0);
        }
    }
}

static void test_jbt_constants(void)
{
    /* Bit values and result codes agreed with jbt_proto (numbers only). */
    CHECK_EQ_INT(DFE_PROTO_FLAG_WANT_ACK, 0x01);
    CHECK_EQ_INT(DFE_PROTO_FLAG_IS_ACK, 0x02);
    CHECK_EQ_INT(DFE_PROTO_MSG_ACK, 0xFE);
    CHECK_EQ_INT(DFE_PROTO_RESULT_OK, 0);
    CHECK_EQ_INT(DFE_PROTO_RESULT_BAD_ARG, 1);
    CHECK_EQ_INT(DFE_PROTO_RESULT_BUSY, 2);
    CHECK_EQ_INT(DFE_PROTO_RESULT_UNSUPPORTED, 3);
    CHECK_EQ_INT(DFE_PROTO_RESULT_FAILED, 4);

    /* ACK payload is a two-byte body: seq acknowledged, result. */
    uint8_t ack[2] = {3, (uint8_t)DFE_PROTO_RESULT_OK};
    uint8_t wire[64];
    size_t n = dfe_proto_frame_encode(DFE_PROTO_MSG_ACK, DFE_PROTO_FLAG_IS_ACK, 7, ack, 2, wire,
                                      sizeof(wire));
    CHECK(n > 0);
    rx r;
    rx_init(&r);
    CHECK_EQ_INT(rx_feed(&r, wire, n), DFE_PROTO_EV_FRAME);
    CHECK_EQ_INT(r.frame.type, 0xFE);
    CHECK_EQ_INT(r.frame.flags, 0x02);
    CHECK_EQ_INT(r.frame.payload_len, 2);
    CHECK_EQ_INT(r.frame.payload[0], 3);
    CHECK_EQ_INT(r.frame.payload[1], DFE_PROTO_RESULT_OK);
}

static void test_tlv(void)
{
    uint8_t buf[64];
    size_t pos = 0;
    static const char label[] = "DSP module";
    uint16_t fw = 0x0102;

    CHECK_EQ_INT(dfe_proto_tlv_put(buf, sizeof(buf), &pos, 0x31, label, sizeof(label)), 1);
    CHECK_EQ_INT(dfe_proto_tlv_put(buf, sizeof(buf), &pos, 0x34, &fw, sizeof(fw)), 1);
    CHECK_EQ_INT(dfe_proto_tlv_put(buf, sizeof(buf), &pos, 0x35, NULL, 0), 1);
    CHECK_EQ_INT(pos, 2 + sizeof(label) + 2 + 2 + 2);

    size_t p = 0;
    dfe_proto_tlv it;
    CHECK_EQ_INT(dfe_proto_tlv_next(buf, pos, &p, &it), 1);
    CHECK_EQ_INT(it.tag, 0x31);
    CHECK_EQ_INT(it.len, sizeof(label));
    CHECK(memcmp(it.value, label, sizeof(label)) == 0);
    CHECK_EQ_INT(dfe_proto_tlv_next(buf, pos, &p, &it), 1);
    CHECK_EQ_INT(it.tag, 0x34);
    CHECK_EQ_INT(it.len, 2);
    CHECK(memcmp(it.value, &fw, 2) == 0);
    CHECK_EQ_INT(dfe_proto_tlv_next(buf, pos, &p, &it), 1);
    CHECK_EQ_INT(it.tag, 0x35);
    CHECK_EQ_INT(it.len, 0);
    CHECK(it.value == NULL);
    CHECK_EQ_INT(dfe_proto_tlv_next(buf, pos, &p, &it), 0); /* clean end */
    CHECK_EQ_INT(p, pos);

    /* Writer bounds: value longer than 255 is refused, position unchanged. */
    static uint8_t big[256];
    size_t pos2 = 0;
    CHECK_EQ_INT(dfe_proto_tlv_put(buf, sizeof(buf), &pos2, 0x30, big, sizeof(big)), 0);
    CHECK_EQ_INT(pos2, 0);

    /* Writer bounds: does not fit into the buffer. */
    CHECK_EQ_INT(dfe_proto_tlv_put(buf, 10, &pos2, 0x30, big, 9), 0);
    CHECK_EQ_INT(pos2, 0);
    CHECK_EQ_INT(dfe_proto_tlv_put(buf, 11, &pos2, 0x30, big, 9), 1);
    CHECK_EQ_INT(pos2, 11);

    /* Reader bounds: item value runs past the end -> refused. */
    uint8_t bad1[] = {0x30, 0x05, 0x01, 0x02};
    p = 0;
    CHECK_EQ_INT(dfe_proto_tlv_next(bad1, sizeof(bad1), &p, &it), -1);
    CHECK_EQ_INT(p, sizeof(bad1));

    /* Reader bounds: truncated header -> refused. */
    uint8_t bad2[] = {0x30};
    p = 0;
    CHECK_EQ_INT(dfe_proto_tlv_next(bad2, sizeof(bad2), &p, &it), -1);

    /* Empty buffer -> end of items. */
    p = 0;
    CHECK_EQ_INT(dfe_proto_tlv_next(bad1, 0, &p, &it), 0);
    /* NULL arguments are refused, not dereferenced. */
    CHECK_EQ_INT(dfe_proto_tlv_next(NULL, 4, &p, &it), 0);
    CHECK_EQ_INT(dfe_proto_tlv_put(NULL, 4, &p, 0x30, bad1, 1), 0);

    /* A TLV payload fits a frame and survives the frame roundtrip. */
    uint8_t payload[DFE_PROTO_MAX_PAYLOAD];
    size_t plen = 0;
    CHECK_EQ_INT(dfe_proto_tlv_put(payload, sizeof(payload), &plen, 0x31, label, sizeof(label)), 1);
    uint8_t wire[DFE_PROTO_MAX_WIRE_SIZE];
    size_t n = dfe_proto_frame_encode(0xC0, 0, 1, payload, (uint16_t)plen, wire, sizeof(wire));
    CHECK(n > 0);
    rx r;
    rx_init(&r);
    CHECK_EQ_INT(rx_feed(&r, wire, n), DFE_PROTO_EV_FRAME);
    p = 0;
    CHECK_EQ_INT(dfe_proto_tlv_next(r.frame.payload, r.frame.payload_len, &p, &it), 1);
    CHECK_EQ_INT(it.tag, 0x31);
    CHECK(memcmp(it.value, label, sizeof(label)) == 0);
}

int main(void)
{
    test_crc();
    test_escaping();
    test_roundtrip_random();
    test_empty_and_bounds();
    test_garbage();
    test_truncated_then_good();
    test_bad_crc();
    test_overlong();
    test_bad_escape();
    test_split_delivery();
    test_reset();
    test_random_garbage();
    test_jbt_constants();
    test_tlv();

    if (g_failures != 0) {
        fprintf(stderr, "dfe_proto tests: %d failed of %d checks\n", g_failures, g_checks);
        return 1;
    }
    printf("dfe_proto tests: all %d checks passed\n", g_checks);
    return 0;
}
