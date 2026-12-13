# DFE Protocol — v1.0.0-rc3 Release Candidate

Date: 2026-12-13

## Scope

This is the next release candidate after `v1.0.0-rc2`. It preserves the v1.0
base wire envelope (SLIP, CRC16, 520-byte payload) and previously allocated
message codes. It adds one negotiated optional D-136 feature for autonomous
device-side persistent preset storage.

## D-136 — accepted SB16 product use case

- Immutable factory presets: `default`, `flat`, `gentle` in firmware.
- Three separate writable user slots, with stable 16-byte IDs and renameable names.
- Explicit Save Current / Save As; never rewrite a factory preset.
- `SET_PARAM` modifies sound/RAM; no automatic snapshot NVS write.
- Deferred, audio-safe storage with separate request acceptance and durable
  completion reporting; reconnect can inspect the committed state.
- The existing `PRESET_APPLY (0x56)` works for factory and user IDs without a remote.
- Last durable active selection is restored on boot; unsafe/incomplete writes
  must not replace the prior confirmed snapshot.

## Compatible optional wire extension

- `DSP_CAPS.feature_bits` bit 24: `PRESET_CAPTURE_PERSIST`, requires bit 15.
- `0x5E PRESET_SAVE_CURRENT`: request with preset ID, idempotency request ID,
  optional name and optional EXPECTED_REVISION.
- `EVENT 0x89` code `0x4B PRESET_STORE_STATUS`: phases QUEUED, WAIT_SAFE,
  SAVED, FAILED; SAVED means Flash commit completed.
- `PRESET_LIST 0xD3`: optional trailing status TLVs after the original entries;
  legacy rc2 readers continue to read existing records.
- Existing host-upload BEGIN/CHUNK/COMMIT ACK behavior is unchanged.
- Common state_revision and atomic PRESET_APPLY semantics are preserved.

## Artifacts

- Russian-primary spec: `docs/PROTOCOL.md`, especially §26.1.
- English mirror: `docs/PROTOCOL.en.md`.
- Product/use-case decision: `docs/D-136_PRESET_STORAGE.md`.
- C99 codec: `codec/dfe_proto_v1.c`, `codec/dfe_proto_v1.h`.
- Host codec tests: `tests/test_d136.c`, invoked from `tools/run_tests.sh`.
- `codec/VERSION = 1.0.0-rc3`.

## Explicitly not claimed

This is a protocol/codec release candidate, **not SB16 firmware support**.
In particular, no test has yet proven that three complete snapshots plus
atomic replacement metadata fit the existing 16-KiB `dspcfg` partition.
D-135 must determine the size budget, RAM staging, copy policy and failure
recovery before SB16 advertises the new optional feature.

No SB firmware, SBremote, YoRadio, branch queue, NVS layout or partition
table is changed by this RC.
