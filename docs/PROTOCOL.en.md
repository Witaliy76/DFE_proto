# DFE Protocol v1.0

**Status:** v1.0.0-rc6 — release candidate for protocol v1.0.
Compared with rc5, spectrum bands (CAPS bit 30, §29), the extension section list and the I2S line (CAPS bit 31, §29.1) are added.
Compared with rc3, synchronized L/R SCOPE pair (`channel = 3`, CAPS bit 25 `SCOPE_PAIR`) is added. Independent of bit 17. Base message formats are unchanged.

This is a translation. The Russian text [PROTOCOL.md](PROTOCOL.md) is the primary one and prevails if they differ.

The communication protocol between a DSP module and whoever controls it (a remote on a computer or a sound source device). It is used to read and change parameters and to receive meter readings. Audio is not transmitted over it.

**General rules:** numbers are transmitted least significant byte first (little-endian), without alignment; strings are UTF-8 without a terminating zero; the data of one message takes no more than 520 bytes.

The word "host" in this text means whoever controls the module.

## Levels

> In plain words: the protocol is described in full, but it can be implemented in parts. Every module must support the base level. The rest is optional, and the module itself declares what it can do.

| What | Base level (mandatory) | Optional | Sections |
|---|---|---|---|
| Connection | PING/PONG, PROTOCOL_INFO, DEVICE_INFO, state_revision, implicit session | — | 1–4 |
| Sessions and permissions | — | explicit sessions, multiple remotes, roles, protection | 2, 30 |
| Capabilities and blocks | CAPS, BLOCK_DESC, SET_BLOCK, BLOCK_EVENT, block enable state survives a reboot | — | 5–7, 11 |
| Parameters | DESC (GROUP, ENUM_ITEMS), STATE, SET_PARAM, PARAM, layout_fp | LABEL, UNIT, UI_HINT, PRECISION, EXPECTED_REVISION | 8–10, 13 |
| Presets | on the remote side | storage in the module | 12, 26 |
| Frame and responses | frame, ACK 0–4 and 9 (STALE_LAYOUT) | the other ACK codes — together with their capabilities | 14, 15 |
| Audio | BYPASS, VOLUME | volume owner | 16, 17, 27 |
| Meters | SUBSCRIBE, METER_DESC, METERS: levels and block meters | effective values | 18–20 |
| Load and graphs | total load, EQ_CURVE | per-slot load, waveform and spectrum, diagnostics | 21, 22, 28, 29 |
| Events | EVENT, LOG | — | 23 |
| Other | — | Coordinator, reset, stream, format, additional compatibility messages | 24, 25, 27 |

Whether individual events are mandatory is specified in section 23. The versioning and extension rules (section 31) and the code registry (section 32) apply to all levels.

## 1. Connecting

> In plain words: the remote says hello, finds out which language the module speaks and what it can do, reads all the parameters, and only then asks for the meters to be shown.

### 1.1. Sequence

| Step | Host → module | Response | What the host learns |
|---|---|---|---|
| 1 | PING `0x0D` | PONG `0x8B` | whether the module is alive, DSP layer version |
| 2 | GET_PROTOCOL_INFO `0x52` | PROTOCOL_INFO `0xD1` | version, limits, its own session number |
| 3 | GET_DEVICE_INFO `0x51` | DEVICE_INFO `0xD0` | what the device is, `boot_id` |
| 4 | SESSION_OPEN `0x53` (only if declared) | ACK, SESSION_INFO `0xD2` | role and session number |
| 5 | DSP_GET_CAPS | DSP_CAPS | DSP capabilities |
| 6 | BLOCK_DESC, METER_DESC, DESC | their responses | blocks, meters, parameters |
| 7 | STATE, reading BYPASS and volume | their responses | current state |
| 8 | DSP_SUBSCRIBE | meter stream | meters |

When working over a serial port, the host must not turn on the DTR and RTS signals: this may cause the module to reboot.

### 1.2. PING / PONG

PING: empty payload. PONG, 5 bytes:
`u8 protocol | u8 fw_major | u8 fw_minor | u16 fw_build`.

- `protocol` = 3 for v1.0 (matches `dsp_proto_version`).
- A PONG alone is not enough to recognize a DFE module: the same PING exists in other protocols too. A DFE v1.0 module is one that has responded with PROTOCOL_INFO.

### 1.3. PROTOCOL_INFO

The request is empty. Response, 21 bytes:

| Offset | Field | Type | Meaning |
|---:|---|---|---|
| 0 | major | u8 | 1 |
| 1 | minor | u8 | 0 |
| 2 | patch | u8 | 0 |
| 3 | min_compatible_minor | u8 | 0 |
| 4 | max_payload | u16 | 520 |
| 6 | max_inflight | u8 | how many unanswered requests are allowed, at least 2 |
| 7 | transport_bits | u16 | 0 USB, 1 UART, 2 TCP, 3 BLE |
| 9 | protocol_feature_bits | u32 | table below |
| 13 | session_id | u32 | session number of this channel |
| 17 | state_revision | u32 | current state revision |

- `max_inflight` — how many host requests on this channel the module accepts at once without a response; the value is at least 2. The host does not keep more requests unanswered (section 4.1).
- `session_id` is not 0: zero in `origin_session_id` means a change that did not come from a host (section 2.1). The number belongs to the implicit session of this channel and does not change until the channel is lost (section 4.3). Numbers of different sessions are not repeated within one module boot (as in 2.2).

| Bit | Capability | Base level |
|---:|---|---|
| 0 | SESSION (explicit sessions) | no |
| 1 | MULTI_SESSION | no |
| 2 | MULTI_CONTROLLER | no |
| 3 | STATE_REVISION | **yes** |
| 4 | SECURITY_ROLES | no |
| 5 | DYNAMIC_UI_METADATA | no |
| 6 | EXPECTED_REVISION | no |

### 1.4. DEVICE_INFO

The request is empty. Response: 24 bytes, then TLV.

| Offset | Field | Type | Meaning |
|---:|---|---|---|
| 0 | device_id | 16 bytes | does not change on reboot or reflashing |
| 16 | boot_id | u32 | a new value on every boot |
| 20 | device_class | u8 | 0 not specified, 1 DSP module inserted into the audio path |
| 21 | max_sessions | u8 | |
| 22 | active_sessions | u8 | |
| 23 | flags | u8 | reserved, 0 |

TLV (the tags are valid only within this message):

| Tag | Name | Length, bytes | Mandatory |
|---|---|---|---|
| `0x34` | NAME | 1…31 | yes |
| `0x36` | FW_VERSION | 1…23 | yes |
| `0x38` | MODEL | 1…31 | no |
| `0x39` | HW_VERSION | 1…23 | no |
| `0x3A` | MANUFACTURER | 1…31 | no |
| `0x3B` | SERIAL_NUMBER | 1…31 | no |

The message is considered corrupted, and the host discards it entirely, if a mandatory field is missing, a field from this table is empty, longer than specified or arrived twice, or a TLV extends beyond the end of the message. The host skips unknown tags.

## 2. Sessions

> In plain words: a session is one connected remote. At the base level there is only one, and it opens by itself. Multiple remotes and access rights are optional capabilities.

### 2.1. Implicit session (mandatory)

- Each transport channel without SESSION_OPEN has an implicit session with control rights.
- `session_id` is assigned by the module; it is not 0 and arrives in PROTOCOL_INFO.
- `session_id = 0` in events means a change that did not come from a host: console, memory, automation.
- The module sends state change events (section 3) to a session only after that session's GET_PROTOCOL_INFO or SESSION_OPEN. A simple source device that does not make these requests does not receive extra frames.
- EVENT BOOTED is not a state change: the module sends it without waiting for these requests, when it notices that a host has connected (at the latest — after the first frame received from it). The host does not wait for BOOTED to start connecting.

### 2.2. Explicit session (optional, bit 0)

SESSION_OPEN, with WANT_ACK:
`client_id[16] | u8 requested_role | u8 name_len | name (1…31) | u8 ver_len | version (1…23) | u32 client_capabilities (reserved, 0)`.
Unknown role or wrong length — BAD_ARG. The module does not check `client_capabilities`.

SESSION_INFO, 12 bytes:
`u32 session_id | u8 granted_role | u8 max_inflight | u8 heartbeat_s | u8 session_flags (reserved, 0) | u32 boot_id`.

SESSION_CLOSE `0x54`: empty payload, response ACK.

| Role | Code | Can |
|---|---:|---|
| Observer | 1 | only read and receive meters |
| Controller | 2 | all of the above and change the audio |
| Admin | 3 | all of the above, device settings and preset storage |

- The module may grant a role lower than the requested one.
- `session_id` is unique within one boot.
- `heartbeat_s = 0` — no link check. Otherwise the host sends any frame (a PING is enough) at least once every `heartbeat_s`; after three missed intervals the module closes the session and removes its subscriptions.

