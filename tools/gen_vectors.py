#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build the golden vectors straight from docs/PROTOCOL.md (no C code involved).

Writes vectors/*.json (the reference set) and tests/vectors_data.h (the same
data for the C test).  --check verifies that all files are up to date.
"""
import json
import struct
import zlib
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def crc16(data):
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021 if crc & 0x8000 else crc << 1) & 0xFFFF
    return crc


def frame(mtype, flags, seq, payload):
    body = struct.pack("<BBBH", mtype, flags, seq, len(payload)) + payload
    body += struct.pack("<H", crc16(body))
    escaped = body.replace(b"\xdb", b"\xdb\xdd").replace(b"\xc0", b"\xdb\xdc")
    return b"\xc0" + escaped + b"\xc0"


def tlv(tag, text):
    raw = text.encode("utf-8")
    return struct.pack("<BB", tag, len(raw)) + raw


PONG_KEYS = ("protocol", "fw_major", "fw_minor", "fw_build")
PINFO_KEYS = ("major", "minor", "patch", "min_compatible_minor", "max_payload",
              "max_inflight", "transport_bits", "feature_bits", "session_id",
              "state_revision")
DEV_TAGS = (("name", 0x34), ("fw_version", 0x36), ("model", 0x38),
            ("hw_version", 0x39), ("manufacturer", 0x3A), ("serial", 0x3B))


def pong(f):
    return struct.pack("<BBBH", *(f[k] for k in PONG_KEYS))


def protocol_info(f):
    return struct.pack("<BBBBHBHIII", *(f[k] for k in PINFO_KEYS))


def dev_fixed(f):
    return bytes.fromhex(f["device_id"]) + struct.pack(
        "<IBBBB", f["boot_id"], f["device_class"], f["max_sessions"],
        f["active_sessions"], f["flags"])


def device_info(f):
    return dev_fixed(f) + b"".join(tlv(t, f[k]) for k, t in DEV_TAGS if k in f)


def make_adder(out):
    def add(name, message, mtype, seq, payload, valid=True, fields=None,
            canonical=True, flags=0):
        out.append({
            "name": name, "message": message, "type": mtype, "flags": flags,
            "seq": seq, "payload": payload.hex(),
            "frame": frame(mtype, flags, seq, payload).hex(),
            "valid": valid, "canonical": valid and canonical,
            "fields": fields or {},
        })
    return add


def handshake():
    out = []
    add = make_adder(out)

    add("ping", "PING", 0x0D, 1, b"")
    add("get_protocol_info", "GET_PROTOCOL_INFO", 0x52, 2, b"")
    add("get_device_info", "GET_DEVICE_INFO", 0x51, 3, b"")

    p = dict(protocol=3, fw_major=1, fw_minor=0, fw_build=0x0102)
    add("pong", "PONG", 0x8B, 1, pong(p), fields=p)
    add("pong_longer", "PONG", 0x8B, 1, pong(p) + b"\x55", fields=p, canonical=False)
    add("pong_short", "PONG", 0x8B, 1, pong(p)[:-1], valid=False)

    i = dict(major=1, minor=0, patch=0, min_compatible_minor=0, max_payload=520,
             max_inflight=2, transport_bits=1, feature_bits=8,
             session_id=0xA1B2C3C0, state_revision=1)  # 0xC0, 0xDB get escaped
    add("protocol_info", "PROTOCOL_INFO", 0xD1, 0xDB, protocol_info(i), fields=i)
    add("protocol_info_longer", "PROTOCOL_INFO", 0xD1, 2,
        protocol_info(i) + b"\x01\x02", fields=i, canonical=False)
    add("protocol_info_short", "PROTOCOL_INFO", 0xD1, 2, protocol_info(i)[:-1], valid=False)

    d = dict(device_id=bytes(range(0xB8, 0xC8)).hex(), boot_id=0x01020304,
             device_class=1, max_sessions=1, active_sessions=1, flags=0,
             name="DFE module", fw_version="1.0.0")
    full = dict(d, model="M1", hw_version="rev B", manufacturer="Пример",
                serial="0001")
    long_ = dict(d, name="N" * 31, fw_version="v" * 23)
    add("device_info_min", "DEVICE_INFO", 0xD0, 3, device_info(d), fields=d)
    add("device_info_full", "DEVICE_INFO", 0xD0, 3, device_info(full), fields=full)
    add("device_info_max_lengths", "DEVICE_INFO", 0xD0, 3, device_info(long_), fields=long_)
    add("device_info_unknown_tag", "DEVICE_INFO", 0xD0, 3,
        device_info(d) + tlv(0x3F, "x"), fields=d, canonical=False)

    name, fw = tlv(0x34, "DFE module"), tlv(0x36, "1.0.0")
    for key, tail in (("no_name", fw), ("no_fw_version", name),
                      ("empty_name", tlv(0x34, "") + fw),
                      ("long_name", tlv(0x34, "N" * 32) + fw),
                      ("long_fw_version", name + tlv(0x36, "v" * 24)),
                      ("repeated_name", name + name + fw),
                      ("tlv_overrun", name + fw + b"\x38\x05ab")):
        add("device_info_" + key, "DEVICE_INFO", 0xD0, 3, dev_fixed(d) + tail, valid=False)
    add("device_info_short", "DEVICE_INFO", 0xD0, 3, dev_fixed(d)[:-1], valid=False)
    return out


def caps_payload(f, tail=None):
    head = struct.pack("<BIHHIIB", f["dsp_proto_version"], f["layout_fp"],
                       f["param_count"], f["slot_count"], f["feature_bits"],
                       f["max_rate_hz"], f["slot_bits_mask"])
    if tail is None:
        tail = tlv(0x34, f["name"]) + tlv(0x35, f["core_version"]) + tlv(0x36, f["fw_version"])
    return head + tail


def short_str(text):
    raw = text.encode("utf-8")
    return bytes([len(raw)]) + raw


def record(r, tail=b""):
    return (struct.pack("<HB", r["slot"], r["flags"]) + short_str(r["name"]) +
            short_str(r["type_id"]) + bytes([len(tail)]) + tail)


def block_header(f, count=None):
    return struct.pack("<HHHII", f["first_index"], len(f["slots"]) if count is None else count,
                       f["slots_left"], f["layout_fp"], f["state_revision"])


def blocks():
    out = []
    add = make_adder(out)

    add("get_caps", "GET_CAPS", 0x40, 4, b"")
    add("get_caps_with_payload", "GET_CAPS", 0x40, 4, b"\0", valid=False)
    c = dict(dsp_proto_version=3, layout_fp=0x0095B3D4, param_count=4, slot_count=3,
             feature_bits=0x008045FF, max_rate_hz=48000, slot_bits_mask=3,
             name="DFE module", core_version="0.4.0", fw_version="1.0.0")
    add("caps", "CAPS", 0xC0, 4, caps_payload(c), fields=c)
    add("caps_unknown_tag", "CAPS", 0xC0, 4, caps_payload(c) + tlv(0x3F, "x"),
        fields=c, canonical=False)
    n, core, fw = tlv(0x34, "M"), tlv(0x35, "1"), tlv(0x36, "1")
    for key, tail in (("no_core_version", n + fw), ("empty_name", tlv(0x34, "") + core + fw),
                      ("long_name", tlv(0x34, "N" * 32) + core + fw),
                      ("repeated_fw_version", n + core + fw + fw),
                      ("tlv_overrun", n + core + fw + b"\x3f\x09a")):
        add("caps_" + key, "CAPS", 0xC0, 4, caps_payload(c, tail), valid=False)
    add("caps_short", "CAPS", 0xC0, 4, caps_payload(c)[:17], valid=False)

    q = dict(first_index=0, max_count=0)
    req = struct.pack("<HH", 0, 0)
    add("get_block_desc", "GET_BLOCK_DESC", 0x4F, 5, req, fields=q)
    add("get_block_desc_short", "GET_BLOCK_DESC", 0x4F, 5, req[:3], valid=False)
    add("get_block_desc_long", "GET_BLOCK_DESC", 0x4F, 5, req + b"\0", valid=False)

    mono = dict(slot=0, flags=0x2F, name="mono", type_id="dfe.mono")
    empty = dict(slot=1, flags=0x01, name="tone", type_id="dfe.eq")
    last = dict(slot=2, flags=0x06, name="out", type_id="out")
    d = dict(first_index=0, slots_left=0, layout_fp=0x0095B3D4, state_revision=7,
             slots=[mono, empty, last])
    body = b"".join(record(r) for r in d["slots"])
    add("block_desc", "BLOCK_DESC", 0xCB, 5, block_header(d) + body, fields=d)
    add("block_desc_none", "BLOCK_DESC", 0xCB, 5, block_header(dict(d, first_index=3, slots=[])),
        fields=dict(d, first_index=3, slots=[]))
    longest = dict(d, slots=[dict(slot=0, flags=0, name="n" * 31, type_id="t" * 31)])
    add("block_desc_max_names", "BLOCK_DESC", 0xCB, 5,
        block_header(longest) + record(longest["slots"][0]), fields=longest)
    one = dict(d, slots=[mono], slots_left=2)
    add("block_desc_record_tlv", "BLOCK_DESC", 0xCB, 5,
        block_header(one) + record(mono, tlv(0x3F, "z")), fields=one, canonical=False)
    add("block_desc_trailing", "BLOCK_DESC", 0xCB, 5,
        block_header(one) + record(mono) + b"\x11\x22", fields=one, canonical=False)
    for key, payload in (
            ("short_header", block_header(one)[:13]),
            ("count_too_big", block_header(one, count=2) + record(mono)),
            ("empty_name", block_header(one) + record(dict(mono, name=""))),
            ("long_type_id", block_header(one) + record(dict(mono, type_id="t" * 32))),
            ("tlv_len_overrun", block_header(one) + record(mono)[:-1] + b"\x04"),
            ("tlv_cut", block_header(one) + record(mono, b"\x3f\x05a"))):
        add("block_desc_" + key, "BLOCK_DESC", 0xCB, 5, payload, valid=False)

    s = dict(slot=0, enabled=0, layout_fp=0x0095B3D4)
    sb = struct.pack("<HBI", 0, 0, 0x0095B3D4)
    rev = struct.pack("<BBI", 0x3E, 4, 7)
    add("set_block", "SET_BLOCK", 0x44, 6, sb, fields=s, flags=1)
    add("set_block_expected_revision", "SET_BLOCK", 0x44, 6, sb + rev,
        fields=dict(s, expected_revision=7), flags=1)
    for key, payload in (("short", sb[:6]), ("enabled_2", struct.pack("<HBI", 0, 2, 0)),
                         ("unknown_tag", sb + tlv(0x3F, "x")), ("revision_twice", sb + rev + rev),
                         ("revision_size", sb + struct.pack("<BBH", 0x3E, 2, 7)),
                         ("stray_byte", sb + b"\0")):
        add("set_block_" + key, "SET_BLOCK", 0x44, 6, payload, valid=False, flags=1)

    e = dict(slot=0, flags=0x2B, layout_fp=0x0095B3D4, state_revision=8, origin_session_id=1)
    eb = struct.pack("<HBIII", 0, 0x2B, 0x0095B3D4, 8, 1)
    add("block_event", "BLOCK_EVENT", 0xCD, 9, eb, fields=e)
    add("block_event_longer", "BLOCK_EVENT", 0xCD, 9, eb + b"\0", fields=e, canonical=False)
    add("block_event_short", "BLOCK_EVENT", 0xCD, 9, eb[:14], valid=False)
    return out


def f32(x):
    return struct.pack("<f", x)


ENUM_ITEMS, GROUP, LABEL, UNIT = 0x38, 0x39, 0x37, 0x3A


def enum_value(items):
    return bytes([len(items)]) + b"".join(short_str(t) for t in items)


def raw_tlv(tag, value):
    return struct.pack("<BB", tag, len(value)) + value


def desc_tail(p):
    out = b""
    if "enum_items" in p:
        out += raw_tlv(ENUM_ITEMS, enum_value(p["enum_items"]))
    for key, tag in (("group", GROUP), ("label", LABEL), ("unit", UNIT)):
        if key in p:
            out += tlv(tag, p[key])
    if "ui_widget" in p:
        out += raw_tlv(0x3C, bytes([p["ui_widget"], p["ui_flags"]]))
    if "precision" in p:
        out += raw_tlv(0x3D, bytes([p["precision"]]))
    return out


def desc_record(p, tail=None, value_size=4):
    tail = desc_tail(p) if tail is None else tail
    return (struct.pack("<HHBBBB", p["index"], p["slot"], p["type"], p["scale"],
                        p["flags"], value_size) +
            b"".join(f32(p[k]) for k in ("min", "max", "def", "step", "smooth_ms")) +
            short_str(p["id"]) + bytes([len(tail)]) + tail)


IDENTITY = dict(name="DFE module", core_version="0.4.0", fw_version="1.0.0")


def identity_tlv(i=IDENTITY):
    return tlv(0x34, i["name"]) + tlv(0x35, i["core_version"]) + tlv(0x36, i["fw_version"])


def desc_header(f, count=None):
    return struct.pack("<HHHI", f["first_index"],
                       len(f["params"]) if count is None else count,
                       f["params_left"], f["layout_fp"])


def desc(f):
    out = desc_header(f) + b"".join(desc_record(p) for p in f["params"])
    if f["first_index"] == 0:
        out += identity_tlv(f["identity"])
    return out


def params():
    out = []
    add = make_adder(out)
    fp = 0x0095B3D4

    q = dict(first_index=0, max_count=0)
    add("get_desc", "GET_DESC", 0x41, 10, struct.pack("<HH", 0, 0), fields=q)
    add("get_state", "GET_STATE", 0x42, 11, struct.pack("<HH", 0, 0), fields=q)

    mode = dict(index=0, slot=0, type=3, scale=0, flags=0, min=0.0, max=2.0, step=1.0,
                smooth_ms=0.0, id="mono.mode", enum_items=["Off", "Mono", "Left"],
                group="Mono", **{"def": 0.0})
    gain = dict(index=1, slot=1, type=0, scale=0, flags=0x20, min=-12.0, max=12.0,
                step=0.5, smooth_ms=20.0, id="tone.ls_gain", **{"def": 0.0})
    full = dict(gain, label="Low shelf", unit="dB", group="Tone", ui_widget=1,
                ui_flags=0, precision=1)
    worst = dict(mode, id="tone." + "x" * 58, label="L" * 31, group="G" * 39,
                 unit="U" * 15, enum_items=["a" * 6] * 15 + ["b" * 21], ui_widget=4,
                 ui_flags=0, precision=6)
    assert len(desc_record(worst)) == 321 and len(enum_value(worst["enum_items"])) == 128

    first = dict(first_index=0, params_left=2, layout_fp=fp, params=[mode, gain],
                 identity=IDENTITY)
    later = dict(first_index=1, params_left=0, layout_fp=fp, params=[full])
    add("desc_first", "DESC", 0xC1, 10, desc(first), fields=first)
    add("desc_later_all_items", "DESC", 0xC1, 12, desc(later), fields=later)
    big = dict(first, params=[worst], params_left=0)
    add("desc_worst_record", "DESC", 0xC1, 10, desc(big), fields=big)
    end = dict(first_index=4, params_left=0, layout_fp=fp, params=[])
    add("desc_empty", "DESC", 0xC1, 12, desc(end), fields=end)
    one = dict(later, params=[gain])
    add("desc_unknown_tag", "DESC", 0xC1, 12,
        desc_header(one) + desc_record(gain, tlv(0x3F, "x")), fields=one, canonical=False)

    head = desc_header(one)
    no_items = {k: v for k, v in mode.items() if k != "enum_items"}
    one_first = dict(first, params=[gain])
    for key, payload in (
            ("short_header", head[:9]),
            ("count_too_big", desc_header(one, count=2) + desc_record(gain)),
            ("value_size", head + desc_record(gain, value_size=8)),
            ("empty_id", head + desc_record(dict(gain, id=""))),
            ("long_id", head + desc_record(dict(gain, id="i" * 64))),
            ("tlv_len_overrun", head + desc_record(gain)[:-1] + b"\x05"),
            ("tlv_cut", head + desc_record(gain, b"\x39\x05a")),
            ("enum_without_items", head + desc_record(no_items)),
            ("enum_items_cut", head + desc_record(mode, raw_tlv(ENUM_ITEMS, b"\x02\x01a"))),
            ("enum_too_many", head + desc_record(mode, raw_tlv(ENUM_ITEMS, enum_value(["a"] * 17)))),
            ("group_twice", head + desc_record(gain, tlv(GROUP, "a") * 2)),
            ("long_label", head + desc_record(gain, tlv(LABEL, "L" * 32))),
            ("precision_7", head + desc_record(gain, raw_tlv(0x3D, b"\x07"))),
            ("no_identity", desc_header(one_first) + desc_record(gain))):
        add("desc_" + key, "DESC", 0xC1, 12, payload, valid=False)

    st = dict(first_index=0, params_left=0, layout_fp=fp, state_revision=7,
              values=[1.0, -3.5, 0.0, 1.0])
    sh = struct.pack("<HHHII", 0, 4, 0, fp, 7)
    sp = sh + b"".join(f32(v) for v in st["values"])
    add("state", "STATE", 0xC2, 11, sp, fields=st)
    add("state_longer", "STATE", 0xC2, 11, sp + b"\0", fields=st, canonical=False)
    many = dict(st, values=[0.25] * 126, params_left=3)
    add("state_126", "STATE", 0xC2, 11,
        struct.pack("<HHHII", 0, 126, 3, fp, 7) + f32(0.25) * 126, fields=many)
    add("state_value_cut", "STATE", 0xC2, 11, sp[:-1], valid=False)
    add("state_127", "STATE", 0xC2, 11,
        struct.pack("<HHHII", 0, 127, 0, fp, 7) + bytes(4), valid=False)

    rev = struct.pack("<BBI", 0x3E, 4, 7)
    by_index = struct.pack("<BHI", 0, 1, fp) + f32(-3.5)
    by_id = b"\x01" + short_str("tone.ls_gain") + f32(-3.5)
    fi = dict(by_id=0, index=1, layout_fp=fp, value=-3.5)
    fd = dict(by_id=1, id="tone.ls_gain", value=-3.5)
    add("set_param_index", "SET_PARAM", 0x43, 13, by_index, fields=fi, flags=1)
    add("set_param_id", "SET_PARAM", 0x43, 14, by_id, fields=fd, flags=1)
    add("set_param_index_revision", "SET_PARAM", 0x43, 15, by_index + rev,
        fields=dict(fi, expected_revision=7), flags=1)
    for key, payload in (
            ("unknown_form", b"\x02" + by_index[1:]), ("short", by_index[:-1]),
            ("nan", by_index[:-4] + bytes.fromhex("0000c07f")),
            ("inf", by_id[:-4] + bytes.fromhex("000080ff")),
            ("empty_id", b"\x01\x00" + f32(1.0)), ("id_cut", by_id[:-6]),
            ("unknown_tag", by_index + tlv(0x3F, "x")), ("stray_byte", by_id + b"\0"),
            ("revision_twice", by_id + rev + rev)):
        add("set_param_" + key, "SET_PARAM", 0x43, 16, payload, valid=False, flags=1)

    ev = dict(index=1, value=-3.5, layout_fp=fp, state_revision=8, origin_session_id=1)
    evb = struct.pack("<H", 1) + f32(-3.5) + struct.pack("<III", fp, 8, 1)
    add("param", "PARAM", 0xC3, 20, evb, fields=ev)
    add("param_longer", "PARAM", 0xC3, 20, evb + b"\0", fields=ev, canonical=False)
    add("param_short", "PARAM", 0xC3, 20, evb[:-1], valid=False)
    return out


def live():
    out = []
    add = make_adder(out)
    rev = struct.pack("<BBI", 0x3E, 4, 7)

    def good(name, message, mtype, payload, fields, flags=0, canonical=True):
        add(name, message, mtype, 21, payload, fields=fields, flags=flags, canonical=canonical)

    def bad(name, message, mtype, payload, flags=0):
        add(name, message, mtype, 21, payload, valid=False, flags=flags)

    # ACK
    good("ack_ok", "ACK", 0xFE, bytes([13, 0]), dict(seq=13, result=0), flags=2)
    good("ack_stale_layout", "ACK", 0xFE, bytes([13, 9]), dict(seq=13, result=9), flags=2)
    good("ack_actual_rate", "ACK", 0xFE, bytes([14, 0, 0x3F, 1, 15]),
         dict(seq=14, result=0, actual_rate_hz=15), flags=2)
    bad("ack_short", "ACK", 0xFE, bytes([13]), flags=2)
    bad("ack_rate_size", "ACK", 0xFE, bytes([13, 0, 0x3F, 2, 1, 0]), flags=2)

    # bypass
    good("bypass_read", "BYPASS", 0x4C, b"", dict(is_write=0))
    good("bypass_on", "BYPASS", 0x4C, b"\x01", dict(is_write=1, on=1), flags=1)
    good("bypass_revision", "BYPASS", 0x4C, b"\x00" + rev,
         dict(is_write=1, on=0, expected_revision=7), flags=1)
    bad("bypass_value_2", "BYPASS", 0x4C, b"\x02")
    bad("bypass_unknown_tag", "BYPASS", 0x4C, b"\x01" + tlv(0x3F, "x"))
    f = dict(on=1, transitioning=1, state_revision=9, origin_session_id=1)
    p = struct.pack("<BBII", 1, 1, 9, 1)
    good("bypass_state", "BYPASS_STATE", 0xCC, p, f)
    bad("bypass_state_short", "BYPASS_STATE", 0xCC, p[:-1])

    # volume
    good("volume_read", "VOLUME_CMD", 0x48, b"", dict(is_write=0))
    w = dict(is_write=1, volume_cdb=-2050, mute=0, balance_db=-3)
    wp = struct.pack("<hBb", -2050, 0, -3)
    good("volume_write", "VOLUME_CMD", 0x48, wp, w, flags=1)
    good("volume_write_revision", "VOLUME_CMD", 0x48, wp + rev, dict(w, expected_revision=7), flags=1)
    bad("volume_short", "VOLUME_CMD", 0x48, wp[:3])
    bad("volume_mute_2", "VOLUME_CMD", 0x48, struct.pack("<hBb", 0, 2, 0))
    bad("volume_stray_byte", "VOLUME_CMD", 0x48, wp + b"\0")
    v = dict(volume_cdb=-32768, mute=1, balance_db=12, owner=2, state_revision=10,
             origin_session_id=0)
    vp = struct.pack("<hBbBII", -32768, 1, 12, 2, 10, 0)
    good("volume_state", "VOLUME_STATE", 0xC4, vp, v)
    bad("volume_state_short", "VOLUME_STATE", 0xC4, vp[:-1])

    # subscribe
    good("subscribe_levels", "SUBSCRIBE", 0x49, struct.pack("<HB", 1, 20),
         dict(streams_mask=1, rate_hz=20), flags=1)
    good("unsubscribe", "SUBSCRIBE", 0x49, struct.pack("<HB", 0, 0),
         dict(streams_mask=0, rate_hz=0), flags=1)
    sp = struct.pack("<HBIB", 0x41, 15, 0x11223344, 2) + b"\x05\x80"
    good("subscribe_block_meters", "SUBSCRIBE", 0x49, sp,
         dict(streams_mask=0x41, rate_hz=15, meters_fp=0x11223344, mask="0580"), flags=1)
    bad("subscribe_short", "SUBSCRIBE", 0x49, b"\x01\x00")
    bad("subscribe_extra", "SUBSCRIBE", 0x49, struct.pack("<HB", 1, 20) + b"\0")
    bad("subscribe_no_tail", "SUBSCRIBE", 0x49, struct.pack("<HB", 0x40, 20))
    bad("subscribe_mask_len_0", "SUBSCRIBE", 0x49, struct.pack("<HBIB", 0x40, 20, 1, 0))
    bad("subscribe_mask_len_33", "SUBSCRIBE", 0x49, struct.pack("<HBIB", 0x40, 20, 1, 33) + bytes(33))
    bad("subscribe_mask_cut", "SUBSCRIBE", 0x49, sp[:-1])

    # meter list
    good("get_meter_desc", "GET_METER_DESC", 0x5C, struct.pack("<HH", 0, 0),
         dict(first_index=0, max_count=0))
    gr = dict(index=0, slot=3, kind=2, value_type=0, min=0.0, max=24.0, id="limiter.gr_db", unit="dB")
    clips = dict(index=1, slot=3, kind=4, value_type=1, min=0.0, max=0.0, id="limiter.clips")

    def rec(r, tail=b""):
        return (struct.pack("<HHBB", r["index"], r["slot"], r["kind"], r["value_type"]) +
                f32(r["min"]) + f32(r["max"]) + short_str(r["id"]) +
                short_str(r.get("unit", "")) + bytes([len(tail)]) + tail)

    def head(count, first=0):
        return struct.pack("<HHHI", first, count, 0, 0x11223344)

    md = dict(first_index=0, meters_left=0, meters_fp=0x11223344, meters=[gr, clips])
    good("meter_desc", "METER_DESC", 0xD7, head(2) + rec(gr) + rec(clips), md)
    good("meter_desc_empty", "METER_DESC", 0xD7, head(0, 2), dict(md, first_index=2, meters=[]))
    good("meter_desc_record_tlv", "METER_DESC", 0xD7, head(1) + rec(gr, tlv(0x3F, "z")),
         dict(md, meters=[gr]), canonical=False)
    for key, payload in (("count_too_big", head(2) + rec(gr)),
                         ("empty_id", head(1) + rec(dict(gr, id=""))),
                         ("long_unit", head(1) + rec(dict(gr, unit="u" * 16))),
                         ("tlv_overrun", head(1) + rec(gr)[:-1] + b"\x03")):
        bad("meter_desc_" + key, "METER_DESC", 0xD7, payload)

    # meters
    levels = struct.pack("<hhhh", -300, -450, -1500, -32768)
    lv = dict(streams_mask=1, peak_l=-300, peak_r=-450, rms_l=-1500, rms_r=-32768)
    good("meters_levels", "METERS", 0xC6, struct.pack("<H", 1) + levels, lv)

    def pairs(fp, items):
        return struct.pack("<IB", fp, len(items)) + b"".join(struct.pack("<HI", i, b) for i, b in items)

    nan, six = 0x7FC00000, struct.unpack("<I", f32(6.5))[0]
    all_p = (struct.pack("<H", 0x61) + levels + pairs(0x0095B3D4, [(1, six)]) +
             pairs(0x11223344, [(0, nan), (1, 7)]))
    good("meters_all", "METERS", 0xC6, all_p,
         dict(lv, streams_mask=0x61, layout_fp=0x0095B3D4, effective=[dict(index=1, bits=six)],
              meters_fp=0x11223344, block=[dict(index=0, bits=nan), dict(index=1, bits=7)]))
    good("meters_future_stream", "METERS", 0xC6, struct.pack("<H", 0x81) + levels + b"\x01",
         dict(lv, streams_mask=0x81), canonical=False)
    bad("meters_levels_cut", "METERS", 0xC6, struct.pack("<H", 1) + levels[:-1])
    bad("meters_list_cut", "METERS", 0xC6, all_p[:-1])
    bad("meters_reserved_stream", "METERS", 0xC6, struct.pack("<H", 3) + levels)

    # load
    good("get_load", "GET_LOAD", 0x50, b"", {})
    bad("get_load_with_payload", "GET_LOAD", 0x50, b"\0")
    l = dict(flags=0, mean_cdeg=2150, peak_cdeg=4000, overload_count=2, window_ms=500)
    lp = struct.pack("<BHHIH", 0, 2150, 4000, 2, 500)
    good("load", "LOAD", 0xC8, lp, l)
    slots = [dict(slot=0, mean_cdeg=100, peak_cdeg=150), dict(slot=1, mean_cdeg=900, peak_cdeg=1200)]
    lsp = (struct.pack("<BHHIH", 1, 2150, 4000, 2, 500) + struct.pack("<IB", 0x0095B3D4, 2) +
           b"".join(struct.pack("<HHH", s["slot"], s["mean_cdeg"], s["peak_cdeg"]) for s in slots))
    good("load_slots", "LOAD", 0xC8, lsp, dict(l, flags=1, layout_fp=0x0095B3D4, slots=slots))
    bad("load_short", "LOAD", 0xC8, lp[:-1])
    bad("load_slots_cut", "LOAD", 0xC8, lsp[:-1])

    # EQ curve
    q = struct.pack("<HB", 1, 64)
    good("get_eq_curve", "GET_EQ_CURVE", 0x4E, q, dict(slot=1, n_points=64))
    bad("get_eq_curve_zero", "GET_EQ_CURVE", 0x4E, struct.pack("<HB", 1, 0))
    bad("get_eq_curve_129", "GET_EQ_CURVE", 0x4E, struct.pack("<HB", 1, 129))
    bad("get_eq_curve_long", "GET_EQ_CURVE", 0x4E, q + b"\0")
    pts = [-1200, 0, 350]
    cp = struct.pack("<HHHB", 1, 20, 20000, 3) + struct.pack("<hhh", *pts)
    good("eq_curve", "EQ_CURVE", 0xCA, cp,
         dict(slot=1, f_min_hz=20, f_max_hz=20000, points=pts))
    bad("eq_curve_cut", "EQ_CURVE", 0xCA, cp[:-1])

    # events and log
    def u32tlv(tag, value):
        return raw_tlv(tag, struct.pack("<I", value))

    good("event_booted", "EVENT", 0x89, b"\x04", dict(code=4))
    fmt = b"\x41" + u32tlv(0x32, 44100) + raw_tlv(0x33, b"\x20")
    good("event_format_changed", "EVENT", 0x89, fmt, dict(code=0x41, rate_hz=44100, slot_bits=32))
    rs = b"\x4a" + u32tlv(0x34, 12) + raw_tlv(0x35, b"\x01")
    good("event_state_resync", "EVENT", 0x89, rs, dict(code=0x4A, state_revision=12, reason=1))
    pid = bytes(range(16))
    good("event_preset_applied", "EVENT", 0x89,
         b"\x44" + raw_tlv(0x36, pid) + raw_tlv(0x37, struct.pack("<H", 2)),
         dict(code=0x44, preset_id=pid.hex(), skipped=2))
    good("event_unknown_tag", "EVENT", 0x89, b"\x04" + tlv(0x3F, "x"), dict(code=4), canonical=False)
    bad("event_empty", "EVENT", 0x89, b"")
    bad("event_rate_size", "EVENT", 0x89, b"\x41" + raw_tlv(0x32, b"\0\0"))
    bad("event_tlv_cut", "EVENT", 0x89, fmt[:-1])
    good("log", "LOG", 0x8A, b"\x02" + tlv(0x20, "i2s clock lost"),
         dict(level=2, text="i2s clock lost"))
    bad("log_empty", "LOG", 0x8A, b"")
    bad("log_tlv_cut", "LOG", 0x8A, b"\x01\x20\x05ab")
    return out


def control():
    out = []
    add = make_adder(out)
    rev = struct.pack("<BBI", 0x3E, 4, 7)

    def good(name, message, mtype, payload, fields, flags=0):
        add(name, message, mtype, 31, payload, fields=fields, flags=flags)

    def bad(name, message, mtype, payload):
        add(name, message, mtype, 31, payload, valid=False)

    # sessions
    cid = bytes(range(0xA0, 0xB0))

    def opening(role, name, version):
        return cid + bytes([role]) + short_str(name) + short_str(version) + struct.pack("<I", 0)

    sp = opening(2, "SB16remote", "0.1")
    good("session_open", "SESSION_OPEN", 0x53, sp,
         dict(client_id=cid.hex(), requested_role=2, name="SB16remote", version="0.1",
              client_capabilities=0), flags=1)
    bad("session_open_role_0", "SESSION_OPEN", 0x53, opening(0, "a", "1"))
    bad("session_open_role_4", "SESSION_OPEN", 0x53, opening(4, "a", "1"))
    bad("session_open_no_name", "SESSION_OPEN", 0x53, opening(1, "", "1"))
    bad("session_open_long_name", "SESSION_OPEN", 0x53, opening(1, "n" * 32, "1"))
    bad("session_open_long_version", "SESSION_OPEN", 0x53, opening(1, "a", "v" * 24))
    bad("session_open_short", "SESSION_OPEN", 0x53, sp[:-1])
    bad("session_open_extra", "SESSION_OPEN", 0x53, sp + b"\0")
    good("session_close", "SESSION_CLOSE", 0x54, b"", {}, flags=1)
    bad("session_close_with_payload", "SESSION_CLOSE", 0x54, b"\0")
    ip = struct.pack("<IBBBBI", 5, 2, 4, 10, 0, 0x12345678)
    good("session_info", "SESSION_INFO", 0xD2, ip,
         dict(session_id=5, granted_role=2, max_inflight=4, heartbeat_s=10, session_flags=0,
              boot_id=0x12345678))
    bad("session_info_short", "SESSION_INFO", 0xD2, ip[:-1])

    # Coordinator check boxes
    good("auto_read", "AUTO", 0x5A, b"", dict(is_write=0))
    ap = struct.pack("<IHH", 0x0095B3D4, 2, 10) + b"\x05\x02"
    af = dict(layout_fp=0x0095B3D4, first_index=2, count=10, mask="0502")
    good("auto_write", "AUTO", 0x5A, ap, dict(af, is_write=1), flags=1)
    bad("auto_count_0", "AUTO", 0x5A, struct.pack("<IHH", 1, 0, 0) + b"\0")
    bad("auto_mask_short", "AUTO", 0x5A, ap[:-1])
    bad("auto_mask_long", "AUTO", 0x5A, ap + b"\0")
    sp = ap + struct.pack("<II", 12, 5)
    good("auto_state", "AUTO_STATE", 0xD5, sp, dict(af, state_revision=12, origin_session_id=5))
    bad("auto_state_short", "AUTO_STATE", 0xD5, sp[:-1])

    # Coordinator switch
    good("coord_read", "COORDINATOR", 0x5B, b"", dict(is_write=0))
    good("coord_on", "COORDINATOR", 0x5B, b"\x01", dict(is_write=1, on=1), flags=1)
    good("coord_revision", "COORDINATOR", 0x5B, b"\x00" + rev,
         dict(is_write=1, on=0, expected_revision=7), flags=1)
    bad("coord_value_2", "COORDINATOR", 0x5B, b"\x02")
    cp = struct.pack("<BII", 1, 13, 0)
    good("coord_state", "COORD_STATE", 0xD6, cp,
         dict(on=1, state_revision=13, origin_session_id=0))
    bad("coord_state_short", "COORD_STATE", 0xD6, cp[:-1])

    # reset
    good("reset_factory", "RESET", 0x4B, struct.pack("<I", 0x1F), dict(mask=31), flags=1)
    good("reset_params_revision", "RESET", 0x4B, struct.pack("<I", 1) + rev,
         dict(mask=1, expected_revision=7), flags=1)
    bad("reset_mask_0", "RESET", 0x4B, struct.pack("<I", 0))
    bad("reset_unknown_bit", "RESET", 0x4B, struct.pack("<I", 0x20))
    bad("reset_short", "RESET", 0x4B, b"\x01\0\0")
    bad("reset_unknown_tag", "RESET", 0x4B, struct.pack("<I", 1) + tlv(0x30, "x"))

    # stream
    good("stream_start", "STREAM", 0x4A, b"\x01" + tlv(0x30, "radio-1"),
         dict(kind=1, station_id="radio-1"), flags=1)
    good("stream_stop", "STREAM", 0x4A, b"\x02", dict(kind=2), flags=1)
    bad("stream_kind_0", "STREAM", 0x4A, b"\x00")
    bad("stream_kind_4", "STREAM", 0x4A, b"\x04")
    bad("stream_long_station", "STREAM", 0x4A, b"\x01" + tlv(0x30, "s" * 64))
    bad("stream_expected_revision", "STREAM", 0x4A, b"\x01" + rev)
    bad("stream_two_stations", "STREAM", 0x4A, b"\x01" + tlv(0x30, "a") + tlv(0x30, "b"))

    # volume owner and format
    good("owner_read", "VOLUME_OWNER", 0x4D, b"", dict(is_write=0))
    good("owner_module", "VOLUME_OWNER", 0x4D, b"\x01", dict(is_write=1, owner=1), flags=1)
    bad("owner_3", "VOLUME_OWNER", 0x4D, b"\x03")
    bad("owner_long", "VOLUME_OWNER", 0x4D, b"\x01\x00")
    fp = struct.pack("<IBB", 44100, 32, 0)
    good("format", "FORMAT", 0xC5, fp, dict(rate_hz=44100, slot_bits=32, state=0))
    good("format_no_clocks", "FORMAT", 0xC5, struct.pack("<IBB", 0, 0, 1),
         dict(rate_hz=0, slot_bits=0, state=1))
    bad("format_short", "FORMAT", 0xC5, fp[:-1])
    return out


def presets():
    out = []
    add = make_adder(out)
    rev = struct.pack("<BBI", 0x3E, 4, 7)
    pid = bytes(range(0x10, 0x20))
    pid2 = bytes(range(0x20, 0x30))
    hid = pid.hex()

    def good(name, message, mtype, payload, fields, flags=0, canonical=True):
        add(name, message, mtype, 41, payload, fields=fields, flags=flags, canonical=canonical)

    def bad(name, message, mtype, payload):
        add(name, message, mtype, 41, payload, valid=False)

    # content (not a message: the vector's payload is the raw content)
    def record(kind, data):
        return struct.pack("<BH", kind, len(data)) + data

    block = record(1, short_str("tone") + b"\x01")
    param = record(2, short_str("tone.ls_gain") + f32(3.5))
    auto = record(3, short_str("tone.hs_gain"))
    coord = record(4, b"\x01")
    content = block + param + auto + coord
    records = [dict(type=1, name="tone", on=1), dict(type=2, name="tone.ls_gain", value=3.5),
               dict(type=3, name="tone.hs_gain"), dict(type=4, on=1)]

    def raw(name, payload, valid=True, fields=None, canonical=True):
        add(name, "PRESET_CONTENT", 0, 0, payload, valid=valid, fields=fields, canonical=canonical)

    raw("content", content, fields=dict(records=records))
    raw("content_empty", b"", fields={})
    raw("content_unknown_record", record(9, b"xyz") + coord,
        fields=dict(records=records[3:]), canonical=False)
    raw("content_header_cut", content + b"\x01\x00", valid=False)
    raw("content_record_cut", content[:-1], valid=False)
    raw("content_block_enabled_2", record(1, short_str("tone") + b"\x02"), valid=False)
    raw("content_block_long_name", record(1, short_str("n" * 32) + b"\x01"), valid=False)
    raw("content_param_nan", record(2, short_str("a.b") + struct.pack("<I", 0x7FC00000)), valid=False)
    raw("content_param_extra", record(2, short_str("a.b") + f32(1.0) + b"\0"), valid=False)
    raw("content_empty_id", record(3, short_str("")), valid=False)
    raw("content_coord_size", record(4, b"\x01\x00"), valid=False)

    # transfer
    crc = zlib.crc32(content)
    bp = pid + struct.pack("<HII", 1, len(content), crc) + short_str("Evening")
    good("preset_begin", "PRESET_BEGIN", 0x45, bp,
         dict(preset_id=hid, format_version=1, total_size=len(content), crc32=crc, name="Evening"),
         flags=1)
    bad("preset_begin_format_2", "PRESET_BEGIN", 0x45,
        pid + struct.pack("<HII", 2, 1, 0) + short_str("a"))
    bad("preset_begin_no_name", "PRESET_BEGIN", 0x45,
        pid + struct.pack("<HII", 1, 1, 0) + short_str(""))
    bad("preset_begin_long_name", "PRESET_BEGIN", 0x45,
        pid + struct.pack("<HII", 1, 1, 0) + short_str("n" * 32))
    bad("preset_begin_extra", "PRESET_BEGIN", 0x45, bp + b"\0")
    tp = struct.pack("<IH", 3, 510)
    good("preset_transfer", "PRESET_TRANSFER", 0xD8, tp, dict(transfer_id=3, max_chunk=510))
    bad("preset_transfer_zero", "PRESET_TRANSFER", 0xD8, struct.pack("<IH", 3, 0))
    bad("preset_transfer_511", "PRESET_TRANSFER", 0xD8, struct.pack("<IH", 3, 511))
    cp = struct.pack("<IIH", 3, 0, 4) + b"abcd"
    good("preset_chunk", "PRESET_CHUNK", 0x46, cp,
         dict(transfer_id=3, offset=0, data=b"abcd".hex()), flags=1)
    bad("preset_chunk_empty", "PRESET_CHUNK", 0x46, struct.pack("<IIH", 3, 0, 0))
    bad("preset_chunk_cut", "PRESET_CHUNK", 0x46, cp[:-1])
    bad("preset_chunk_extra", "PRESET_CHUNK", 0x46, cp + b"\0")
    good("preset_commit", "PRESET_COMMIT", 0x47, struct.pack("<II", 3, 0xCBF43926),
         dict(transfer_id=3, crc32=0xCBF43926), flags=1)
    bad("preset_commit_short", "PRESET_COMMIT", 0x47, struct.pack("<I", 3))

    # list
    good("preset_list_get", "PRESET_LIST_GET", 0x55, struct.pack("<HH", 0, 0),
         dict(first_index=0, max_count=0))
    head = struct.pack("<HHHIH", 0, 2, 0, 4096, 16)
    entries = pid + short_str("Evening") + pid2 + short_str("Night")
    lf = dict(first_index=0, left=0, max_size=4096, max_presets=16,
              presets=[dict(preset_id=hid, name="Evening"), dict(preset_id=pid2.hex(), name="Night")])
    good("preset_list", "PRESET_LIST", 0xD3, head + entries, lf)
    good("preset_list_empty", "PRESET_LIST", 0xD3, struct.pack("<HHHIH", 0, 0, 0, 4096, 16),
         dict(lf, presets=[]))
    bad("preset_list_count_too_big", "PRESET_LIST", 0xD3, head + pid + short_str("a"))
    bad("preset_list_no_name", "PRESET_LIST", 0xD3,
        struct.pack("<HHHIH", 0, 1, 0, 4096, 16) + pid + short_str("") + b"\0")

    # read, apply, delete
    good("preset_get", "PRESET_GET", 0x5D, pid + struct.pack("<I", 16),
         dict(preset_id=hid, offset=16))
    bad("preset_get_short", "PRESET_GET", 0x5D, pid)
    dp = pid + struct.pack("<II", 10, 6) + b"wxyz"
    good("preset_data", "PRESET_DATA", 0xD9, dp,
         dict(preset_id=hid, total_size=10, offset=6, data=b"wxyz".hex()))
    bad("preset_data_beyond_total", "PRESET_DATA", 0xD9, pid + struct.pack("<II", 9, 6) + b"wxyz")
    bad("preset_data_offset_beyond", "PRESET_DATA", 0xD9, pid + struct.pack("<II", 5, 6))
    good("preset_apply", "PRESET_APPLY", 0x56, pid, dict(preset_id=hid), flags=1)
    good("preset_apply_revision", "PRESET_APPLY", 0x56, pid + rev,
         dict(preset_id=hid, expected_revision=7), flags=1)
    bad("preset_apply_short", "PRESET_APPLY", 0x56, pid[:-1])
    bad("preset_apply_unknown_tag", "PRESET_APPLY", 0x56, pid + tlv(0x30, "x"))
    good("preset_delete", "PRESET_DELETE", 0x57, pid, dict(preset_id=hid), flags=1)
    bad("preset_delete_extra", "PRESET_DELETE", 0x57, pid + b"\0")
    return out


def spectrum_rc6():
    """Added after rc5: 64 spectrum bands (CAPS bit 30) in the old messages."""
    out = []
    add = make_adder(out)
    fixed = dict(kind=2, channel=2, encoding=2, flags=1, first_point=0)

    def answer(name, seq, capture_id, rate_hz, bands):
        data = struct.pack("<%dh" % len(bands), *bands)
        payload = struct.pack("<HBBBBIHHHH", capture_id, 2, 2, 2, 1, rate_hz,
                              len(bands), 0, len(bands), len(data)) + data
        fields = dict(fixed, capture_id=capture_id, rate_hz=rate_hz,
                      total_points=len(bands), point_count=len(bands))
        if data:
            fields["data"] = data.hex()
        add(name, "SCOPE", 0xC7, seq, payload, fields=fields)

    add("get_spectrum_bands", "GET_SCOPE", 0x58, 71, struct.pack("<BBH", 2, 2, 64),
        fields=dict(kind=2, channel=2, points=64))
    # Silence at both ends, a slope between them, one band above 0 dBFS.
    bands = [-14000] + [-2350 - 100 * i for i in range(62)] + [-14000]
    bands[36] = 125
    answer("spectrum_bands", 71, 1, 48000, bands)
    answer("spectrum_bands_empty", 72, 1, 0, [])
    return out


def presets_rc5():
    """Added after rc4: save mode, 0x5F section 2, store operations 3 and 4."""
    out = []
    add = make_adder(out)
    pid = bytes(range(0x10, 0x20))
    rid = bytes(range(0x20, 0x30))
    ids = dict(preset_id=pid.hex(), request_id=rid.hex())
    rev = struct.pack("<BBI", 0x3E, 4, 7)
    now, pause = b"\x44\x01\x01", b"\x44\x01\x00"
    rus = "Я" * 15  # 30 bytes

    def good(name, message, mtype, payload, fields, flags=1, canonical=True):
        add(name, message, mtype, 61, payload, fields=fields, flags=flags, canonical=canonical)

    def bad(name, message, mtype, payload):
        add(name, message, mtype, 61, payload, valid=False)

    sp = pid + rid + short_str("Evening")
    sf = dict(ids, name="Evening")
    save = ("PRESET_SAVE_CURRENT", 0x5E)
    good("save_current", *save, sp, sf)
    good("save_current_now", *save, sp + now, dict(sf, save_mode=1))
    good("save_current_in_pause", *save, sp + pause, dict(sf, save_mode=0))
    good("save_current_revision_now", *save, sp + rev + now,
         dict(sf, expected_revision=7, save_mode=1))
    good("save_current_now_revision", *save, sp + now + rev,
         dict(sf, expected_revision=7, save_mode=1), canonical=False)
    good("save_current_keep_name_now", *save, pid + rid + b"\0" + now, dict(ids, save_mode=1))
    bad("save_current_mode_2", *save, sp + b"\x44\x01\x02")
    bad("save_current_mode_twice", *save, sp + now + now)
    bad("save_current_mode_empty", *save, sp + b"\x44\x00")
    bad("save_current_mode_long", *save, sp + b"\x44\x02\x01\x00")
    bad("save_current_mode_cut", *save, sp + now[:-1])
    bad("save_current_unknown_tag", *save, sp + b"\x45\x01\x01")

    ext = ("EXTENSION", 0x5F)
    good("extension_unknown_section", *ext, b"\x09\x07xyz",
         dict(section=9, action=7, data=b"xyz".hex()))
    good("extension_unknown_action", *ext, b"\x02\x09", dict(section=2, action=9))
    bad("extension_cut", *ext, b"\x02")

    man = ("PRESET_MANAGE", 0x5F)
    rename, delete = b"\x02\x01" + pid + rid, b"\x02\x02" + pid + rid
    good("preset_rename", *man, rename + short_str("Evening"), dict(sf, action=1))
    good("preset_rename_now", *man, rename + short_str("Evening") + now,
         dict(sf, action=1, save_mode=1))
    good("preset_rename_31_bytes", *man, rename + short_str("n" * 31),
         dict(ids, action=1, name="n" * 31))
    good("preset_rename_15_russian", *man, rename + short_str(rus), dict(ids, action=1, name=rus))
    bad("preset_rename_32_bytes", *man, rename + b"\x20" + b"n" * 32)
    bad("preset_rename_empty", *man, rename + b"\0")
    bad("preset_rename_no_name", *man, rename)
    bad("preset_rename_name_cut", *man, rename + short_str("Evening")[:-1])
    bad("preset_rename_revision", *man, rename + short_str("Evening") + rev)
    bad("preset_rename_mode_2", *man, rename + short_str("Evening") + b"\x44\x01\x02")
    bad("preset_rename_zero_request", *man, b"\x02\x01" + pid + bytes(16) + short_str("a"))
    good("preset_delete_user", *man, delete, dict(ids, action=2))
    good("preset_delete_user_now", *man, delete + now, dict(ids, action=2, save_mode=1))
    bad("preset_delete_user_mode_twice", *man, delete + now + now)
    bad("preset_delete_user_cut", *man, delete[:-1])
    bad("preset_manage_other_section", *man, b"\x01\x02" + pid + rid)
    bad("preset_manage_other_action", *man, b"\x02\x03" + pid + rid)

    def status(op, phase, result):
        return (b"\x4b\x36\x10" + pid + b"\x40\x10" + rid +
                bytes([0x41, 1, op, 0x42, 1, phase, 0x43, 1, result]))

    ev = ("PRESET_STORE_STATUS", 0x89)
    for name, op, phase, result in (
            ("store_snapshot_saved", 1, 3, 0), ("store_selection_waits", 2, 2, 0),
            ("store_rename_saved", 3, 3, 0), ("store_delete_queued", 4, 1, 0),
            ("store_delete_failed", 4, 4, 4)):
        good(name, *ev, status(op, phase, result),
             dict(ids, operation=op, phase=phase, result=result), flags=0)
    bad("store_operation_0", *ev, status(0, 3, 0))
    bad("store_operation_5", *ev, status(5, 3, 0))
    bad("store_saved_with_error", *ev, status(3, 3, 4))

    # list whose LAST_JOB carries the new operations: no records, then the four TLVs
    slot = [bytes([i + 1]) + bytes([0x50 + i] * 16) for i in range(3)]
    slots = b"\x03" + b"".join(s + b"\x00" for s in slot)
    active = bytes(59)
    committed = b"\x03" + b"".join(bytes([i + 1]) + bytes(20) for i in range(3))
    for name, op in (("preset_list_job_rename", 3), ("preset_list_job_delete", 4)):
        job = bytes([op, 3, 0]) + rid + pid
        tail = b"".join(bytes([tag, len(d)]) + d for tag, d in
                        ((0x40, slots), (0x41, active), (0x42, job), (0x43, committed)))
        good(name, "PRESET_LIST", 0xD3, struct.pack("<HHHIH", 0, 0, 0, 4096, 6) + tail,
             dict(first_index=0, left=0, max_size=4096, max_presets=6), flags=0, canonical=False)
    return out


def final():
    out = []
    add = make_adder(out)

    def good(name, message, mtype, payload, fields, canonical=True):
        add(name, message, mtype, 51, payload, fields=fields, canonical=canonical)

    def bad(name, message, mtype, payload):
        add(name, message, mtype, 51, payload, valid=False)

    # diagnostics
    good("get_diagnostics", "GET_DIAGNOSTICS", 0x59, b"", {})
    bad("get_diagnostics_with_payload", "GET_DIAGNOSTICS", 0x59, b"\0")
    keys = ("uptime_s rx_frames_ok crc_errors length_errors overlong_errors escape_errors "
            "tx_dropped rx_overflows tx_overflows audio_overload_count free_heap_bytes "
            "min_free_heap_bytes last_process_us peak_process_us").split()
    values = [3600, 1000, 1, 2, 3, 4, 5, 6, 7, 8, 200000, 150000, 900, 0xFFFFFFFF]
    dp = struct.pack("<14I", *values)
    good("diagnostics", "DIAGNOSTICS", 0xD4, dp, dict(zip(keys, values)))
    good("diagnostics_longer", "DIAGNOSTICS", 0xD4, dp + b"\0\0\0\0", dict(zip(keys, values)),
         canonical=False)
    bad("diagnostics_short", "DIAGNOSTICS", 0xD4, dp[:-1])

    # scope
    def request(kind, channel, points):
        return struct.pack("<BBH", kind, channel, points)

    good("get_scope", "GET_SCOPE", 0x58, request(2, 2, 512), dict(kind=2, channel=2, points=512))
    good("get_scope_pair", "GET_SCOPE", 0x58, request(1, 3, 128),
         dict(kind=1, channel=3, points=128))
    bad("get_scope_kind_0", "GET_SCOPE", 0x58, request(0, 0, 1))
    bad("get_scope_kind_3", "GET_SCOPE", 0x58, request(3, 0, 1))
    bad("get_scope_channel_3", "GET_SCOPE", 0x58, request(1, 3, 1))
    bad("get_scope_pair_kind_2", "GET_SCOPE", 0x58, request(2, 3, 128))
    bad("get_scope_pair_odd_points", "GET_SCOPE", 0x58, request(1, 3, 127))
    bad("get_scope_channel_4", "GET_SCOPE", 0x58, request(1, 4, 128))
    bad("get_scope_zero_points", "GET_SCOPE", 0x58, request(1, 0, 0))
    bad("get_scope_1025_points", "GET_SCOPE", 0x58, request(1, 0, 1025))
    bad("get_scope_long", "GET_SCOPE", 0x58, request(1, 0, 1) + b"\0")

    def scope(encoding, total, first, count, data):
        return struct.pack("<HBBBBIHHHH", 9, 1, 0, encoding, 1, 44100, total, first, count,
                           len(data)) + data

    samples = struct.pack("<hhh", -32768, 0, 32767)
    base = dict(capture_id=9, kind=1, channel=0, encoding=1, flags=1, rate_hz=44100,
                total_points=5, first_point=2, point_count=3)
    good("scope", "SCOPE", 0xC7, scope(1, 5, 2, 3, samples), dict(base, data=samples.hex()))
    good("scope_unknown_encoding", "SCOPE", 0xC7, scope(9, 5, 2, 3, b"\x01"),
         dict(base, encoding=9, data="01"))
    bad("scope_data_cut", "SCOPE", 0xC7, scope(1, 5, 2, 3, samples)[:-1])
    bad("scope_data_len_wrong", "SCOPE", 0xC7, scope(1, 5, 2, 3, samples[:-2]))
    bad("scope_beyond_total", "SCOPE", 0xC7, scope(1, 4, 2, 3, samples))
    bad("scope_header_cut", "SCOPE", 0xC7, scope(1, 5, 2, 3, samples)[:17])

    def scope_ch(channel, encoding, total, first, count, data, capture_id=9, kind=1, rate_hz=44100):
        return struct.pack("<HBBBBIHHHH", capture_id, kind, channel, encoding, 1, rate_hz, total,
                           first, count, len(data)) + data

    pair_samples = struct.pack("<hhhh", -32768, 32767, 0, -1)
    base_pair = dict(capture_id=10, kind=1, channel=3, encoding=1, flags=1, rate_hz=2756,
                     total_points=4, first_point=0, point_count=4)
    good("scope_pair", "SCOPE", 0xC7, scope_ch(3, 1, 4, 0, 4, pair_samples, capture_id=10,
                                                rate_hz=2756),
         dict(base_pair, data=pair_samples.hex()))
    bad("scope_pair_odd_point_count", "SCOPE", 0xC7,
        scope_ch(3, 1, 4, 0, 3, pair_samples[:6], capture_id=10, rate_hz=2756))

    # jRadio
    good("jr_set_volume", "JR_SET_VOLUME", 0x08, bytes([127]), dict(volume=127))
    bad("jr_set_volume_128", "JR_SET_VOLUME", 0x08, bytes([128]))
    bad("jr_set_volume_long", "JR_SET_VOLUME", 0x08, bytes([1, 0]))
    bad("jr_set_volume_empty", "JR_SET_VOLUME", 0x08, b"")
    good("jr_volume", "JR_VOLUME", 0x85, bytes([0]), dict(volume=0))
    bad("jr_volume_128", "JR_VOLUME", 0x85, bytes([128]))
    ip = struct.pack("<IBB", 48000, 32, 2)
    good("jr_i2s_format", "JR_I2S_FORMAT", 0x09, ip, dict(rate_hz=48000, bits=32, channels=2))
    bad("jr_i2s_format_short", "JR_I2S_FORMAT", 0x09, ip[:-1])
    bad("jr_i2s_format_long", "JR_I2S_FORMAT", 0x09, ip + b"\0")
    lp = struct.pack("<HH", 32768, 12)
    good("jr_level", "JR_LEVEL", 0x8D, lp, dict(rms_l=32768, rms_r=12))
    bad("jr_level_short", "JR_LEVEL", 0x8D, lp[:-1])
    return out


def flatten(value, prefix=""):
    if isinstance(value, dict):
        for k, v in value.items():
            yield from flatten(v, prefix + k + ".")
    elif isinstance(value, list):
        for i, v in enumerate(value):
            yield from flatten(v, prefix + str(i) + ".")
    else:
        if isinstance(value, float):
            value = "%.9g" % value
        yield "%s=%s\n" % (prefix[:-1], value)


def render_json(vs):
    return json.dumps({"protocol": "1.0", "vectors": vs}, indent=1, ensure_ascii=False) + "\n"


def c_bytes(name, data):
    body = ", ".join("0x%02X" % b for b in data) or "0"
    return "static const uint8_t %s[] = { %s };\n" % (name, body)


def render_header(vs):
    s = ("/* SPDX-License-Identifier: MIT\n"
         " * Generated by tools/gen_vectors.py - do not edit. */\n"
         "typedef struct {\n"
         "    const char *name;\n    const char *message;\n"
         "    uint8_t type, flags, seq;\n"
         "    const uint8_t *payload;\n    size_t payload_len;\n"
         "    const uint8_t *frame;\n    size_t frame_len;\n"
         "    int valid, canonical;\n"
         "    const char *fields; /* \"key=value\\n\" lines, sorted bytewise */\n"
         "} vector;\n\n")
    rows = []
    for n, v in enumerate(vs):
        payload, wire = bytes.fromhex(v["payload"]), bytes.fromhex(v["frame"])
        s += c_bytes("p%d" % n, payload) + c_bytes("f%d" % n, wire)
        text = "".join(sorted(flatten(v["fields"]), key=lambda s: s.encode("utf-8")))
        lit = "".join("\\%03o" % b for b in text.encode("utf-8"))
        rows.append('    { "%s", "%s", %d, %d, %d, p%d, %d, f%d, %d, %d, %d, "%s" },\n' % (
            v["name"], v["message"], v["type"], v["flags"], v["seq"], n, len(payload),
            n, len(wire), v["valid"], v["canonical"], lit))
    return s + "\nstatic const vector vectors[] = {\n" + "".join(rows) + "};\n"


def main():
    sets = {"handshake": handshake(), "blocks": blocks(), "params": params(), "live": live(), "control": control(), "presets": presets(), "extras": final(), "presets_rc5": presets_rc5(), "spectrum_rc6": spectrum_rc6()}
    vs = [v for group in sets.values() for v in group]
    assert len({v["name"] for v in vs}) == len(vs)
    assert crc16(b"123456789") == 0x29B1
    files = {ROOT / "vectors" / (name + ".json"): render_json(group)
             for name, group in sets.items()}
    files[ROOT / "tests" / "vectors_data.h"] = render_header(vs)
    if "--check" in sys.argv:
        stale = [str(p) for p, text in files.items()
                 if not p.exists() or p.read_bytes() != text.encode("utf-8")]
        if stale:
            sys.exit("out of date: " + ", ".join(stale))
    else:
        for path, text in files.items():
            path.write_bytes(text.encode("utf-8"))
    print("%d vectors ok" % len(vs))


if __name__ == "__main__":
    main()
