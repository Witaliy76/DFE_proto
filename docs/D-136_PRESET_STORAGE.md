# D-136 — SB16 factory + user presets, persistent storage

**Decision:** D-136 APPROVED (owner, 2026-12-13).  
**Protocol basis:** DFE_proto v1.0.0-rc2 (plus clarifications already present on main).  
**Scope:** use cases and proposed backwards-compatible protocol extension.  
**Status:** OWNER-APPROVED USE CASES — included in protocol v1.0.0-rc3; wire codec added; implemented in SB16 starting with trial firmware 0.4.97.  
**Related:** D-135 (storage sizing), D-085 (safe NVS write windows), SB A.4-2a (do not interrupt).

## 1. What the owner approved

**These are two separate groups, not three presets total.**

| Category | Presets | Storage | User may overwrite |
|---|---|---|---|
| Factory | `default`, `flat`, `gentle` | SB16 firmware image | **No** |
| User | `User 1`, `User 2`, `User 3` | SB16 persistent storage | **Yes** |

The factory presets are implemented in firmware. In particular, `flat` is a defined, immutable factory profile: applying it does not overwrite its definition, and no "Save" operation may target it. A firmware update may change the factory definition as a deliberate product change. Factory identities must be stable across firmware versions.

Every user slot has a persistent 16-byte `preset_id`, a display name, and a complete saved DSP snapshot. Renaming a slot must not change its ID. Empty slots still have reserved IDs, initial names and positions.

The module is authoritative. The remote is optional; a future YoRadio client can issue the existing `PRESET_APPLY(preset_id)` without transferring parameters or connecting SB16remote. Telnet transport/integration is outside this decision.

## 2. User journeys (approved behavior)

**UC1 — Modify sound:** Changing an EQ/AGC2/multiband/other DSP parameter through `SET_PARAM` updates RAM and sound immediately. It does **not** write a DSP snapshot to NVS. The user can see unsaved changes.

**UC2 — Save current user preset:** When `User 2` is selected, Save captures one consistent snapshot and stores it back to User 2. Save is explicit and may be deferred until an audio-safe NVS window. The user sees pending and a reliable durable completion event.

**UC3 — Save As:** While `flat` is selected or User 1 is active, Save As User 3 captures current sound into User 3 without automatically selecting User 3. The factory `flat` definition is never changed. To use User 3 the client separately requests APPLY.

**UC4 — Factory selection:** `PRESET_APPLY` can select `default`, `flat` or `gentle`. They appear in preset discovery as read-only entries, separate from the three user slots. Save and Delete on these IDs must fail.

**UC5 — User selection without the remote:** `PRESET_APPLY(user_id)` uses the latest **committed** user snapshot. No remote is needed and the command does not write all DSP parameters individually. The module emits a single logical `STATE_RESYNC`, not a burst of intermediate parameter changes.

**UC6 — Boot:** The module restores the last **durably selected** factory or user preset, before publishing ready state. If selection persistence is still pending when power is lost, the previous durable selection may be restored. Corrupt/missing content falls back safely (SB16 product fallback: `default`); the module reports partial or failed restoration.

**UC7 — Playback during Save:** The module freezes a complete RAM snapshot when the save request is accepted, then writes it only in a D-085-safe window. Later UI movements do not change that snapshot. ACK acceptance is not proof of Flash commit.

**UC8 — Disconnection / power loss:** After ACK acceptance, losing the remote does not cancel the save. After reconnect, remote reads the module’s real status; it never blindly repeats a potentially completed save. If power fails before commit, the last valid committed snapshot must remain recoverable.

**UC9 — Firmware updates:** Full IDs, not parameter/slot indices, identify saved content. Missing parameters are skipped; new parameters use current firmware defaults; compatible values are validated/clamped via the DSP contracts. A firmware update must not silently overwrite old user presets.

**UC10 — Independent volume:** Volume/balance retain their separate existing persistence policy; mute is handled by the product’s boot policy. General bypass and live Coordinator effective values are not in user snapshots. Night mode (`out.night_*`) is also kept separately, like volume (rc5 draft, D-193).