## 3. State consistency

> In plain words: the module is the owner of the parameters. The remote does not consider its action done until the module has reported the new value. If a parameter was changed from somewhere other than this remote, the remote finds out too.

### 3.1. state_revision

u32. Equals 1 after boot. Increases by 1 on every actual change: a parameter value, a block's enable state (including by automation), bypass, volume/mute/balance, the Coordinator auto check boxes and switch, applying a preset (rules below).

Does not increase: repeating the same value, meters, `effective`, the end of a bypass transition. One change visible in two messages (PARAM and VOLUME) increases the revision once.

**Applying a preset** (command `0x56`, section 26, or on the device itself) is a single operation on the state, however many parameters, blocks and check boxes it changes:

- If the apply changed at least one value, `state_revision` increases by exactly 1 for the whole apply, not for each parameter.
- If nothing changed (everything the preset sets is already so), the revision stays the same.
- Every successful apply, including one that changed nothing, ends with exactly one STATE_RESYNC with reason 3 (section 3.3). Its `state_revision` is the revision after the apply.
- The module publishes no intermediate events of the apply: no PARAM, no BLOCK_EVENT, no Coordinator events for individual fields. Only STATE_RESYNC (and PRESET_APPLIED, section 26) reports the apply.

A preset on the remote side (section 12) is applied with ordinary commands; each of them changes the revision under the general rules, as a separate change.

### 3.2. Events

- A change is sent to all sessions that receive events (section 2.1), including its author. The event contains `state_revision` and `origin_session_id`.
- Frequent changes of one parameter may be merged (no more often than once per 20 ms), but the event carries the value at the moment of sending, and the last value always arrives: if the parameter changed before 20 ms had passed since the sent event, the module must send another one with the current value once that time has elapsed. The same applies to block events.
- State events are not dropped. Meters may be dropped.
- Read responses and events go into the channel in the order in which the module read and changed the state. The host applies them as they arrive: a later frame is newer.
- The host does not discard a paged read if the revision changed between pages: otherwise, while a slider is being moved, the read might never finish.

### 3.3. "Re-read the state"

If the module could not keep all the events (queue overflow) or a lot changed at once (reset, a preset on the device), it sends EVENT `0x89` with code `0x4A STATE_RESYNC`:

| Tag (inside EVENT) | Value |
|---|---|
| `0x34` | u32 state_revision |
| `0x35` | u8 reason: 1 overflow, 2 mass change, 3 preset |

Reason 3 — every successful preset apply, including one that did not change the state: one event per apply (section 3.1).

The host re-reads BLOCK_DESC, STATE, bypass, volume and the Coordinator state.

DSP_SET_VOLUME `0x48` with an empty payload — read the volume, response DSP_VOLUME.

When the layout changes, the module sends EVENT `0x48 DSP_LAYOUT_CHANGED`: the host forgets all indexes and repeats steps 5–8.

## 4. Requests, retries, connection loss

> In plain words: if a response gets lost, the remote asks again. After a cable disconnect or a reboot, it reads everything again and does not resend old commands on its own.

### 4.1. Requests

- No more than one outstanding request of each type and no more than `max_inflight` in total. DESC and STATE may be read in parallel.
- Exception for `0x58` on devices with CAPS bit 30 (since rc6, §29): one outstanding request per `kind`, within the same total `max_inflight`. The host tells the responses apart by `seq`; their order is not promised.
- A GET request is answered with its own message. A successful GET with WANT_ACK — the response message and ACK OK. An error — only the corresponding ACK with the error code, without the response message. The host matches an ACK to its request by `seq` (section 15).

### 4.2. Retries

- The host waits 500 ms for a response and makes no more than two retries with the same `seq` and content.
- A module that has commands which must not be executed twice (preset transfer) remembers the last 8 commands per session for 2 s. If the type, `seq` and content match, it repeats the previous ACK and does not execute the command. If anything at all differs, it is a new command.
- Value-setting commands can simply be executed again.
- The base level has no commands that must not be executed twice, so retry memory is not required there.

### 4.3. Connection loss and reboot

- When the channel is lost, the module closes the session and removes the subscriptions. Audio and parameters do not change.
- After reconnecting, the host goes through section 1 again and does not keep parameter and meter indexes.
- The host detects a reboot by a new `boot_id`. EVENT BOOTED also arrives on an ordinary connection, so by itself it does not prove a reboot.
- The following are retained after a reboot: parameters, volume, block enable state (for slots with PERSISTED = 1), the Coordinator auto check boxes and switch. The global bypass is not retained.
- **D-136 clarification for devices advertising PRESET_CAPTURE_PERSIST (CAPS bit 24):** DSP parameters/ENABLED/Coordinator are restored from the last explicitly saved active preset; subsequent SET_PARAM changes remain RAM-only. Volume/balance and `out.night_*` (§26.2) keep the device's separate persistence policy. If the selected active preset was still pending a safe NVS window when power was lost, the previous durably selected preset may be restored. Other devices retain the previous policy.

## 5. Device model

> In plain words: inside the module there is a chain of blocks, and each block has its own parameters. The module itself tells the remote what it has, so a new block appears on the remote without changing the protocol.

Device → chain → slots (positions in the chain) → parameters.

- **Slot name** — a specific position, for example `tone`. **type_id** — the block type, for example `dfe.eq`. The name is not a type.
- **Full parameter id** — `<slot>.<id>`, up to 63 bytes. Presets and everything stored long-term keep only names and full ids.
- The **index** of a slot or parameter is valid only in the current connection and with the same `layout_fp`.
- The last slot is the output stage `out` (type_id `out`): it is not a block and cannot be disabled.

## 6. DSP_CAPS — what the module can do

Request `0x40` is empty. Response `0xC0`:

| Offset | Field | Type |
|---:|---|---|
| 0 | dsp_proto_version | u8, = 3 |
| 1 | layout_fp | u32 |
| 5 | param_count | u16 |
| 7 | slot_count | u16, including `out` |
| 9 | feature_bits | u32 |
| 13 | max_rate_hz | u32 |
| 17 | slot_bits_mask | u8: bit 0 — 16 bits, bit 1 — 32 bits |
| 18 | TLV | `0x34` NAME (1…31), `0x35` CORE_VERSION (1…23), `0x36` FW_VERSION (1…23) |

All three TLVs are mandatory in every CAPS and in the first DESC frame. If a TLV is missing, its value is empty or too long, the TLV arrived twice or extends beyond the end of the message — this is a firmware defect, and the host considers the frame corrupted.

### 6.1. feature_bits

A bit means "this build can do this". The host looks at the bits, not at the version number; it ignores unknown ones. A request whose bit is not declared: with WANT_ACK — UNSUPPORTED, otherwise silence.

| Bit | Capability | Bit | Capability |
|---:|---|---:|---|
| 0 | EQ_CURVE | 12 | COORD_AUTO |
| 1 | STATE | 13 | EFFECTIVE_METER |
| 2 | SET_BY_ID | 14 | BLOCK_EVENT |
| 3 | PARAM_EVENT | 15 | PRESET_STORAGE |
| 4 | ENUM_ITEMS | 16 | DIAGNOSTICS |
| 5 | METERS | 17 | SCOPE |
| 6 | BLOCK_DESC | 18 | RESET |
| 7 | SET_BLOCK | 19 | STREAM |
| 8 | BYPASS_RW | 20 | VOLUME_OWNER |
| 9 | reserved | 21 | FORMAT |
| 10 | LOAD | 22 | LEVEL |
| 11 | LOAD_SLOTS | 23 | METER_DESC |
| — | — | 24 | PRESET_CAPTURE_PERSIST (D-136, optional; requires bit 15) |
| — | — | 25 | SCOPE_PAIR |
| — | — | 26 | PRESET_MANAGE (since rc5, §26.2; requires bit 24) |
| — | — | 27 | PRESET_SAVE_NOW (since rc5, §26.2; requires bit 24) |
| — | — | 30 | SPECTRUM_BANDS (since rc6, §29) |
| — | — | 31 | EXT_SECTIONS (since rc6, §29.1) |

Base level — bits 0–8, 10, 14, 23.

A device without bit 17 accepts only the SCOPE requests allowed by bits 25 and 30; these bits are independent of each other and of bit 17:

- bit 25: `kind = 1` and `channel = 3`;
- bit 30 (since rc6): exactly `kind = 2`, `channel = 2`, `points = 64`.

For other otherwise-valid SCOPE requests it replies UNSUPPORTED with WANT_ACK, otherwise silence.

## 7. Block list

Request `0x4F`: `u16 first_index | u16 max_count` (0 — as many as fit).

Response `0xCB`, 14-byte header:
`u16 first_index | u16 count | u16 slots_left | u32 layout_fp | u32 state_revision`.

Slot record:
`u16 slot | u8 flags | u8 name_len | name (1…31) | u8 type_len | type_id (1…31) | u8 tlv_len | TLV`.

