# DFE Protocol — v1.0.0-rc4 Release Candidate

## Scope

Next release candidate after `v1.0.0-rc3`. The wire envelope (SLIP, CRC16,
520-byte payload) and all existing messages are unchanged. It adds one
negotiated optional feature: a synchronized L/R sample pair for a goniometer.

## Compatible optional wire extension

- `DSP_CAPS.feature_bits` bit 25: `SCOPE_PAIR`. Independent of bit 17 (`SCOPE`).
- `0x58 GET_SCOPE`: new `channel = 3`, valid with `kind = 1` only; `points` is
  even, 2 to 1024, and counts i16 samples, not pairs.
- `0xC7 SCOPE` with `channel = 3`: `encoding = 1`, data L0, R0, L1, R1, ...
  as i16 LE. L and R of one pair are taken at the same moment.
- `rate_hz` is the rate of pairs after decimation, rounded down.
- Scale: value / 32768 is the fraction of full scale.
- `total_points` may be smaller than requested if the device limit is smaller.
- A device with bit 25 but without bit 17 answers UNSUPPORTED to other valid
  SCOPE requests when WANT_ACK is set, and stays silent otherwise.

## Compatibility

- An rc3 host never sends `channel = 3` and ignores the unknown CAPS bit.
- An rc3 codec rejects `channel = 3` as invalid, so a host must check bit 25 first.
- All rc3 golden vectors are unchanged; new vectors are added for the pair.

## Artifacts

- Russian-primary spec: `docs/PROTOCOL.md`, sections 6 and 29.
- English mirror: `docs/PROTOCOL.en.md`.
- C99 codec: `codec/dfe_proto_v1.c`, `codec/dfe_proto_v1.h`.
- `codec/VERSION = 1.0.0-rc4`.

## Explicitly not claimed

This is a protocol and codec release candidate, not a firmware or remote release.
