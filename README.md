# DFE_proto

[Русский](README.ru.md)

Control protocol between a DSP module and its remote or audio source. Used for parameters and meters; audio is not carried.

**Status:** v1.0.0-rc6 — release candidate for the v1.0 control protocol.
Compared with rc5, rc6 adds optional spectrum bands (CAPS bit 30), the extension section list and the I²S line (CAPS bit 31). Existing messages are unchanged. History: [CHANGELOG.md](CHANGELOG.md).

## Specification
- [docs/PROTOCOL.md](docs/PROTOCOL.md) — Russian (primary)
- [docs/D-136_PRESET_STORAGE.md](docs/D-136_PRESET_STORAGE.md) — SB16 factory + user preset use cases
- [docs/PROTOCOL.en.md](docs/PROTOCOL.en.md) — English

## What a preset stores

A preset stores the whole sound: which blocks are on, all user settings and the Coordinator choices (§26).

| Not in a preset | Behaviour |
|---|---|
| Night mode, all `out.night_*` settings | shared by all presets, kept by the module separately (since rc5) |
| Volume and balance | kept separately |
| Mute and Bypass | never written to a preset |
| I²S click repair (§29.1) | not saved, off after every restart |
| Service parameters and meter readings | not settings |

A setting missing from a preset returns to its factory value when the preset is applied. A block missing from it is turned off. Unsaved changes last until a restart or a preset change. These rules apply to devices with CAPS bit 24.

## License
- Specification text (`docs/`): CC BY 4.0, see [docs/LICENSE](docs/LICENSE).
- Code and test vectors (everything else): MIT, see [LICENSE](LICENSE).

Copyright (c) 2026 Witaliy76.

## Layout
- `docs/PROTOCOL.md`, `docs/PROTOCOL.en.md` — the specification
- `codec/` — C99 codec, no allocations: frame and TLV (`dfe_proto.*`), v1.0 messages (`dfe_proto_v1.*`)
- `vectors/` — golden vectors (JSON), shared by every implementation
- `tests/`, `tools/` — tests and the vector generator

The C99 codec covers the base protocol and the optional D-136 wire structures. It does not implement SB16's storage engine; preset storage is described in §26 of the specification.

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