`tlv_len` — room for future fields without changing the format. In version 1.0 it equals 0. The host skips unknown TLVs.

The host discards the frame entirely if there are fewer records than `count`, the name or `type_id` is empty or longer than 31 bytes, or `tlv_len` or a TLV goes out of bounds.

| flags bit | Name | Meaning |
|---:|---|---|
| 0 | IS_BLOCK | this is a block |
| 1 | PRESENT | a block is present in the slot |
| 2 | ENABLED | enabled by the user |
| 3 | CAN_DISABLE | can be disabled |
| 4 | AUTO_OFF | disabled by automation |
| 5 | PERSISTED | enable state is retained after a reboot |
| 6–7 | reserved | 0 |

- A block is operating if ENABLED = 1 and AUTO_OFF = 0.
- Slots with PRESENT = 0 are transmitted; they have CAN_DISABLE = 0.
- Whether a block can be disabled is decided by the firmware, which declares it with the CAN_DISABLE flag; the host looks at the flag, not at the slot name or type. For blocks without which the output is left unprotected (usually the limiter), the firmware sets CAN_DISABLE = 0. For `out` it is always 0.
- PERSISTED = 1 — the firmware actually stores the enable state of this slot. A module with persistent memory stores the enable state of all blocks that can be disabled; a module without it sends PERSISTED = 0, and disabling remains in effect until a reboot.
- The stored value belongs to the slot name, not to the index. If there is no such slot after a reboot or it can no longer be disabled, the value is not applied; whether to keep storing it is up to the firmware.
- `first_index > slot_count` — BAD_ARG. A name that is too long is a firmware defect: FAILED and LOG ERROR.

## 8. Parameter descriptions

Request `0x41`: `u16 first_index | u16 max_count` (0 — as many as fit).

Response `0xC1`: `u16 first_index | u16 count | u16 params_left | u32 layout_fp`, then records; in the first frame (`first_index = 0`), the three identity TLVs from section 6 follow the records.

Record:

| Field | Type |
|---|---|
| index | u16 |
| slot | u16 |
| type | u8: 0 FLOAT, 1 INT, 2 BOOL, 3 ENUM |
| scale | u8: 0 LIN, 1 LOG |
| flags | u8 |
| value_size | u8, = 4 |
| min, max, def, step | 4 × f32; step 0 — not set |
| smooth_ms | f32 |
| id_len, id | u8 + 1…63 bytes |
| tlv_len | u8, always present |
| TLV | exactly tlv_len bytes |

Flags: 0 ADVANCED, 1 READ_ONLY, 2 REQUIRES_RESTART, 3 HIDDEN, 4 VOLATILE, 5 AUTO_CAPABLE (the parameter can have a Coordinator auto check box), 6–7 reserved.

- REQUIRES_RESTART — a new value takes effect after the module reboots.
- VOLATILE — the value is not retained after a reboot; the remote does not include such a parameter in presets.

| Tag | Name | Value, bytes | Base level |
|---|---|---|---|
| `0x37` | LABEL | up to 31 | no |
| `0x38` | ENUM_ITEMS | up to 128: `u8 n`, then n × (`u8 len` + text), n ≤ 16 | yes; mandatory for ENUM |
| `0x39` | GROUP | up to 39 | yes |
| `0x3A` | UNIT | up to 15 | no |
| `0x3C` | UI_HINT | 2: `u8 widget` (0 AUTO, 1 SLIDER, 2 NUMBER, 3 SWITCH, 4 SELECT, 5 READ_ONLY), `u8 flags` (0) | no |
| `0x3D` | PRECISION | 1: digits after the decimal point, 0…6 | no |

Rules:
- A record is not split or truncated. The worst case is 321 bytes, and it fits in the first frame (427 bytes are available for records there). A record longer than a frame is a firmware defect: LOG ERROR and ACK FAILED.
- The host discards the whole frame and repeats the request if there are fewer records than `count`; `value_size` is not 4; the id is empty or longer than 63 bytes; `tlv_len` or a TLV goes out of bounds; a known TLV has the wrong length or is repeated; an ENUM has no `ENUM_ITEMS` or the list in it does not add up in length; the first frame lacks any of the three identity TLVs.
- `count` is not computed in advance; read while `params_left ≠ 0`.
- `layout_fp` does not match CAPS — start over from CAPS.
- `first_index > param_count` — BAD_ARG.

## 9. Parameter values

Request `0x42`: same as `0x41`.
Response `0xC2`, 14-byte header: `u16 first_index | u16 count | u16 params_left | u32 layout_fp | u32 state_revision`, then `count × f32`. No more than 126 values per frame.

The values are those set by the user (target values), not smoothed.

## 10. Changing a parameter

> In plain words: the remote can refer to a parameter by index (fast, when a slider is being moved) or by full name (reliable, for presets).

`0x43`: the form is determined by the first byte, not by the length.

| Form | Payload |
|---|---|
| by index | `u8 0 \| u16 index \| u32 layout_fp \| f32 value \| TLV` |
| by id | `u8 1 \| u8 id_len \| id \| f32 value \| TLV` |

TLV: only `0x3E EXPECTED_REVISION` (u32), no more than one. If protocol bit 6 is not declared, a command with a valid `0x3E` TLV gets UNSUPPORTED. The same applies to `| TLV` in all other host commands except `0x4A`. A TLV not allowed for the command, a repeated TLV and a TLV of the wrong length (including `0x3E`) — BAD_ARG, whether bit 6 is declared or not.

| Case | Result |
|---|---|
| value out of range | clamped to the limit, ACK OK |
| NaN or Inf; unknown index or id; internal or READ_ONLY parameter; wrong length; extraneous TLV | BAD_ARG |
| `layout_fp` does not match (by-index form) | STALE_LAYOUT (9) |
| revision does not match | CONFLICT (6) |
| module not ready (both forms); restoring from memory in progress (by-index form only) | BUSY |

### 10.1. DSP_PARAM

`0xC3`, 18 bytes: `u16 index | f32 value | u32 layout_fp | u32 state_revision | u32 origin_session_id`.

- Sent to everyone after every change, from any source. First the ACK, then the event.
- No more often than once per 20 ms per parameter.
- If the value had to be clamped to the limit, the author receives the event even if the parameter itself did not change.

## 11. Enabling and disabling a block

`0x44`: `u16 slot | u8 enabled | u32 layout_fp | TLV` (the same EXPECTED_REVISION). `layout_fp` protects the slot index the same way as the parameter index.

- BAD_ARG: wrong length, `enabled` is neither 0 nor 1, unknown slot, PRESENT = 0, CAN_DISABLE = 0 (for either value of `enabled`).
- The transition is smooth (20 ms). The block's parameters are not reset.
- While AUTO_OFF is in effect, ENABLED can be changed; the block will start operating when the automation releases it.

Event `0xCD`, 15 bytes: `u16 slot | u8 flags | u32 layout_fp | u32 state_revision | u32 origin_session_id`.
Instead of `enabled`, the flags byte from section 7 is transmitted. No more often than once per 20 ms per slot.

## 12. Preset on the remote side

A preset stores the block enable states by slot name, values by full id, the Coordinator auto check boxes and its switch. It is applied with ordinary commands: on BUSY the host waits; at least 20 ms between commands. Whatever is missing in the module, the remote skips and shows as a list. The remote neither writes `out.night_*` to a preset nor sends them when applying one (since rc5).

## 13. layout_fp fingerprint

FNV-1a 32 over a byte stream: for each slot in chain order (`out` last) — the slot name and `0x00`, then the full ids of its parameters, each followed by `0x00`. Internal parameters are skipped.

- Internal parameter: the part of the id after the first dot starts with `_`. Such parameters are absent from DESC, STATE, `param_count` and the fingerprint; indexes have no gaps.
- Ranges, types, labels, values and block enable states are not part of the fingerprint. The host reads DESC in every connection.
- Reference: `mono` (`mode`), `tone` (`ls_gain`, `hs_gain`), `out` (`norm_on`) — 62 bytes, `0x0095B3D4`.
- Empty chain — `0x811C9DC5`.

## 14. Frame

> In plain words: each message is wrapped in an "envelope" with start and end markers and a checksum. A damaged envelope is thrown away.

`0xC0 | type u8 | flags u8 | seq u8 | len u16 LE | payload | crc16 LE | 0xC0`

- SLIP: inside a frame `0xC0` → `DB DC`, `0xDB` → `DB DD`.
- CRC-16/CCITT-FALSE (0x1021, initial 0xFFFF, no reflection, xorout 0) over `type…payload`; for "123456789" — `0x29B1`.
- payload up to 520 bytes; frame up to 527; on the wire up to 1056.
- flags: bit 0 WANT_ACK, bit 1 IS_ACK, the rest 0.
- seq — the sender's own counter; 255 is followed by 0.
- Wrong CRC, length or escaping: the frame is discarded entirely, reception resynchronizes from the next `0xC0`.
- The protocol is the same for USB and UART (921600 8N1). Audio is not transmitted, and neither is executable code.
- Unknown type: with WANT_ACK — UNSUPPORTED, otherwise silence.

