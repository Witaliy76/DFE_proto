/* SPDX-License-Identifier: MIT
 * D-136 optional codec tests: save-current, store-status and list extension.
 * These are wire-only tests; SB16 NVS durability is a separate acceptance gate. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "dfe_proto_v1.h"

static const uint8_t user_id[16] = {
    0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x18,
    0x19,0x1a,0x1b,0x1c,0x1d,0x1e,0x1f,0x20
};
static const uint8_t request_id[16] = {
    0x21,0x22,0x23,0x24,0x25,0x26,0x27,0x28,
    0x29,0x2a,0x2b,0x2c,0x2d,0x2e,0x2f,0x30
};

static void test_save(void)
{
    uint8_t buf[DFE_PROTO_MAX_PAYLOAD];
    dfe_preset_save_current req = {0};
    dfe_preset_save_current decoded;
    size_t n;
    req.preset_id = user_id;
    req.request_id = request_id;
    req.name.ptr = "User 1";
    req.name.len = 6;
    n = dfe_preset_save_current_build(&req, buf, sizeof(buf));
    assert(n == 39u);
    assert(memcmp(buf, user_id, 16u) == 0);
    assert(memcmp(buf + 16, request_id, 16u) == 0);
    assert(buf[32] == 6u && memcmp(buf + 33, "User 1", 6u) == 0);
    assert(dfe_preset_save_current_parse(buf, n, &decoded));
    assert(decoded.name.len == 6u && !decoded.has_expected_revision);
    assert(memcmp(decoded.request_id, request_id, 16u) == 0);
    req.has_expected_revision = 1u;
    req.expected_revision = 0x1234ABCDu;
    n = dfe_preset_save_current_build(&req, buf, sizeof(buf));
    assert(n == 45u);
    assert(buf[39] == 0x3Eu && buf[40] == 4u);
    assert(dfe_preset_save_current_parse(buf, n, &decoded));
    assert(decoded.expected_revision == req.expected_revision);
    assert(!dfe_preset_save_current_parse(buf, n - 1u, &decoded));
    assert(!dfe_preset_save_current_parse(buf, n + 1u, &decoded));
    buf[16] = 0u; /* still nonzero request */
    assert(dfe_preset_save_current_parse(buf, n, &decoded));
    memset(buf + 16, 0, 16u);
    assert(!dfe_preset_save_current_parse(buf, n, &decoded));
}

static void test_event(void)
{
    uint8_t buf[DFE_PROTO_MAX_PAYLOAD];
    dfe_preset_store_status event = {0}, decoded;
    dfe_event legacy;
    size_t n;
    event.preset_id = user_id;
    event.request_id = request_id;
    event.operation = DFE_PRESET_STORE_OP_SNAPSHOT;
    event.phase = DFE_PRESET_STORE_SAVED;
    event.result = DFE_PROTO_RESULT_OK;
    n = dfe_preset_store_status_build(&event, buf, sizeof(buf));
    assert(n == 46u);
    assert(buf[0] == DFE_EVENT_PRESET_STORE_STATUS);
    assert(dfe_preset_store_status_parse(buf, n, &decoded));
    assert(decoded.phase == DFE_PRESET_STORE_SAVED && decoded.operation == 1u);
    assert(decoded.result == 0u);
    assert(dfe_event_parse(buf, n, &legacy)); /* legacy skips unknown TLVs */
    assert(legacy.code == DFE_EVENT_PRESET_STORE_STATUS);
    assert(legacy.preset_id != NULL);
    assert(!dfe_preset_store_status_parse(buf, n - 1u, &decoded));
    event.phase = DFE_PRESET_STORE_FAILED;
    event.result = DFE_PROTO_RESULT_FAILED;
    n = dfe_preset_store_status_build(&event, buf, sizeof(buf));
    assert(n == 46u && dfe_preset_store_status_parse(buf, n, &decoded));
    assert(decoded.phase == DFE_PRESET_STORE_FAILED && decoded.result == 4u);
    buf[n - 1u] = 0u; /* FAILED without error code is invalid */
    assert(!dfe_preset_store_status_parse(buf, n, &decoded));
}

static void test_list(void)
{
    uint8_t buf[DFE_PROTO_MAX_PAYLOAD] = {0};
    dfe_preset_list_header header = {0}, parsed;
    dfe_preset_entry entry;
    dfe_preset_d136_tail ext = {0}, got;
    size_t pos, n;
    header.first_index = 0u;
    header.left = 0u;
    header.max_presets = 6u;
    header.max_size = 2048u;
    n = dfe_preset_list_begin(&header, buf, sizeof(buf));
    assert(n == DFE_PRESET_LIST_HEADER_SIZE);
    entry.preset_id = user_id;
    entry.name.ptr = "User 1";
    entry.name.len = 6u;
    assert(dfe_preset_list_add(&entry, buf, sizeof(buf), &n));
    ext.user_slots[0] = 3u;
    ext.last_committed[0] = 3u;
    for (unsigned i = 0; i < 3u; i++) {
        ext.user_slots[1u + 18u * i] = (uint8_t)(i + 1u);
        ext.user_slots[18u + 18u * i] = (i == 0u ? 1u : 0u);
        ext.last_committed[1u + 21u * i] = (uint8_t)(i + 1u);
    }
    ext.active_state[0] = 2u;  /* user */
    ext.active_state[17] = 2u; /* durable user */
    ext.active_state[34] = 2u; /* restored user */
    pos = n;
    assert(dfe_preset_d136_tail_add(&ext, buf, sizeof(buf), &pos));
    assert(pos <= 520u);
    assert(dfe_preset_list_parse(buf, pos, &parsed)); /* old reader */
    assert(parsed.count == 1u && parsed.max_presets == 6u);
    assert(dfe_preset_d136_tail_parse(buf, pos, &got));
    assert(memcmp(&ext, &got, sizeof(ext)) == 0);
    assert(!dfe_preset_d136_tail_parse(buf, pos - 1u, &got));
    assert(!dfe_preset_d136_tail_add(&ext, buf, pos - 1u, &n));
    ext.user_slots[18] = 3u; /* populated must be 0 or 1 */
    assert(!dfe_preset_d136_tail_add(&ext, buf, sizeof(buf), &n));
}

int main(void)
{
    test_save();
    test_event();
    test_list();
    puts("D-136 codec tests passed");
    return 0;
}
