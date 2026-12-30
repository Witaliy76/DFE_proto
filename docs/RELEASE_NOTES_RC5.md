# DFE Protocol — v1.0.0-rc5 Release Candidate

**Draft. Not released.** The tag is created after the presets pass the board check (D-197).

## Scope

Next release candidate after `v1.0.0-rc4`, presets only. The wire envelope
(SLIP, CRC16, 520-byte payload) and all existing messages are unchanged.

## Compatible optional wire extension

- `DSP_CAPS.feature_bits` bit 26: `PRESET_MANAGE`. Requires bit 24.
  `0x5F EXTENSION` (`u8 section | u8 action | data`), section 2:
  1 RENAME, 2 DELETE of a user preset. Results: event `0x4B`, OPERATION 3 and 4.
- `DSP_CAPS.feature_bits` bit 27: `PRESET_SAVE_NOW`. Requires bit 24.
  TLV `0x44 SAVE_MODE` in `0x5E`, RENAME and DELETE: 0 in a pause, 1 now with
  a short fade-out and fade-in.

## Rules for devices with CAPS bit 24

- Night mode (`out.night_*`) is not part of a preset.
- What a preset lacks gets its factory value; a missing block is disabled.
- A save, rename or delete gets BUSY while an earlier one is not finished,
  including one waiting for a pause. The device holds one snapshot and must not
  lose an accepted request.

## Compatibility

- Without the new bits a host sends the same messages as with rc4.
- An rc4 codec rejects `SAVE_MODE`, so a host must check bit 27 first.
- An rc4 host drops the event with OPERATION 3 or 4 but still reads the preset
  list. This is covered by `tests/test_rc4_compat.c`.
- All rc4 golden vectors are unchanged; `vectors/presets_rc5.json` is added.

## Artifacts

- Russian-primary spec: `docs/PROTOCOL.md`, section 26.2.
- English mirror: `docs/PROTOCOL.en.md`.
- C99 codec: `codec/dfe_proto_v1.c`, `codec/dfe_proto_v1.h`.

## Explicitly not claimed

This is a protocol and codec release candidate, not a firmware or remote release.