## 15. ACK

Type `0xFE`, flag IS_ACK: `u8 request seq | u8 result | TLV`. The host matches the ACK by the `seq` in the payload.

| Code | Result | Base level |
|---:|---|---|
| 0 | OK | yes |
| 1 | BAD_ARG | yes |
| 2 | BUSY | yes |
| 3 | UNSUPPORTED | yes |
| 4 | FAILED | yes |
| 5 | UNAUTHORIZED | optional |
| 6 | CONFLICT | optional |
| 7 | NOT_FOUND | optional |
| 8 | RATE_LIMITED | optional |
| 9 | STALE_LAYOUT | yes |
| 10 | TOO_LARGE | optional |
| 11 | INTERNAL | optional |

The host treats an unknown code as FAILED. TLV inside ACK: `0x3F ACTUAL_RATE_HZ` (u8).

## 16. Bypass

> In plain words: "as it was" — all processing is turned off, including the limiter. The sound may get louder. After a reboot, processing is on again.

- The whole chain is bypassed, including the limiter and the output stage processing. Volume, mute, balance, soft start and dither remain.
- Not retained after a reboot.

Command `0x4C`:
- empty payload — read;
- `u8 on (0/1) | TLV` — write (TLV: only EXPECTED_REVISION, section 10).

State `0xCC`, 10 bytes: `u8 on | u8 transitioning | u32 state_revision | u32 origin_session_id`.

- `on` — the set value; it changes immediately after a write.
- `transitioning = 1` while the audio may still not match `on`: a smooth transition is in progress or it is waiting for audio processing. `0` — the transition is complete.
- The module may also keep 1 while other smooth transitions are in progress (for example, enabling a block).
- Without input audio, the transition may not finish until audio appears; the host does not consider this an error.

After every write, including a repeated one: ACK (if requested), immediately `0xCC`, and, mandatorily, `0xCC` with `transitioning = 0` after the transition ends. If the first one already has 0, the second one is not needed. The same applies to a change not made from this remote. On a read — ACK (if requested) and `0xCC`.

## 17. Volume

Command `0x48`:
- empty payload — read;
- `i16 volume_cdb | u8 mute | i8 balance_db | TLV` — write. Volume in hundredths of a dB, balance in whole dB; the module limits the range itself. `mute` — 0 or 1, otherwise BAD_ARG.

State `0xC4`, 13 bytes: `i16 volume_cdb | u8 mute | i8 balance_db | u8 owner | u32 state_revision | u32 origin_session_id`.

- owner: 0 shared (module and host), 1 module, 2 host.
- The author of a write always receives `0xC4`, the others — on a change.
- A volume change produces `0xC4`. If the parameter list contains `out.*` parameters reflecting the changed value, the module also sends DSP_PARAM for them, with the same revision; if there are no such parameters — only `0xC4`.

## 18. Meter subscription

> In plain words: the remote says what to show and how often.

`0x49`: `u16 streams_mask | u8 rate_hz`, and if bit 6 is set, followed by `u32 meters_fp | u8 mask_len (1…32) | mask`.
In `mask`, the least significant bit of the first byte is meter 0.

| Bit | Stream | Base level |
|---:|---|---|
| 0 | LEVELS — output levels | yes |
| 1–4 | reserved | — |
| 5 | EFFECTIVE — effective values (Coordinator) | optional |
| 6 | BLOCK_METERS — block meters | yes |

- Each subscription replaces the previous one; each session has its own.
- `streams_mask = 0`, `rate_hz = 0` or no known bits left — unsubscribe.
- `rate_hz` 1…30, a larger value is capped. If the module capped it even further, it reports this in the ACK.
- Shorter than 3 bytes or an invalid tail — BAD_ARG; a non-matching `meters_fp` — STALE_LAYOUT.
- Order after subscribing: ACK → volume `0xC4` → EVENT FORMAT_CHANGED (if the format is known) → meters. On unsubscribe, only ACK.

## 19. Meter list

> In plain words: the module lists which meters each block has. A new block brings its own without changing the protocol.

Request `0x5C`: `u16 first_index | u16 max_count` (0 — as many as fit).
Response `0xD7`: `u16 first_index | u16 count | u16 meters_left | u32 meters_fp`, then records.

Record: `u16 index | u16 slot | u8 kind | u8 value_type | f32 min | f32 max | u8 id_len | id (1…63) | u8 unit_len | unit (0…15) | u8 tlv_len | TLV`.

- kind: 0 generic, 1 level, 2 reduction, 3 gain, 4 counter, 5 flag. The host treats an unknown kind as generic; the module sends 0 if it does not know.
- value_type: 0 f32, 1 u32.
- The id is full: `<slot>.<id>`. Internal meters (`_` after the dot) are not transmitted.
- `meters_fp` — FNV-1a 32 over all ids in index order, each followed by `0x00`. Indexes are valid only within a connection.
- `first_index` greater than the number of meters — BAD_ARG.
- The host discards the frame if there are fewer records than `count`, the id is empty or longer than 63 bytes, `unit` is longer than 15 bytes, or `tlv_len` or a TLV goes out of bounds.

### 19.1. Stable meter ids (rc2)

> In plain words: the meters the remote needs have names that are the same in every firmware, so a widget is drawn by name, not by index.

Meter indexes are valid only within a session (§19), the names are permanent. There is no separate stream for AGC2, multiband, limiter or LUFS and there will not be one: all of them arrive in BLOCK_METERS (bit 6), each under its own id. EFFECTIVE (bit 5) stays the stream of effective parameter values, bits 1–4 are reserved (§18, §20).

The table below fixes the ids of the v1.0 reference module chain (`tone`, `agc2`, `multiband`, `limiter`, `out`). The permanent part is the full id; `kind`, `unit`, `min`, `max` and `value_type` are still declared by the module in METER_DESC (§19), and its values prevail. The table gives them as expected values: the remote builds a widget by id and does not have to check `kind`. Values are f32 per §20 (NaN — no data), except the u32 counter.

| Full id | kind | unit | min…max | Meaning |
|---|---|---:|---|---|
| `agc2.gain_low_db` | 3 gain | dB | −18…18 | applied low-band gain |
| `agc2.gain_high_db` | 3 gain | dB | −18…18 | applied high-band gain |
| `agc2.gain_s_low_db` | 3 gain | dB | −18…18 | low-band gain in M/S mode |
| `agc2.gain_s_high_db` | 3 gain | dB | −18…18 | high-band gain in M/S mode |
| `multiband.in_1_db` … `multiband.in_6_db` | 1 level | dBFS | −120…0 | band N input |
| `multiband.out_1_db` … `multiband.out_6_db` | 1 level | dBFS | −120…0 | band N output |
| `multiband.gr_1_db` … `multiband.gr_6_db` | 2 reduction | dB | −24…0 | band N gain reduction |
| `limiter.gr_db` | 2 reduction | dB | −60…0 | limiter gain reduction |
| `limiter.safety_clips` | 4 counter | — | — | the limiter's internal counter, f32: for display only, not for counting |
| `limiter.clips_total` | 4 counter | — | — | clips since boot, u32 per §20 — the one the widget uses |
| `out.lufs_m` | 0 generic | LUFS | −120…0 | momentary loudness, 400 ms |
| `out.lufs_s` | 0 generic | LUFS | −120…0 | short-term loudness, 3 s |
| `out.lufs_station` | 0 generic | LUFS | −120…0 | station estimate |
| `out.station_valid` | 5 flag | — | 0…1 | the station estimate is valid |

- Multiband: the number of bands depends on the `quality` parameter (eco 3, normal 4, hq 6), while the meter list is always 18 and does not change with quality. Bands above the current count are transmitted neutral: input and output −120, reduction 0 — the remote draws them empty instead of losing the widget.
- The counter `limiter.clips_total` is declared with `value_type` = 1 (u32) and follows §20: differences modulo 2³², the base is the first value after subscribing or a new `boot_id`. The firmware counts it since boot, not the block: it is announced in the meter list of the `limiter` slot next to the block's own meters, so that a widget finds it by full id.
- `limiter.safety_clips` is the block's internal counter, it goes as f32 (`value_type` = 0) and is **not** declared as u32. On the ESP32-S3 the float mantissa stops resolving +1 past 2²⁴, so differences cannot be counted from it; the value is fit for display only. For a clip widget the remote uses `limiter.clips_total`.
- LUFS Integrated (I, integrated over a broadcast) is not transmitted in v1.0: only momentary, short-term and the station estimate exist. A widget must not present the station estimate as I.
- The part of an id after the dot is permanent; the slot name is a position in the chain (§5). If the firmware named the slot differently, the full id is different: the remote finds a meter by the slot's type_id from BLOCK_DESC (§7) and by the full id, not by index.
- The `out.norm_*` and `out.night_gain_db` meters are not fixed by this table: their names may still change before v1.0.0.

