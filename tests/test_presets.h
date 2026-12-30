/* SPDX-License-Identifier: MIT
 * Part of test_vectors.c: module presets.
 * Returns -1 for a message it does not handle, else the parse result. */
static int decode_presets(const char *name, const uint8_t *p, size_t len,
                          char *text, size_t cap, uint8_t *re, size_t *re_len)
{
    const size_t max = DFE_PROTO_MAX_PAYLOAD;
    char key[48];
#define IS(x) (strcmp(name, x) == 0)
#define NUM(m, f) add_num(text, cap, #f, (unsigned long)(m).f)
#define ID(id) add_hex(text, cap, "preset_id", id, 16)
    if (IS("PRESET_CONTENT")) {
        dfe_preset_record r;
        size_t pos = 0;
        unsigned i = 0;
        if (!dfe_preset_content_check(p, len)) return 0;
        *re_len = 0;
        while (dfe_preset_record_next(p, len, &pos, &r) == 1) {
#define K(n) (snprintf(key, sizeof(key), "records.%u." n, i), key)
            add_num(text, cap, K("type"), r.type);
            add_str(text, cap, K("name"), r.name);
            if (r.type == DFE_PRESET_BLOCK || r.type == DFE_PRESET_COORD) {
                add_num(text, cap, K("on"), r.on);
            }
            if (r.type == DFE_PRESET_PARAM) add_f32(text, cap, K("value"), r.value);
#undef K
            if (!dfe_preset_record_add(&r, re, max, re_len)) return 0;
            i++;
        }
    } else if (IS("PRESET_BEGIN")) {
        dfe_preset_begin m;
        if (!dfe_preset_begin_parse(p, len, &m)) return 0;
        ID(m.preset_id); NUM(m, format_version); NUM(m, total_size); NUM(m, crc32);
        add_str(text, cap, "name", m.name);
        *re_len = dfe_preset_begin_build(&m, re, max);
    } else if (IS("PRESET_TRANSFER")) {
        dfe_preset_transfer m;
        if (!dfe_preset_transfer_parse(p, len, &m)) return 0;
        NUM(m, transfer_id); NUM(m, max_chunk);
        *re_len = dfe_preset_transfer_build(&m, re, max);
    } else if (IS("PRESET_CHUNK")) {
        dfe_preset_chunk m;
        if (!dfe_preset_chunk_parse(p, len, &m)) return 0;
        NUM(m, transfer_id); NUM(m, offset);
        add_hex(text, cap, "data", m.data, m.len);
        *re_len = dfe_preset_chunk_build(&m, re, max);
    } else if (IS("PRESET_COMMIT")) {
        dfe_preset_commit m;
        if (!dfe_preset_commit_parse(p, len, &m)) return 0;
        NUM(m, transfer_id); NUM(m, crc32);
        *re_len = dfe_preset_commit_build(&m, re, max);
    } else if (IS("PRESET_LIST_GET")) {
        dfe_range_request m;
        if (!dfe_range_request_parse(p, len, &m)) return 0;
        NUM(m, first_index); NUM(m, max_count);
        *re_len = dfe_range_request_build(&m, re, max);
    } else if (IS("PRESET_LIST")) {
        dfe_preset_list_header h;
        dfe_preset_entry e;
        size_t pos = DFE_PRESET_LIST_HEADER_SIZE;
        if (!dfe_preset_list_parse(p, len, &h)) return 0;
        NUM(h, first_index); NUM(h, left); NUM(h, max_size); NUM(h, max_presets);
        *re_len = dfe_preset_list_begin(&h, re, max);
        for (unsigned i = 0; i < h.count; i++) {
            if (!dfe_preset_list_next(p, len, &pos, &e)) return 0;
            snprintf(key, sizeof(key), "presets.%u.preset_id", i);
            add_hex(text, cap, key, e.preset_id, 16);
            snprintf(key, sizeof(key), "presets.%u.name", i);
            add_str(text, cap, key, e.name);
            if (!dfe_preset_list_add(&e, re, max, re_len)) *re_len = 0;
        }
    } else if (IS("PRESET_GET")) {
        dfe_preset_get m;
        if (!dfe_preset_get_parse(p, len, &m)) return 0;
        ID(m.preset_id); NUM(m, offset);
        *re_len = dfe_preset_get_build(&m, re, max);
    } else if (IS("PRESET_DATA")) {
        dfe_preset_data m;
        if (!dfe_preset_data_parse(p, len, &m)) return 0;
        ID(m.preset_id); NUM(m, total_size); NUM(m, offset);
        add_hex(text, cap, "data", m.data, m.len);
        *re_len = dfe_preset_data_build(&m, re, max);
    } else if (IS("PRESET_APPLY")) {
        dfe_preset_apply m;
        if (!dfe_preset_apply_parse(p, len, &m)) return 0;
        ID(m.preset_id);
        if (m.has_expected_revision) NUM(m, expected_revision);
        *re_len = dfe_preset_apply_build(&m, re, max);
    } else if (IS("PRESET_DELETE")) {
        const uint8_t *id;
        if (!dfe_preset_delete_parse(p, len, &id)) return 0;
        ID(id);
        *re_len = dfe_preset_delete_build(id, re, max);
    } else if (IS("PRESET_SAVE_CURRENT")) {
        dfe_preset_save_current m;
        if (!dfe_preset_save_current_parse(p, len, &m)) return 0;
        ID(m.preset_id);
        add_hex(text, cap, "request_id", m.request_id, 16);
        if (m.name.len) add_str(text, cap, "name", m.name);
        if (m.has_expected_revision) NUM(m, expected_revision);
        if (m.has_save_mode) NUM(m, save_mode);
        *re_len = dfe_preset_save_current_build(&m, re, max);
    } else if (IS("EXTENSION")) {
        dfe_extension m;
        if (!dfe_extension_parse(p, len, &m)) return 0;
        NUM(m, section); NUM(m, action);
        if (m.data_len) add_hex(text, cap, "data", m.data, m.data_len);
        re[0] = m.section;
        re[1] = m.action;
        memcpy(re + 2, m.data, m.data_len);
        *re_len = 2u + m.data_len;
    } else if (IS("PRESET_MANAGE")) {
        dfe_preset_manage m;
        if (!dfe_preset_manage_parse(p, len, &m)) return 0;
        NUM(m, action); ID(m.preset_id);
        add_hex(text, cap, "request_id", m.request_id, 16);
        if (m.name.len) add_str(text, cap, "name", m.name);
        if (m.has_save_mode) NUM(m, save_mode);
        *re_len = dfe_preset_manage_build(&m, re, max);
    } else if (IS("PRESET_STORE_STATUS")) {
        dfe_preset_store_status m;
        if (!dfe_preset_store_status_parse(p, len, &m)) return 0;
        ID(m.preset_id);
        add_hex(text, cap, "request_id", m.request_id, 16);
        NUM(m, operation); NUM(m, phase); NUM(m, result);
        *re_len = dfe_preset_store_status_build(&m, re, max);
    } else {
        return -1;
    }
    return 1;
#undef IS
#undef NUM
#undef ID
}