## 3. Captured snapshot contents (preset content format 1)

Use the existing records from §26 (no format version bump):
- type 1: manual ENABLED state by stable slot name (not transient AUTO_OFF);
- type 2: every present user-writable, non-service, non-VOLATILE, non-READ_ONLY parameter by stable full ID (including HIDDEN and ADVANCED);
- type 3: Coordinator AUTO_CAPABLE checkboxes;
- type 4: Coordinator global switch.

Do not store UI-side indexes, `layout_fp`, measured effective values, meter history, temporary DSP state, volume/mute/balance, `out.night_*` (rc5 draft) or global bypass in a user preset.

A snapshot is a single logical read at the DSP control-owner boundary. A state revision guard is optional if the device advertises EXPECTED_REVISION.

## 4. Which protocol operations change?

**Existing operations stay as defined:** `0x45/0x46/0x47` import host-created presets; `0x55/0xD3` list; `0x5D/0xD9` read; `0x56` apply; `0x57` delete; `0x89` events. Existing `PRESET_APPLIED` continues to mean **sound changed**, not **NVS committed**.

**New optional capability:** DSP_CAPS feature bit 24, `PRESET_CAPTURE_PERSIST`, implies bit 15 `PRESET_STORAGE`. Devices without bit 24 retain current rc2 behavior.

**One new request:** `0x5E PRESET_SAVE_CURRENT` — `preset_id[16] | request_id[16] | name_len u8 | name (0…31 bytes) | optional EXPECTED_REVISION TLV 0x3E`. `name_len=0` keeps the user slot's existing name. This does not change active selection. Accepted request captures current state in RAM, queues durable write, and ACK OK confirms only acceptance. Size and staging errors fail immediately (TOO_LARGE/BUSY/etc). Repeating an accepted `request_id` cannot perform a second write.

**One new event code in existing EVENT:** `0x4B PRESET_STORE_STATUS`. Include `preset_id`, `request_id`, operation kind, phase and result. Phases: QUEUED, WAIT_SAFE, SAVED, FAILED; operation kinds SAVE_SNAPSHOT and STORE_ACTIVE_SELECTION. A terminal SAVED confirms durable commit. All sessions that have established event delivery may receive it.

**Existing PRESET_LIST response extended at its tail (after count entries):**
- TLV 0x40: the three user-slot IDs and occupied flags (even for empty slots);
- TLV 0x41: current active, durable active, boot-restored preset identity, dirty and pending flags, skipped-on-restore count, state_revision;
- TLV 0x42: most recent save job token/status;
- TLV 0x43: last committed save request tokens/CRC per user slot.

Old clients read existing entries and ignore unknown response TLVs (§31). The module must keep every response ≤520 bytes; status TLVs belong to the initial page and must be complete when advertised. The exact byte layouts and size proofs are in PROTOCOL §26.1.

**rc5 draft (not released):** rename and delete through `0x5F` section 2 (CAPS bit 26), store operations 3 and 4, and `0x44 SAVE_MODE` for writing right away (CAPS bit 27). Rules: PROTOCOL §26.2.

**No new message is needed for APPLY:** factory and user preset IDs use the existing `0x56 PRESET_APPLY`. Factory entries are read-only and Delete/overwrite must be rejected.

## 5. Rules for state and persistence