## 20. Meters

`0xC6`: `u16 streams_mask`, then data in ascending bit order. No ACK is required; the frame may be skipped.

| Bit | Data |
|---:|---|
| 0 | `i16 peak_L, peak_R, rms_L, rms_R`, hundredths of dBFS; silence `-32768` |
| 5 | `u32 layout_fp \| u8 count \| count × (u16 parameter index \| f32)` |
| 6 | `u32 meters_fp \| u8 count \| count × (u16 meter index \| 4 bytes as per value_type)` |

- Limit of pairs in one frame: one list — 85; levels and one list — 84; two lists — 84 (in total); levels and two lists — 83. If not everything fits, the module sends several frames; in each one, the mask describes only what it contains.
- These are upper limits: the module may put fewer pairs in a frame; the host accepts any number.
- If a stream has nothing to transmit, the module does not set its bit (the host also accepts `count = 0`). A pair with the "no data" value is transmitted.
- f32 "no data" = NaN: the block is disabled, bypass, no measurement is currently being taken.
- u32 counters are always transmitted.
- LEVELS are taken from the output, after volume and mute.
- The module transmits only the streams the host has subscribed to. Bits 1–4 are not used in versions 1.x; new streams will get bits above 6: their data comes after the known ones, and the host skips it.

**Limiter clip counter**, `limiter.clips_total` (u32): the module counts clips since boot. After the maximum value, counting restarts from zero, so the host computes differences modulo 2³². A new `boot_id` — counting starts over. The host takes the first value received after connecting or after a new subscription as the base and computes differences starting from the next one. If the host changes an active subscription without unsubscribing, the previous base may be kept.

## 21. Processor load

Request `0x50` is empty; polling about 2 times per second. Response `0xC8`:

| Offset | Field | Type |
|---:|---|---|
| 0 | flags: bit 0 — per-slot data present | u8 |
| 1 | mean_cdeg — mean, hundredths of a % of the budget | u16 |
| 3 | peak_cdeg — peak over the window | u16 |
| 5 | overload_count | u32 |
| 9 | window_ms — length of the last completed window | u16 |

- Values are no greater than 65535. Before the first window, `window_ms`, mean and peak are 0.
- `overload_count` — the number of overloads since boot (after the maximum — from zero again). Windows do not affect it, and before the first window the current value is transmitted.
- The request does not reset anything.
- Per slot (optional, CAPS 11): from byte 11 `u32 layout_fp | u8 count | count × (u16 slot | u16 mean_cdeg | u16 peak_cdeg)`.

## 22. Equalizer curve

Request `0x4E`: `u16 slot | u8 n_points (1…128)`.
Response `0xCA`: `u16 slot | u16 f_min_hz (20) | u16 f_max_hz (20000) | u8 n | n × i16` (hundredths of a dB).

- The points are spaced logarithmically; the module computes them with the same code that processes the audio, from the set (not smoothed) values.
- Fewer points than requested may arrive.
- The request is allowed with or without WANT_ACK. Unknown slot, not an equalizer, or wrong number of points — BAD_ARG; the build does not support it — UNSUPPORTED.

## 23. Events and log

EVENT `0x89`: `u8 code | TLV`. A known TLV of the wrong length or a repeated one, as well as a TLV extending beyond the end of the message, makes the message corrupted.

| Code | Event | TLV | Base level |
|---:|---|---|---|
| 0x03 | I2S_CLOCK_LOST | — | optional |
| 0x04 | BOOTED, once per connection | — | yes |
| 0x40 | CLOCK_BACK | — | optional |
| 0x41 | FORMAT_CHANGED | `0x32` RATE_HZ u32, `0x33` SLOT_BITS u8 | yes |
| 0x42 | FORMAT_ERROR | — | optional |
| 0x43 | OVERLOAD | — | optional |
| 0x44 | PRESET_APPLIED | section 26 | optional |
| 0x45 | DEVICE_READY | — | optional |
| 0x48 | DSP_LAYOUT_CHANGED | — | yes |
| 0x49 | DEVICE_RESTARTING | — | optional |
| 0x4A | STATE_RESYNC | section 3.3 | yes |
| 0x4B | PRESET_STORE_STATUS (D-136) | §26.1 | only with CAPS bit 24 |

LOG `0x8A`: `u8 level (1 ERROR, 2 WARN) | TLV 0x20 TEXT`. No more than 10 lines per second per channel (a common limit for the whole module is also acceptable); excess lines may be dropped.

## 24. Additional compatibility messages

> In plain words: some other devices use the same message envelope too, so the module can understand a few simple commands from them.

| Type | Message | Payload |
|---|---|---|
| `0x08` | SET_VOLUME, host → module | `u8 volume` 0…127 |
| `0x85` | VOLUME, module → host | `u8 volume` 0…127 |
| `0x09` | I2S_FORMAT, host → module | `u32 rate_hz \| u8 bits \| u8 channels` |
| `0x8D` | LEVEL, module → host (CAPS 22) | `u16 rms_L \| u16 rms_R`, 0…32768 |

- LEVEL: what goes to the DAC, before the module's volume; the maximum since the previous message; about 20 times per second.
- A volume greater than 127 is an invalid value.
- I2S_FORMAT is a hint: the module checks it against its own measurement.
- Volume conversion: step `v` (0…127) is first converted to percent — the integer part of `(v·100 + 63) / 127`, then the percent is converted to dB using the volume curve defined by the firmware (it is not part of the protocol); 0 — mute. The reverse: take the percent whose value on the curve is closest to the current one; the step is the integer part of `(percent·127 + 50) / 100`.
- These messages are not part of the base level. Unimplemented ones: with WANT_ACK — UNSUPPORTED, otherwise silence.
- The frame, CRC, data size 520, ACK codes 0…4, PING, PONG, EVENT 3 and 4, and the LOG text tag `0x20` may coincide with other protocols that use the same envelope.
- Each protocol has its own `protocol` number in PONG: a DFE module responds with 3.

## 25. Coordinator (CAPS 12, 13)

> In plain words: the automation adjusts the parameters where you have ticked the auto check box.

- An auto check box is possible only for FLOAT parameters, except internal ones and `out.*` (the AUTO_CAPABLE flag).
- The user's parameter is not changed; the effective value is read separately and is not stored.
- The module remembers the auto check boxes and the Coordinator switch across reboots.
- A change of audio format resets the corrections; the auto check boxes and the switch are kept. During a full bypass, the effective values do not change.

**Auto check boxes, `0x5A`:**
- empty payload — read all;
- `u32 layout_fp | u16 first_index | u16 count | mask` — write, of one or of a group; mask length (count + 7) / 8, the least significant bit of the first byte is `first_index`.

State `0xD5`: `u32 layout_fp | u16 first_index | u16 count | mask | u32 state_revision | u32 origin_session_id`. After a write — to everyone.
BAD_ARG: a one for a parameter without AUTO_CAPABLE (then nothing is changed), `count = 0`, going beyond `param_count`. A non-matching layout — STALE_LAYOUT.

**Switch, `0x5B`:** empty payload — read; `u8 on (0/1) | TLV` — write.
State `0xD6`: `u8 on | u32 state_revision | u32 origin_session_id`.

**Effective values:** the EFFECTIVE stream (sections 18 and 20), no more often than 10 times per second, parameters with an auto check box. After an auto check box is cleared or Coordinator is turned off, the effective value returns to the set value smoothly: the module transmits the parameter until they match, and last transmits a value equal to the set value. The module may transmit the parameter for longer, so the host does not judge the auto check boxes by the content of the stream.

## 26. Presets in the module (CAPS 15)

> In plain words: presets can be stored in the module itself, not only in the remote.

A preset identifier is 16 bytes. CRC32 is the standard one (zlib), for "123456789" `0xCBF43926`.

| Type | Message | Payload |
|---|---|---|
| `0x45` | BEGIN | `preset_id[16] \| u16 format_version (1) \| u32 total_size \| u32 crc32 \| u8 name_len \| name (1…31)` |
| `0xD8` | response to BEGIN | `u32 transfer_id \| u16 max_chunk (1…510)` |
| `0x46` | CHUNK | `u32 transfer_id \| u32 offset \| u16 len \| data` |
| `0x47` | COMMIT | `u32 transfer_id \| u32 crc32` |
| `0x55` | list, request | `u16 first_index \| u16 max_count` |
| `0xD3` | list, response | `u16 first_index \| u16 count \| u16 left \| u32 max_size \| u16 max_presets`, records `preset_id[16] \| u8 name_len \| name` |
| `0x5D` | read a preset | `preset_id[16] \| u32 offset` |
| `0xD9` | content | `preset_id[16] \| u32 total_size \| u32 offset \| data` |
| `0x56` | apply | `preset_id[16] \| TLV` |
| `0x57` | delete | `preset_id[16]` |

