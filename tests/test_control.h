/* SPDX-License-Identifier: MIT
 * Part of test_vectors.c: sessions, Coordinator, reset, stream, volume owner,
 * format. Returns -1 for a message it does not handle, else the parse result. */
static int decode_control(const char *name, const uint8_t *p, size_t len,
                          char *text, size_t cap, uint8_t *re, size_t *re_len)
{
    const size_t max = DFE_PROTO_MAX_PAYLOAD;
#define IS(x) (strcmp(name, x) == 0)
#define NUM(m, f) add_num(text, cap, #f, (unsigned long)(m).f)
    if (IS("SESSION_OPEN")) {
        dfe_session_open m;
        if (!dfe_session_open_parse(p, len, &m)) return 0;
        add_hex(text, cap, "client_id", m.client_id, 16);
        NUM(m, requested_role); NUM(m, client_capabilities);
        add_str(text, cap, "name", m.name);
        add_str(text, cap, "version", m.version);
        *re_len = dfe_session_open_build(&m, re, max);
    } else if (IS("SESSION_CLOSE")) {
        *re_len = 0;
        return len == 0u;
    } else if (IS("SESSION_INFO")) {
        dfe_session_info m;
        if (!dfe_session_info_parse(p, len, &m)) return 0;
        NUM(m, session_id); NUM(m, granted_role); NUM(m, max_inflight); NUM(m, heartbeat_s);
        NUM(m, session_flags); NUM(m, boot_id);
        *re_len = dfe_session_info_build(&m, re, max);
    } else if (IS("AUTO")) {
        dfe_auto_cmd m;
        if (!dfe_auto_cmd_parse(p, len, &m)) return 0;
        NUM(m, is_write);
        if (m.is_write) {
            NUM(m, layout_fp); NUM(m, first_index); NUM(m, count);
            add_hex(text, cap, "mask", m.mask, ((size_t)m.count + 7u) / 8u);
        }
        if (!dfe_auto_cmd_build(&m, re, max, re_len)) *re_len = max;
    } else if (IS("AUTO_STATE")) {
        dfe_auto_state m;
        if (!dfe_auto_state_parse(p, len, &m)) return 0;
        NUM(m, layout_fp); NUM(m, first_index); NUM(m, count);
        add_hex(text, cap, "mask", m.mask, ((size_t)m.count + 7u) / 8u);
        NUM(m, state_revision); NUM(m, origin_session_id);
        *re_len = dfe_auto_state_build(&m, re, max);
    } else if (IS("COORDINATOR")) {
        dfe_coord_cmd m;
        if (!dfe_coord_cmd_parse(p, len, &m)) return 0;
        NUM(m, is_write);
        if (m.is_write) NUM(m, on);
        if (m.has_expected_revision) NUM(m, expected_revision);
        if (!dfe_coord_cmd_build(&m, re, max, re_len)) *re_len = max;
    } else if (IS("COORD_STATE")) {
        dfe_coord_state m;
        if (!dfe_coord_state_parse(p, len, &m)) return 0;
        NUM(m, on); NUM(m, state_revision); NUM(m, origin_session_id);
        *re_len = dfe_coord_state_build(&m, re, max);
    } else if (IS("RESET")) {
        dfe_reset_cmd m;
        if (!dfe_reset_cmd_parse(p, len, &m)) return 0;
        NUM(m, mask);
        if (m.has_expected_revision) NUM(m, expected_revision);
        *re_len = dfe_reset_cmd_build(&m, re, max);
    } else if (IS("STREAM")) {
        dfe_stream_cmd m;
        if (!dfe_stream_cmd_parse(p, len, &m)) return 0;
        NUM(m, kind);
        add_str(text, cap, "station_id", m.station_id);
        *re_len = dfe_stream_cmd_build(&m, re, max);
    } else if (IS("VOLUME_OWNER")) {
        dfe_owner_cmd m;
        if (!dfe_owner_cmd_parse(p, len, &m)) return 0;
        NUM(m, is_write);
        if (m.is_write) NUM(m, owner);
        if (!dfe_owner_cmd_build(&m, re, max, re_len)) *re_len = max;
    } else if (IS("FORMAT")) {
        dfe_format m;
        if (!dfe_format_parse(p, len, &m)) return 0;
        NUM(m, rate_hz); NUM(m, slot_bits); NUM(m, state);
        *re_len = dfe_format_build(&m, re, max);
    } else {
        return -1;
    }
    return 1;
#undef IS
#undef NUM
}
