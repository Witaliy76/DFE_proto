# DFE_proto
Dsp for Esp protocol

## License
MIT, see [LICENSE](LICENSE). Applies to everything in this repository:
specification text, code and test vectors.

## Layout
- `docs/PROTOCOL.md` - the specification
- `codec/` - C99 codec, no allocations: frame and TLV (`dfe_proto.*`), v1.0 messages (`dfe_proto_v1.*`)
- `vectors/` - golden vectors (JSON), shared by every implementation
- `tests/`, `tools/` - tests and the vector generator

The codec covers PING, PONG, PROTOCOL_INFO, DEVICE_INFO, CAPS, BLOCK_DESC,
SET_BLOCK and BLOCK_EVENT so far.

## Golden vectors
Each entry of `vectors/*.json` has the full frame (`frame`), its payload
(both hex), header fields and:
- `valid` - `false`: the frame itself is correct, the payload must be rejected
- `canonical` - `true`: encoding `fields` must give exactly these bytes
- `fields` - expected decoded values; `device_id` is hex

Run the tests: `sh tools/run_tests.sh` (`-s` adds sanitizers).