- Applying a preset is one logical DSP-state update, with at most one `state_revision` increment, followed by one `STATE_RESYNC` reason 3 and `PRESET_APPLIED`. No intermediate `DSP_PARAM`/`BLOCK_EVENT` burst.
- Save, pending, completion, names and durable selection status do **not** change `state_revision` when they do not change DSP sound state.
- A successful APPLY may update current active selection before its persistent selection is written. The status exposes both active and durable active identities.
- Save As does not automatically Apply; Save does not overwrite a factory preset.
- Dirty is based on actual persisted-scope DSP values relative to the selected preset’s baseline, not just “SET_PARAM has been called”. Dirty may return to false if settings are reverted.
- A currently pending save and unsaved subsequent edits are separate conditions: the UI must not announce SAVED merely because dirty is false.
- D-085 NVS writes happen only in safe audio windows and outside the real-time audio task. NVS operations must not block processing.
- Legacy BEGIN/CHUNK/COMMIT retains its synchronous successful COMMIT meaning; if durability is not immediately possible, the module may return BUSY and retain valid staging, rather than silently changing the meaning of ACK.
- The module should serialize persistence operations; on a second distinct Save while one is pending, return BUSY until status is terminal.
- Persist selection changes independently, but never point durable active to an incomplete or corrupt user slot.
- After reconnect, retrieve PRESET_LIST status and request tokens; an unprovable outcome is UNKNOWN, never silently assumed successful.

## 6. Important compatibility correction

The existing §4.3 states that settings survive reboot. For modules with bit 24, this is satisfied by restoring the last **explicitly saved** active snapshot plus independent persisted volume/balance; arbitrary later SET_PARAM changes do **not** become durable without Save. Other modules continue existing §4.3 policies.

For a device with factory presets, retain the existing `max_presets` meaning as the maximum number of addressable presets, including immutable factory entries (up to 6 on SB16). The extension explicitly identifies the three writable user slots; do not silently redefine the legacy field.

## 7. D-135 gates — NOT VERIFIED

**Update, 2026-12-31:** SB16 enlarged `dspcfg` to 256 KB and keeps every user preset in two copies (D-193). The text below is the state at the D-136 decision.

The separate NVS partition `dspcfg` is 0x4000 bytes (16 KiB) at offset 0x10000, according to the given SB baseline. No measured size accounting has been supplied here.

Before claiming support for three durable user slots, D-135 must prove:
- total serialized snapshot sizes including all stable IDs and Coordinator metadata;
- NVS record/page overhead, fragmentation and free pages;
- room for previous valid generation while committing a replacement (power-fail safety);
- durable active-selection metadata and last request-token markers;
- actual staging RAM budget and maximum accepted snapshot size;
- update/migration strategy and power-loss tests;
- real `max_size` advertised by DSP_CAPS/PRESET_LIST behavior.

Do not change partition table or assert “3 presets fit” without this data. If impossible, do not announce feature bit 24.

## 8. Required checks (list of 2026-12-13)

1. Old rc2 codec decodes existing messages exactly as before; new unsupported command gets UNSUPPORTED.
2. New PRESET_LIST tail is ignored by legacy reader and parsed strictly by new reader.
3. Factory defaults/flat/gentle are listed, apply correctly, and cannot be saved-over/deleted.
4. Save As does not change active selection; Save current user targets stable user ID.
5. Freeze snapshot exactly once at acceptance; later changes do not enter it.
6. Deferred save: queued/wait-safe/saved/failed, including NVS fault and cable disconnect.
7. Save ACK does not imply durable completion; same request ID never commits twice.
8. Apply changes state_revision once at most; no intermediate events; Save changes revision zero times.
9. Boot restores durable selection, and fallback works on invalid/missing content.
10. Firmware reorder/renamed indexes do not corrupt mappings; unknown IDs skipped.
11. All constructed responses fit 520 bytes, including long UTF-8 user names.
12. NVS power-loss injection preserves previously committed generations.

## 9. Remaining scope and ownership

**DFE_proto:** protocol extension specification and eventually codec, golden vectors, tests, RU/EN parity.  
**SB16:** implements snapshot, safe NVS persistence, factory preset definitions and actual storage-status owner *after* A.4-2a and D-135.  
**SB16remote:** optional display/actions; does not implement device durability.  
**YoRadio Telnet:** not designed here.

Publication of this D-136 contract updated the DFE_proto codec and rc3 version metadata. No changes were made to SB16 firmware, NVS, partition table, SB A.4-2a or SBremote.
