#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build the golden vectors straight from docs/PROTOCOL.md (no C code involved).

Writes vectors/*.json (the reference set) and tests/vectors_data.h (the same
data for the C test).  --check verifies that all files are up to date.
"""
import json
import struct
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
    sets = {"handshake": handshake(), "blocks": blocks(), "params": params()}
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