- BEGIN: a different `format_version` or wrong name length — BAD_ARG. CHUNK: `len` is 1…510 and equals the number of bytes of `data`, otherwise BAD_ARG.
- `data` in the `0xD9` response is everything up to the end of the message, so this message is not extended at the end. If `offset` plus the length of `data` is greater than `total_size`, the message is corrupted.
- The `0xD3` list is corrupted if there are fewer records than `count`, or a name is empty or longer than 31 bytes.
- Transfer: chunks in order; one per session; a new BEGIN or a connection loss cancels the previous one. A preset with the same id is replaced only after a successful COMMIT.
- Does not fit — TOO_LARGE; wrong offset — BAD_ARG; CRC or size mismatch — FAILED; unknown id — NOT_FOUND.

**Content:** consecutive records `u8 type | u16 len | data`; unknown ones are skipped.

| type | data |
|---:|---|
| 1 | block: `u8 name_len \| slot name \| u8 enabled` |
| 2 | parameter: `u8 id_len \| full id \| f32 value` |
| 3 | auto check box: `u8 id_len \| full id` |
| 4 | Coordinator switch: `u8 on` |

The content is corrupted if a record extends beyond the end, a known type has the wrong length, the slot name is not 1…31 bytes or the id is not 1…63, `enabled` or `on` is not 0/1, `value` is NaN or Inf. The module does not store such a preset and responds to COMMIT with: FAILED.

**Applying:** parameters and blocks that are not in the preset are not changed; devices with CAPS bit 24 follow the rule of §26.2 (since rc5). Auto check boxes that are absent are cleared; no record 4 — Coordinator is turned off. Volume and bypass are not part of a preset. Whatever is missing in the module is skipped.
An apply is a single operation on the state (section 3.1): the revision grows by at most 1, and there are no intermediate events.
After applying: one STATE_RESYNC (reason 3) and EVENT `0x44 PRESET_APPLIED` with TLV `0x36` preset_id and `0x37` u16 "how many were skipped".

### 26.1. D-136 — immutable factory presets, user slots and Save Current (optional rc3 extension)

**Status: included as an optional capability in the `v1.0.0-rc3` specification.** User journeys: [D-136_PRESET_STORAGE.md](D-136_PRESET_STORAGE.md). Wire codec and targeted tests are included; SB16 implements it starting with trial firmware 0.4.97; released 0.4.0 does not advertise bit 24.

**SB16 product profile:** `default`, `flat` and `gentle` are three immutable factory presets compiled into firmware. Separately, three writable user slots `User 1`, `User 2` and `User 3` have stable 16-byte IDs and renameable labels. These are **six preset identities**, not three user presets replacing factory presets. Names are not IDs. Factory presets are available via the existing `PRESET_APPLY (0x56)`, but attempts to BEGIN/DELETE/SAVE their IDs return BAD_ARG. `max_presets` retains its existing meaning of the maximum number of addressable presets (up to 6 for SB16, including factory entries). **Only the three user slots are writable**; USER_SLOTS advertises their IDs and occupancy. Immutable factory entries may also appear in the common list. Empty user slots are listed in an additional TLV.

**New feature bit:** `DSP_CAPS.feature_bits` bit 24 = `PRESET_CAPTURE_PERSIST`; valid only together with bit 15 `PRESET_STORAGE`. Devices without bit 24 retain rc2 behavior. The original host-upload BEGIN/CHUNK/COMMIT format and synchronous successful COMMIT meaning are unchanged.

**One new request:** `0x5E PRESET_SAVE_CURRENT`, only if bit 24 is advertised, with WANT_ACK:
`preset_id[16] | request_id[16] | u8 name_len | name (0…31 UTF-8 bytes) | TLV`.

- `preset_id` must identify one of the three writable user slots, never a factory preset. The client-supplied nonzero 16-byte `request_id` identifies this operation and differs from `preset_id`.
- `name_len = 0` keeps the slot name; a nonempty name renames the slot **only after a successful durable save**. A previously empty slot defaults to `User N`.
- The only optional TLV is `0x3E EXPECTED_REVISION` (u32), if the corresponding PROTOCOL_INFO feature bit was announced, plus `0x44 SAVE_MODE` with CAPS bit 27 (§26.2); unknown, duplicate or invalid TLVs give BAD_ARG.
- After authorization, size and revision checks, the DSP control owner captures **one coherent RAM snapshot** and queues the durable write. Immediate failures such as TOO_LARGE, BUSY, BAD_ARG, UNAUTHORIZED or CONFLICT mean nothing was accepted.
- **ACK OK means the RAM snapshot was accepted and frozen, NOT that NVS has committed it.** Later SET_PARAM calls cannot change the pending snapshot.
- Save **does not Apply or change the currently selected active preset**, including Save As while the immutable factory `flat` is active. Selection uses the existing `0x56` separately.
- `request_id` makes retries idempotent beyond the 8-bit sequence number and its short replay window. Repeating an identical accepted request does not start another Flash write; reusing the token with different contents gives CONFLICT. A second distinct Save while one is pending returns BUSY.
- Lack of an audio-safe NVS window leaves the operation WAIT_SAFE (not an error). A disconnected remote does not cancel an accepted save. Power loss before durable completion must preserve the previous committed preset.

**New code in the existing EVENT `0x89`:** `0x4B PRESET_STORE_STATUS`. Payload `u8 code=0x4B | TLV`. Required TLVs:

| Tag | Field | Bytes |
|---|---|---|
| `0x36` | PRESET_ID | 16 bytes |
| `0x40` | REQUEST_ID | 16 bytes |
| `0x41` | OPERATION | u8: 1 SAVE_SNAPSHOT, 2 STORE_ACTIVE_SELECTION; with bit 26 also 3 RENAME, 4 DELETE (§26.2) |
| `0x42` | PHASE | u8: 1 QUEUED, 2 WAIT_SAFE, 3 SAVED, 4 FAILED |
| `0x43` | RESULT | u8 ACK result code; 0 during intermediate phases |

STORE_ACTIVE_SELECTION uses a device-generated REQUEST_ID because the ordinary PRESET_APPLY payload does not contain one. **SAVED** is emitted only after verified durable commit; **FAILED** is an actual error, not merely a long wait. Established sessions receive events according to §2.1; a reconnecting host retrieves status via PRESET_LIST.

**Backwards-compatible tail of PRESET_LIST `0xD3`:** after precisely `count` entries come four TLVs. Legacy readers skip trailing unknown data per §31. For bit-24 devices all four TLVs are required on the first page (`first_index=0`), even for an empty user store. The device limits returned entries so that the entire response stays at most 520 bytes. The TLVs are omitted from later pages.

| Tag | Field | Exact format |
|---|---|---|
| `0x40` | USER_SLOTS | `u8 count (=3) | count × (u8 ordinal 1…3 | preset_id[16] | u8 populated 0/1)` (55 bytes) |
| `0x41` | ACTIVE_STATE | `u8 active_kind | active_id[16] | u8 durable_kind | durable_id[16] | u8 restored_kind | restored_id[16] | u8 dirty | u8 pending_flags | u16 restore_skipped | u32 state_revision` (59 bytes) |
| `0x42` | LAST_JOB | `u8 operation | u8 phase | u8 result | request_id[16] | preset_id[16]` (35 bytes) |
| `0x43` | LAST_COMMITTED | `u8 count (=3) | count × (u8 ordinal | request_id[16] | u32 content_crc32)` (64 bytes) |

`kind`: 0 NONE, 1 FACTORY, 2 USER; NONE uses a 16-zero-byte ID. `dirty`: 0 no unsaved change within the current preset's persistence scope, 1 changed, 2 no valid comparison baseline. `pending_flags`: bit 0 snapshot save, bit 1 active-selection save, others zero. A `LAST_JOB` with operation/phase/result=0 and zero IDs means no job in this boot. The last committed `request_id` for each user slot persists alongside its content; this allows checking completion after a reboot. If a later save overwrote that marker, an older operation's outcome can remain UNKNOWN. A client must not blindly retry it.

**Apply and boot restore:**

