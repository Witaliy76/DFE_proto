# DFE_proto
Dsp for Esp protocol

## License
- Specification text (`docs/`): CC BY 4.0, see [docs/LICENSE](docs/LICENSE).
- Code and test vectors (everything else): MIT, see [LICENSE](LICENSE).

Copyright (c) 2026 Witaliy76.

## Layout
- `docs/PROTOCOL.md` - the specification
- `codec/` - C99 codec, no allocations: frame and TLV (`dfe_proto.*`), v1.0 messages (`dfe_proto_v1.*`)
- `vectors/` - golden vectors (JSON), shared by every implementation
- `tests/`, `tools/` - tests and the vector generator

The codec covers PING, PONG, PROTOCOL_INFO, DEVICE_INFO, CAPS, BLOCK_DESC,
SET_BLOCK, BLOCK_EVENT, DESC, STATE, SET_PARAM, PARAM, the layout
fingerprint, ACK, BYPASS, VOLUME, SUBSCRIBE, METER_DESC, METERS, LOAD,
EQ_CURVE, EVENT and LOG: all messages of the base level; also sessions,
Coordinator, RESET, STREAM, VOLUME_OWNER, FORMAT and module presets.

## Golden vectors
Each entry of `vectors/*.json` has the full frame (`frame`), its payload
(both hex), header fields and:
- `valid` - `false`: the frame itself is correct, the payload must be rejected
- `canonical` - `true`: encoding `fields` must give exactly these bytes
- `fields` - expected decoded values; `device_id`, `client_id`, `preset_id`,
  `mask` and `data` are hex; empty strings are left out

Vectors with the message `PRESET_CONTENT` are not messages: their `payload`
is raw preset content (type 0 in the frame is a placeholder).

Run the tests: `sh tools/run_tests.sh` (`-s` adds sanitizers).
