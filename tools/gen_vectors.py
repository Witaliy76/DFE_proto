#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build the golden vectors straight from docs/PROTOCOL.md (no C code involved).

Writes vectors/handshake.json (the reference set) and tests/vectors_data.h (the
same data for the C test).  --check verifies that both files are up to date.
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


def vectors():
    out = []

    def add(name, message, mtype, seq, payload, valid=True, fields=None,
            canonical=True, flags=0):
        out.append({
            "name": name, "message": message, "type": mtype, "flags": flags,
            "seq": seq, "payload": payload.hex(),
            "frame": frame(mtype, flags, seq, payload).hex(),
            "valid": valid, "canonical": valid and canonical,
            "fields": fields or {},
        })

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
         "    const char *fields; /* \"key=value\\n\" lines, sorted by key */\n"
         "} vector;\n\n")
    rows = []
    for n, v in enumerate(vs):
        payload, wire = bytes.fromhex(v["payload"]), bytes.fromhex(v["frame"])
        s += c_bytes("p%d" % n, payload) + c_bytes("f%d" % n, wire)
        text = "".join("%s=%s\n" % (k, v["fields"][k]) for k in sorted(v["fields"]))
        lit = "".join("\\%03o" % b for b in text.encode("utf-8"))
        rows.append('    { "%s", "%s", %d, %d, %d, p%d, %d, f%d, %d, %d, %d, "%s" },\n' % (
            v["name"], v["message"], v["type"], v["flags"], v["seq"], n, len(payload),
            n, len(wire), v["valid"], v["canonical"], lit))
    return s + "\nstatic const vector vectors[] = {\n" + "".join(rows) + "};\n"


def main():
    vs = vectors()
    assert crc16(b"123456789") == 0x29B1
    files = {ROOT / "vectors" / "handshake.json": render_json(vs),
             ROOT / "tests" / "vectors_data.h": render_header(vs)}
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
