/* SPDX-License-Identifier: MIT
 * Part of test_vectors.c: diagnostics, scope, jRadio.
 * Returns -1 for a message it does not handle, else the parse result. */
static int decode_extras(const char *name, const uint8_t *p, size_t len,
                         char *text, size_t cap, uint8_t *re, size_t *re_len)
{
    const size_t max = DFE_PROTO_MAX_PAYLOAD;
#define IS(x) (strcmp(name, x) == 0)
#define NUM(m, f) add_num(text, cap, #f, (unsigned long)(m).f)
    if (IS("GET_DIAGNOSTICS")) {
        *re_len = 0;
        return len == 0u;
    } else if (IS("DIAGNOSTICS")) {
        dfe_diagnostics m;
        if (!dfe_diagnostics_parse(p, len, &m)) return 0;
        NUM(m, uptime_s); NUM(m, rx_frames_ok); NUM(m, crc_errors); NUM(m, length_errors);
        NUM(m, overlong_errors); NUM(m, escape_errors); NUM(m, tx_dropped);
        NUM(m, rx_overflows); NUM(m, tx_overflows); NUM(m, audio_overload_count);
        NUM(m, free_heap_bytes); NUM(m, min_free_heap_bytes); NUM(m, last_process_us);
        NUM(m, peak_process_us);
        *re_len = dfe_diagnostics_build(&m, re, max);
    } else if (IS("GET_SCOPE")) {
        dfe_scope_request m;
        if (!dfe_scope_request_parse(p, len, &m)) return 0;
        NUM(m, kind); NUM(m, channel); NUM(m, points);
        *re_len = dfe_scope_request_build(&m, re, max);
    } else if (IS("SCOPE")) {
        dfe_scope m;
        if (!dfe_scope_parse(p, len, &m)) return 0;
        NUM(m, capture_id); NUM(m, kind); NUM(m, channel); NUM(m, encoding); NUM(m, flags);
        NUM(m, rate_hz); NUM(m, total_points); NUM(m, first_point); NUM(m, point_count);
        add_hex(text, cap, "data", m.data, m.data_len);
        *re_len = dfe_scope_build(&m, re, max);
    } else if (IS("JR_SET_VOLUME") || IS("JR_VOLUME")) {
        uint8_t volume;
        if (!(IS("JR_VOLUME") ? dfe_jr_volume_parse(p, len, &volume)
                              : dfe_jr_set_volume_parse(p, len, &volume))) return 0;
        add_num(text, cap, "volume", volume);
        *re_len = dfe_jr_volume_build(volume, re, max);
    } else if (IS("JR_I2S_FORMAT")) {
        dfe_jr_i2s_format m;
        if (!dfe_jr_i2s_format_parse(p, len, &m)) return 0;
        NUM(m, rate_hz); NUM(m, bits); NUM(m, channels);
        *re_len = dfe_jr_i2s_format_build(&m, re, max);
    } else if (IS("JR_LEVEL")) {
        dfe_jr_level m;
        if (!dfe_jr_level_parse(p, len, &m)) return 0;
        NUM(m, rms_l); NUM(m, rms_r);
        *re_len = dfe_jr_level_build(&m, re, max);
    } else {
        return -1;
    }
    return 1;
#undef IS
#undef NUM
}