- `PRESET_APPLY` continues to work for both factory and user IDs, using the existing §3/`STATE_RESYNC`/`PRESET_APPLIED` semantics; it is one logical DSP-state change. No new APPLY message is introduced. The last selected preset identity is persisted separately and deferred according to D-085.
- `active_*` is the current selection in RAM; `durable_*` is the last verified selection for a future boot; `restored_*` is what the module actually restored on the current boot. Persistent selection must never reference incomplete/corrupt user content.
- At boot, before publishing ready state, the module restores the last valid committed selection. If missing/corrupt, it uses a safe fallback (SB16: immutable factory `default`) without silently rewriting user flash data.
- `SAVE_CURRENT` and storage-only changes do not increment `state_revision`. `PRESET_APPLY` increments it at most once and must not emit intermediate per-parameter events. The atomic-apply clarification already exists in §3.1 of the current main branch.
- Snapshot content remains **preset format 1**: user ENABLED flags, user-writable non-service full parameter IDs (excluding READ_ONLY/VOLATILE), Coordinator checkboxes and switch. Volume/mute/balance, `out.night_*`, bypass, AUTO_OFF, effective values and meters are excluded. Block order and numeric indexes are not serialized.
- After a firmware update unknown names/IDs are skipped and reported, new parameters get current defaults, new blocks are disabled (§26.2), and values are validated against current ranges. Firmware changes do not automatically rewrite stored user presets.

**Storage in SB16 (D-135, D-193):** the `dspcfg` partition was enlarged from 16 to 256 KB. Preset content is at most 8192 bytes and every user preset is kept in two copies. An interrupted write was checked by simulation on a computer. Firmware with the old 16 KB partition does not advertise bit 24.

### 26.2. User preset rules, rename, delete and "save now"

**Status: included as an optional capability in the `v1.0.0-rc5` specification.** The rules are approved by the owner (D-193, D-196); basis: [PROPOSAL_RC5_PRESETS.md](PROPOSAL_RC5_PRESETS.md) (in Russian). The codec and vectors exist. SB16 implements this starting with trial firmware 0.4.97; released 0.4.0 does not advertise bits 24, 26 and 27.

> In simple words: an old preset does not turn on blocks that did not exist when it was saved. Night mode does not depend on the preset. A user preset can be renamed and deleted. It can be written in a pause or right away; in the latter case the sound disappears for a short time.

"Night mode", "What a preset lacks" and "Storage and name" apply to devices with CAPS bit 24. The actions need bit 26 and the "now" mode needs bit 27; both are valid only together with bit 24.

**Night mode.** `out.night_*` parameters are not written to a preset, PRESET_APPLY does not change them, and `dirty` does not depend on them. If an uploaded preset contains them, the module skips them and does not count them in TLV `0x37`. The module stores them separately, like volume.

**What a preset lacks.** A block is present in a preset if its slot has at least one record of type 1 or 2.

| Missing from the preset | What the module does |
|---|---|
| a whole block | disables it and sets its parameters to factory values |
| a whole block with CAN_DISABLE = 0 | the block keeps running, parameters at factory values |
| the enable record of a present block | uses the factory state |
| a single parameter of a present block | sets the factory value |
| a Coordinator check box, its switch | clears it, turns it off |
| `out.night_*`, volume, balance, mute, bypass | leaves unchanged |

READ_ONLY, VOLATILE and service parameters are not affected. The rule is the same for user, factory and host-uploaded presets. An apply remains a single operation (section 3.1).

**Storage and name.**

- A new version is written to the other copy; the previous one stays intact until the new one is written and verified. SAVED is sent only after verification.
- The newest valid copy is read. If both are damaged, APPLY replies FAILED and does not change the sound; at boot a safe factory preset is used.
- Invalid UTF-8 and control characters (`0x00`–`0x1F`, `0x7F`) in a name give BAD_ARG. The module does not truncate names. Equal names are allowed.

**Common extension request `0x5F EXTENSION`**, with WANT_ACK: `u8 section | u8 action | data`. Section 1 is taken by calibration (D-182), section 2 is presets. An unknown section or action gives UNSUPPORTED; an error in the `data` of a known action gives BAD_ARG. The host sends a section only if its CAPS bit is set.

| section | action | data |
|---:|---|---|
| 2 | 1 RENAME | `preset_id[16] \| request_id[16] \| u8 name_len \| name (1…31) \| TLV` |
| 2 | 2 DELETE | `preset_id[16] \| request_id[16] \| TLV` |

- The `request_id`, ACK and waiting rules are those of `0x5E`. ACK OK means "accepted"; the result arrives as event `0x4B` with OPERATION 3 or 4.
- RENAME does not change the sound, the content and its CRC, the selected preset, `dirty` or the revision.
- DELETE clears only its own slot: the ID stays, the name returns to `User N`, `populated` = 0, and the slot's LAST_COMMITTED entry is all zeros. If the selected preset is deleted, the sound does not change, `active_kind` = NONE, `dirty` = 2. Repeating DELETE after a reboot gives NOT_FOUND.
- `0x57` works as before: it replies after the deletion, and with BUSY outside a safe window.

**When to write: TLV `0x44 SAVE_MODE`** (u8), optional, in `0x5E`, RENAME and DELETE. 0 — in a pause, 1 — now; no TLV means 0. Another value, a duplicate or a wrong length gives BAD_ARG. The host does not send this TLV to a device without bit 27: such a device replies BAD_ARG. The same `request_id` with a different mode gives CONFLICT.

The "now" mode:

1. The snapshot is frozen when the request is accepted, as in the ordinary mode.
2. If sound is playing, the module fades it out, writes, verifies and fades it back in. If there is no sound, it writes without muting.
3. This service mute is not shown as Mute, does not change the revision and is not stored. Volume, balance and Mute changed meanwhile take effect after the return; the module does not clear a Mute set by the user.
4. The sound returns on any outcome: success, error, host disconnect, format change, loss of clocks.
5. The device limits the duration of the silence. When the limit is exceeded, no new memory operations start, the sound returns, FAILED is sent, and the previous version stays intact. There are no retries.
6. The sound starts returning before the SAVED or FAILED event. There are no new phases. If the device first waits for its start-up protection time, the phase is WAIT_SAFE and the sound is not muted.

**Refusals** change neither the sound nor the stored data.

| Case | Reply |
|---|---|
| save, rename, upload or delete a factory preset | BAD_ARG |
| an ID that is not known | NOT_FOUND |
| apply, read, rename or delete an empty slot | NOT_FOUND |
| another save, rename or delete is not finished, including one waiting for a pause | BUSY |
| COMMIT or `0x57` outside a safe window | BUSY, repeat in a pause |
| no write permission | UNAUTHORIZED |
| revision mismatch; the same `request_id` with different content | CONFLICT |
| a memory error after the request was accepted | event with phase FAILED |

Why the "now" mode gets BUSY: the module holds one frozen snapshot. A second one would need another preset copy in memory and rules for which write wins, while the earlier request has already been accepted and must not be lost. A pending store of the active selection (OPERATION 2) does not block a request. The host shows the user the reason: in PRESET_LIST, `pending_flags` bit 0 and LAST_JOB in phase WAIT_SAFE mean that the earlier operation is waiting for a pause.

**Compatibility.** The rc4 codec accepts `0x5E` without SAVE_MODE and a list with LAST_JOB 3 or 4, but drops event `0x4B` with OPERATION 3 or 4: an old remote sees the result the next time it reads the list.

## 27. Reset, stream, volume owner, format

**Reset, `0x4B` (CAPS 18):** `u32 mask | TLV`. Each bit returns its own part to the default values: 0 parameters, 1 block enable states, 2 Coordinator auto check boxes, 3 Coordinator switch, 4 volume, mute, balance. An unknown bit or 0 — BAD_ARG. Then STATE_RESYNC (reason 2). The device identifier, network settings, presets and counters are not affected.
**Factory reset** — mask `0x1F`, all five parts at once. Corrections for individual radio stations, if the module stores them, are not affected by the reset.

**Stream, `0x4A` (CAPS 19):** `u8 kind (1 start, 2 stop, 3 source change) | TLV 0x30 STATION_ID (up to 63 bytes)`. Response ACK. Any other `kind` — BAD_ARG.

**Volume owner, `0x4D` (CAPS 20):** empty payload — read; `u8 owner` (0 shared, 1 module, 2 host) — write; any other value — BAD_ARG. Response DSP_VOLUME. With owner = 1, a volume write from the host — UNAUTHORIZED.

**Format, `0xC5` (CAPS 21):** `u32 rate_hz (0 unknown) | u8 slot_bits | u8 state (0 running, 1 no clock, 2 format error)`. Sent after subscribing and on change.

## 28. Diagnostics (CAPS 16)

Request `0x59` is empty. Response `0xD4`, 14 × u32 in order: uptime_s, rx_frames_ok, crc_errors, length_errors, overlong_errors, escape_errors, tx_dropped, rx_overflows, tx_overflows, audio_overload_count, free_heap_bytes, min_free_heap_bytes, last_process_us, peak_process_us.
No data — `0xFFFFFFFF`. The request does not reset anything.

## 29. Waveform and spectrum (CAPS 17, 25 and 30)

