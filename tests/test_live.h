/* SPDX-License-Identifier: MIT
 * Part of test_vectors.c: ACK, bypass, volume, meters, load, curve, events.
 * Returns -1 for a message it does not handle, else the parse result. */
static int decode_live(const char *name, const uint8_t *p, size_t len,
                       char *text, size_t cap, uint8_t *re, size_t *re_len)
{
    const size_t max = DFE_PROTO_MAX_PAYLOAD;
    char key[48];
#define IS(x) (strcmp(name, x) == 0)
#define NUM(m, f) add_num(text, cap, #f, (unsigned long)(m).f)
#define INT(m, f) add_int(text, cap, #f, (long)(m).f)
    if (IS("ACK")) {
        dfe_ack m;
        if (!dfe_ack_parse(p, len, &m)) return 0;
        NUM(m, seq); NUM(m, result);
        if (m.has_actual_rate) add_num(text, cap, "actual_rate_hz", m.actual_rate_hz);
        *re_len = dfe_ack_build(&m, re, max);
    } else if (IS("BYPASS")) {
        dfe_bypass_cmd m;
        if (!dfe_bypass_cmd_parse(p, len, &m)) return 0;
        NUM(m, is_write);
        if (m.is_write) NUM(m, on);
        if (m.has_expected_revision) NUM(m, expected_revision);
        if (!dfe_bypass_cmd_build(&m, re, max, re_len)) *re_len = max;
    } else if (IS("VOLUME_CMD")) {
        dfe_volume_cmd m;
        if (!dfe_volume_cmd_parse(p, len, &m)) return 0;
        NUM(m, is_write);
        if (m.is_write) { INT(m, volume_cdb); NUM(m, mute); INT(m, balance_db); }
        if (m.has_expected_revision) NUM(m, expected_revision);
        if (!dfe_volume_cmd_build(&m, re, max, re_len)) *re_len = max;
    } else if (IS("BYPASS_STATE")) {
        dfe_bypass_state m;
        if (!dfe_bypass_state_parse(p, len, &m)) return 0;
        NUM(m, on); NUM(m, transitioning); NUM(m, state_revision); NUM(m, origin_session_id);
        *re_len = dfe_bypass_state_build(&m, re, max);
    } else if (IS("VOLUME_STATE")) {
        dfe_volume_state m;
        if (!dfe_volume_state_parse(p, len, &m)) return 0;
        INT(m, volume_cdb); NUM(m, mute); INT(m, balance_db); NUM(m, owner);
        NUM(m, state_revision); NUM(m, origin_session_id);
        *re_len = dfe_volume_state_build(&m, re, max);
    } else if (IS("SUBSCRIBE")) {
        dfe_subscribe m;
        if (!dfe_subscribe_parse(p, len, &m)) return 0;
        NUM(m, streams_mask); NUM(m, rate_hz);
        if (m.streams_mask & DFE_STREAM_BLOCK_METERS) {
            NUM(m, meters_fp);
            add_hex(text, cap, "mask", m.mask, m.mask_len);
        }
        *re_len = dfe_subscribe_build(&m, re, max);
    } else if (IS("GET_METER_DESC")) {
        dfe_range_request m;
        if (!dfe_range_request_parse(p, len, &m)) return 0;
        NUM(m, first_index); NUM(m, max_count);
        *re_len = dfe_range_request_build(&m, re, max);
    } else if (IS("METER_DESC")) {
        dfe_meter_desc_header h;
        dfe_meter_record r;
        size_t pos = DFE_METER_DESC_HEADER_SIZE;
        if (!dfe_meter_desc_parse(p, len, &h)) return 0;
        NUM(h, first_index); NUM(h, meters_left); NUM(h, meters_fp);
        *re_len = dfe_meter_desc_begin(&h, re, max);
        for (unsigned i = 0; i < h.count; i++) {
            if (!dfe_meter_desc_next(p, len, &pos, &r)) return 0;
#define K(n) (snprintf(key, sizeof(key), "meters.%u." n, i), key)
            add_num(text, cap, K("index"), r.index);
            add_num(text, cap, K("slot"), r.slot);
            add_num(text, cap, K("kind"), r.kind);
            add_num(text, cap, K("value_type"), r.value_type);
            add_f32(text, cap, K("min"), r.min);
            add_f32(text, cap, K("max"), r.max);
            add_str(text, cap, K("id"), r.id);
            add_str(text, cap, K("unit"), r.unit);
#undef K
            if (!dfe_meter_desc_add(&r, re, max, re_len)) *re_len = 0;
        }
    } else if (IS("METERS")) {
        dfe_meters m;
        dfe_meter_value eff[85], blk[85];
        if (!dfe_meters_parse(p, len, &m)) return 0;
        NUM(m, streams_mask);
        if (m.streams_mask & DFE_STREAM_LEVELS) {
            INT(m, peak_l); INT(m, peak_r); INT(m, rms_l); INT(m, rms_r);
        }
        if (m.streams_mask & DFE_STREAM_EFFECTIVE) NUM(m, layout_fp);
        if (m.streams_mask & DFE_STREAM_BLOCK_METERS) NUM(m, meters_fp);
        for (unsigned i = 0; i < m.effective_count && i < 85u; i++) {
            if (!dfe_meters_effective(p, len, i, &eff[i])) return 0;
            snprintf(key, sizeof(key), "effective.%u.index", i);
            add_num(text, cap, key, eff[i].index);
            snprintf(key, sizeof(key), "effective.%u.bits", i);
            add_num(text, cap, key, eff[i].bits);
        }
        for (unsigned i = 0; i < m.block_count && i < 85u; i++) {
            if (!dfe_meters_block(p, len, i, &blk[i])) return 0;
            snprintf(key, sizeof(key), "block.%u.index", i);
            add_num(text, cap, key, blk[i].index);
            snprintf(key, sizeof(key), "block.%u.bits", i);
            add_num(text, cap, key, blk[i].bits);
        }
        *re_len = dfe_meters_build(&m, eff, blk, re, max);
    } else if (IS("GET_LOAD")) {
        *re_len = 0;
        return len == 0u;
    } else if (IS("LOAD")) {
        dfe_load m;
        dfe_slot_load slots[84];
        if (!dfe_load_parse(p, len, &m)) return 0;
        NUM(m, flags); NUM(m, mean_cdeg); NUM(m, peak_cdeg); NUM(m, overload_count);
        NUM(m, window_ms);
        if (m.flags & DFE_LOAD_HAS_SLOTS) NUM(m, layout_fp);
        for (unsigned i = 0; i < m.slot_count && i < 84u; i++) {
            if (!dfe_load_slot(p, len, i, &slots[i])) return 0;
            snprintf(key, sizeof(key), "slots.%u.slot", i);
            add_num(text, cap, key, slots[i].slot);
            snprintf(key, sizeof(key), "slots.%u.mean_cdeg", i);
            add_num(text, cap, key, slots[i].mean_cdeg);
            snprintf(key, sizeof(key), "slots.%u.peak_cdeg", i);
            add_num(text, cap, key, slots[i].peak_cdeg);
        }
        *re_len = dfe_load_build(&m, slots, re, max);
    } else if (IS("GET_EQ_CURVE")) {
        dfe_eq_curve_request m;
        if (!dfe_eq_curve_request_parse(p, len, &m)) return 0;
        NUM(m, slot); NUM(m, n_points);
        *re_len = dfe_eq_curve_request_build(&m, re, max);
    } else if (IS("EQ_CURVE")) {
        dfe_eq_curve m;
        int16_t pts[DFE_EQ_POINTS_MAX];
        if (!dfe_eq_curve_parse(p, len, &m)) return 0;
        NUM(m, slot); NUM(m, f_min_hz); NUM(m, f_max_hz);
        for (unsigned i = 0; i < m.n_points; i++) {
            pts[i] = dfe_eq_curve_point(p, i);
            snprintf(key, sizeof(key), "points.%u", i);
            add_int(text, cap, key, pts[i]);
        }
        *re_len = dfe_eq_curve_build(&m, pts, re, max);
    } else if (IS("EVENT")) {
        dfe_event m;
        if (!dfe_event_parse(p, len, &m)) return 0;
        NUM(m, code);
        if (m.has_rate_hz) NUM(m, rate_hz);
        if (m.has_slot_bits) NUM(m, slot_bits);
        if (m.has_state_revision) NUM(m, state_revision);
        if (m.has_reason) NUM(m, reason);
        if (m.preset_id != NULL) add_hex(text, cap, "preset_id", m.preset_id, 16);
        if (m.has_skipped) NUM(m, skipped);
        *re_len = dfe_event_build(&m, re, max);
    } else if (IS("LOG")) {
        dfe_log m;
        if (!dfe_log_parse(p, len, &m)) return 0;
        NUM(m, level);
        add_str(text, cap, "text", m.text);
        *re_len = dfe_log_build(&m, re, max);
    } else {
        return -1;
    }
    return 1;
#undef IS
#undef NUM
#undef INT
}
