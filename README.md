# DFE_proto

[Русский](README.ru.md)

Control protocol between a DSP module and its remote or audio source. Used for parameters and meters; audio is not carried.

**Status:** v1.0.0-rc2 — release candidate; the format may still be refined before v1.0.0.
The only change from rc1 is section 19.1 (stable meter ids): frame formats and message codes are the same.

## Specification
- [docs/PROTOCOL.md](docs/PROTOCOL.md) — Russian (primary)
- [docs/PROTOCOL.en.md](docs/PROTOCOL.en.md) — English

## License
- Specification text (`docs/`): CC BY 4.0, see [docs/LICENSE](docs/LICENSE).
- Code and test vectors (everything else): MIT, see [LICENSE](LICENSE).

Copyright (c) 2026 Witaliy76.

## Layout
- `docs/PROTOCOL.md`, `docs/PROTOCOL.en.md` — the specification
- `codec/` — C99 codec, no allocations: frame and TLV (`dfe_proto.*`), v1.0 messages (`dfe_proto_v1.*`)
- `vectors/` — golden vectors (JSON), shared by every implementation
- `tests/`, `tools/` — tests and the vector generator

The codec covers every message of version 1.0.

## Using the codec in another project
Copy all files of `codec/`, including `VERSION`, from a release tag and do not
edit the copy: changes go to this repository first. `VERSION` names the tag
(`1.0.0` is tag `v1.0.0`). To check a copy, in an up to date clone with tags:

    python3 tools/check_copy.py path/to/the/copy

## Golden vectors
Each entry of `vectors/*.json` has the full frame (`frame`), its payload
(both hex), header fields and:
- `valid` — `false`: the frame itself is correct, the payload must be rejected
- `canonical` — `true`: encoding `fields` must give exactly these bytes
- `fields` — expected decoded values; `device_id`, `client_id`, `preset_id`,
  `mask` and `data` are hex; empty strings are left out

Vectors with the message `PRESET_CONTENT` are not messages: their `payload`
is raw preset content (type 0 in the frame is a placeholder).

Run the tests: `sh tools/run_tests.sh` (`-s` adds sanitizers).