Request `0x58`: `u8 kind (1 waveform, 2 spectrum) | u8 channel (0 left, 1 right, 2 sum, 3 synchronized L/R pair) | u16 points`.
For channels 0, 1, 2: `points` from 1 to 1024. For `channel = 3` (`SCOPE_PAIR`, bit 25): only `kind = 1`; response `encoding` is always 1; `points` even from 2 to 1024 (counts i16 samples, not pairs).

Response `0xC7`, in portions: `u16 capture_id | u8 kind | u8 channel | u8 encoding | u8 flags | u32 rate_hz | u16 total_points | u16 first_point | u16 point_count | u16 data_len | data`.
encoding: 1 — i16 samples; 2 — i16 in hundredths of a dB, points evenly spaced from 0 to rate/2 (bit 30 bands use another axis, see below). flags bit 0 — last portion.

For `channel = 3`, data are i16 LE: L₀, R₀, L₁, R₁, … `total_points`, `first_point`, and `point_count` count i16 samples (even for a pair); L and R of one pair are from the same instant. `rate_hz` is the **pair** rate after device decimation, rounded down; `total_points` may be less than requested if the device limit is lower. Sample scale: value / 32768 = full-scale fraction, range −32768…32767.

Wrong `kind`, `channel` or number of points in the request — BAD_ARG. A portion is corrupted if there is less data than `data_len`, `first_point + point_count` is greater than `total_points`, for `channel = 3` if pair rules above are violated, or for encoding 1 and 2 `data_len` is not equal to `2 × point_count`.

**Spectrum bands (CAPS bit 30 `SPECTRUM_BANDS`, since rc6).** The message formats are the same. The request is exactly `kind = 2`, `channel = 2`, `points = 64`, bytes `02 02 40 00`. On a device with bit 30 it always means bands under the rules below, even if bit 17 is declared too.

- **Response:** one portion, `encoding = 2`, `flags = 1`, `total_points = point_count = 64`, `first_point = 0`, `data_len = 128`. `rate_hz` is the rate of the audio the spectrum was calculated from.
- **Frequencies:** 64 bands from 20 Hz to 20 kHz with an equal logarithmic step. The edges of band `i` (0…63) are `20 × 1000^(i/64)` and `20 × 1000^((i+1)/64)` Hz, the middle is `20 × 1000^((i+0.5)/64)` Hz. The axis does not depend on `rate_hz`.
- **Channels:** `channel = 2` here means the sum of the **powers** of the left and right channels. The signals themselves are not added, so sound in opposite phase does not disappear.
- **Level:** i16 values in hundredths of a dBFS. 0 dBFS is a full-scale sine in both channels at once; the same sine in one channel only gives −3 dB. Values above 0 are allowed.
- **No picture:** an empty response with `total_points = 0`; `first_point`, `point_count`, `data_len` and `rate_hz` are also 0, there is no data, and `capture_id` is the number of the last picture (0 if there was none). `kind`, `channel`, `encoding` and `flags` stay the same. This is not an error: with WANT_ACK the device sends ACK OK. The host does not need to read the state again, and the device does not send the STATE_RESYNC event because of it.

### 29.1. Section list and I2S line (CAPS bit 31, since rc6)

CAPS bit 31 `EXT_SECTIONS`: the device returns the list of its `0x5F` sections (§26.2). This is the last free bit: new sections are announced in the list, not by bits.

**Extension response `0xCE EXTENSION_DATA`:** `u8 section | u8 action | u8 format = 1 | data`, `seq` equal to the request. An error comes as an ACK; success is confirmed by an ACK only when it was requested. New fields are appended at the end, the host skips extra bytes.

**Section 0, list:** request `00 00`, response `00 00 01 | u8 count | count × u8 section`. Example: `00 00 01 02 02 04`, sections 2 and 4.

**Section 4, I2S line.** The host sends these requests only if section 4 is in the list.

| Action | Request | Response `0xCE` |
|---|---|---|
| 0, state | `04 00` | at once, 48 bytes, table below |
| 1, click repair | `04 01 00` off, `04 01 01` on | ACK "accepted", then `04 01 01 \| u8 code \| u8 on`. `code` 0: done, 4: failed (no memory), the state is unchanged |
| 2, wiring check | `04 02` | ACK "accepted", then `04 02 01 \| u8 BCLK \| u8 LRCK \| u8 DIN` |

Wire: 0 NO, 1 OK, 2 UNSURE. While action 1 or 2 is not finished, the next of them gets BUSY. If the link is lost, no response is sent.

State, offsets from the start of the payload:

| Offset | Type | Field |
|---:|---|---|
| 0–2 | u8 × 3 | `04 00 01` |
| 3 | u8 | flags: bit 0 repair is on, bit 1 it is actually running |
| 4 | u8 | delay in ms, 0 when not running |
| 5, 6 | u8 × 2 | BCLK, LRCK from the last window |
| 7 | u8 | 0 |
| 8 | u32 | rate in Hz, 0 unknown |
| 12, 16, 20 | u32 × 3 | clocks: good, bad, skipped |
| 24 | i32 | last failure in clocks |
| 28, 32, 36 | u32 × 3 | clicks: found, repaired, late |
| 40, 44 | u32 × 2 | suspects skipped, steps lost |

Counters run from device start. After a restart the repair is off. Clicks are searched for only while the repair is running: zero when it is off means "not searched". DIN is checked only with sound at the input.

## 30. Security

> In plain words: over a cable, whoever connected the cable is in control. Control over a network is not described in this version.

- USB and UART are considered trusted: whoever is connected is in control.
- Control over a network and over Bluetooth is not defined in version 1.0. Protection will be described together with it: at a minimum, the module must not accept commands from unknown remotes.
- There are no passwords and no custom encryption in the messages.
- Firmware is not updated over this protocol.
- A command not allowed for the remote's role gets the response UNAUTHORIZED.

## 31. Versions and extension

- major — an incompatible change; minor — a compatible addition; patch — only the document and tests.
- A new capability is declared by a bit. The host does not guess capabilities from names.
- Module responses and events may be extended at the end in a new minor version: the host **skips extra bytes**. Where there is a count or a record length, they define the boundaries.
- The module checks host requests strictly: anything extra — BAD_ARG. The exception is TLVs explicitly allowed for the command.
- Unknown TLVs in responses, events and records are skipped. TLV tags are valid within their own message type.
- An assigned code is not reused.

## 32. Code registry

| Host → module | | Module → host | |
|---|---|---|---|
| `0x08` | SET_VOLUME (compatibility) | `0x85` | VOLUME (compatibility) |
| `0x09` | I2S_FORMAT (compatibility) | `0x89` / `0x8A` | EVENT / LOG |
| `0x0D` | PING | `0x8B` / `0x8D` | PONG / LEVEL |
| `0x40`–`0x43` | CAPS, DESC, STATE, SET_PARAM | `0xC0`–`0xC3` | CAPS, DESC, STATE, PARAM |
| `0x44` | SET_BLOCK | `0xC4` / `0xC5` | VOLUME / FORMAT |
| `0x45`–`0x47` | PRESET BEGIN, CHUNK, COMMIT | `0xC6` / `0xC7` | METERS / SCOPE |
| `0x48` / `0x49` | VOLUME / SUBSCRIBE | `0xC8` | LOAD |
| `0x4A` / `0x4B` | STREAM / RESET | `0xCA` | EQ_CURVE |
| `0x4C` / `0x4D` | BYPASS / VOLUME_OWNER | `0xCB` | BLOCK_DESC |
| `0x4E` / `0x4F` | GET_EQ_CURVE / BLOCK_DESC | `0xCC` / `0xCD` | BYPASS_STATE / BLOCK_EVENT |
| `0x50` | GET_LOAD | `0xD0`–`0xD2` | DEVICE_INFO, PROTOCOL_INFO, SESSION_INFO |
| `0x51`–`0x54` | DEVICE_INFO, PROTOCOL_INFO, SESSION OPEN, CLOSE | `0xD3` / `0xD4` | PRESET_LIST / DIAGNOSTICS |
| `0x55`–`0x57` | PRESET LIST, APPLY, DELETE | `0xD5` / `0xD6` | AUTO_STATE / COORD_STATE |
| `0x58` / `0x59` | SCOPE / DIAGNOSTICS | `0xD7` | METER_DESC |
| `0x5A` / `0x5B` | AUTO / COORDINATOR | `0xD8` / `0xD9` | PRESET_TRANSFER / PRESET_DATA |
| `0x5C` / `0x5D` | METER_DESC / PRESET_GET | `0xFE` | ACK |
| `0x5E` | PRESET_SAVE_CURRENT (D-136) | `0x89` code `0x4B` | PRESET_STORE_STATUS (D-136) |
| `0x5F` | EXTENSION (since rc5, §26.2) | `0xCE` | EXTENSION_DATA (since rc6, §29.1) |

Free: `0xCF`, `0xDA`–`0xDF`. `0x5E` and EVENT `0x4B` are allocated to the optional D-136 extension in rc3. Do not assign `0xC9`.
