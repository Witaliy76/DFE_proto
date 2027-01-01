# DFE Protocol — v1.0.0-rc6 Release Candidate

**Draft, not released.** The tag and the release are made together with SB16
firmware 0.5.0, after the measurement on the board.

## Scope

Next release candidate after `v1.0.0-rc5`, spectrum bands, the extension section list and the I2S line. The wire envelope
(SLIP, CRC16, 520-byte payload) and all existing messages are unchanged.

## Compatible optional extension

- `DSP_CAPS.feature_bits` bit 30: `SPECTRUM_BANDS`. Independent of bits 17 and 25.
  Exactly one request: `0x58` with `kind = 2`, `channel = 2`, `points = 64`.
- The response is the usual `0xC7` with `encoding = 2` in one portion, 146 bytes.

- Bit 31: `EXT_SECTIONS`. `0x5F` section 0 lists the sections; replies use `0xCE EXTENSION_DATA`.
- Section 4: I2S line state, click repair, wiring check. See section 29.1.

## Rules for devices with CAPS bit 30

- 64 bands from 20 Hz to 20 kHz with an equal logarithmic step, at any sample rate.
- `channel = 2` is the sum of the powers of left and right, not of the signals.
- 0 dBFS is a full-scale sine in both channels; in one channel only it gives −3 dB.
- No picture: `total_points = 0`. Not an error and no STATE_RESYNC.
- One outstanding `0x58` per `kind`, within the same total `max_inflight`.

## Compatibility

- Without bits 30 and 31 a host sends the same messages as with rc5.
- The codec code is unchanged: the header only gains constants. It has no
  parser for `0xCE` and there are no golden vectors for it yet.
  The rc5 codec reads and builds the new examples, see `tests/test_rc5_compat.c`.
- All rc5 golden vectors are unchanged; `vectors/spectrum_rc6.json` is added.

## Artifacts

- Russian-primary spec: `docs/PROTOCOL.md`, sections 4.1, 6.1, 29, 29.1 and 32.
- English mirror: `docs/PROTOCOL.en.md`.
- C99 codec: `codec/dfe_proto_v1.c`, `codec/dfe_proto_v1.h`.

## Explicitly not claimed

This is a protocol and codec release candidate, not a firmware or remote release.
Checked on the board at 44.1 kHz only. Broken BCLK and LRCK wires have not been tested.
