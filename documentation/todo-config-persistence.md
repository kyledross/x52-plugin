<!--
  Copyright 2026 Kyle D. Ross

  Licensed under the Apache License, Version 2.0 (the "License");
  you may not use this file except in compliance with the License.
  You may obtain a copy of the License at

      http://www.apache.org/licenses/LICENSE-2.0

  Unless required by applicable law or agreed to in writing, software
  distributed under the License is distributed on an "AS IS" BASIS,
  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
  See the License for the specific language governing permissions and
  limitations under the License.
-->

# TODO: Configuration Load/Save Robustness

Findings from a review (2026-12-05) of how per-aircraft mapping files (`mappings/*.json`) and `settings.json` are loaded and saved. Focus: cases where loaded settings can be lost, or incomplete/default settings can be saved over user mappings and LED rules.

Relevant files:

- `src/aircraft/ConfigRepository.cpp` / `.h`
- `src/aircraft/AircraftConfig.cpp`
- `src/ui/BrowserBridge.cpp` (`HandleSaveConfig`, `HandleCopyFromAircraft`)
- `src/plugin_main.cpp` (`ApplyLoadedAircraft`, `XPluginReceiveMessage`)
- `ui/app.js` (`x52OnEvent`, save / copy handlers)

Already in place and working as intended: temp-file + rename writes, save rejected when the incoming `aircraft_relative_path` differs from the active aircraft, aircraft identity forced from the simulator on save, UI save blocked until initial state loads, only dirty sections (aircraft / global) sent on save, duplicate-mapping validation in the UI, `install.sh` / `uninstall.sh` preserve `mappings/` and `settings.json`, and an invalid-JSON primary file is not overwritten by a stub.

---

## High

### 1. Unhandled exceptions on type-mismatched or null JSON fields

- [ ] Fix

**Finding.** `nlohmann::json::value(key, default)` throws `type_error.302` when the key exists but has an incompatible type, including `null`. Verified against v3.11.3: `"button": null`, `"button": "5"`, and `"description": null` all throw. No `try`/`catch` surrounds any `FromJson` call.

- Load path: `FindFileForAircraft` and `ListSavedAircraft` call `value("aircraft_relative_path", ...)` on every file in `mappings/`. One malformed file can therefore break loading for every aircraft. Calls originate from the flight loop, `XPLM_MSG_PLANE_LOADED`, and CEF bridge callbacks, so an exception likely terminates X-Plane.
- `LoadOrCreateAircraft` calls `AircraftConfig::FromJson` unguarded.
- Save path: `HandleSaveConfig` runs `AircraftConfig::FromJson` / `GlobalSettings::FromJson` on the UI payload. The UI normally sends correct types, but `NaN` serializes as `null`.
- Same pattern in `ButtonMapping::FromJson`, `LedRule::FromJson`, and `GlobalSettings::FromJson` (e.g., `button_info.enabled: null`, `blink: null`, `dataref: null`).

**Recommendation.**

- Replace `value()` with type-checked reads (`contains` + `is_*`) for every field, falling back to defaults only when the field is absent or the wrong type.
- Wrap file parse + `FromJson` in `ConfigRepository` and bridge handlers in `try`/`catch`; log the file and error.
- Add unit tests with null and wrong-type values for every field.

### 2. Unreadable / invalid files lead to duplicate files and nondeterministic loading

- [ ] Fix

**Finding.** `ReadJsonFile` returns `nullopt` for both "cannot open" (not logged) and "invalid JSON", and callers treat both as "no file". `LoadOrCreateAircraft` only guards the primary filename derived from the *current* UI name:

- If the broken file has a different name (hashed `<name>_<hash>.json`, created under a previous UI name, or named from the path stem), a blank stub is saved immediately under a new filename.
- If the broken file is the primary name, the stub is not saved, but the first UI save calls `AllocateFilenameForAircraft`, which writes `<name>_<hash>.json`.
- Once the original is repaired, two files share the same `aircraft_relative_path`. `FindFileForAircraft` returns whichever `directory_iterator` yields first (unspecified order), so the plugin may load and save to the stub, making either the original or the interim edits appear lost.
- The UI shows no load-failure indication; the error only appears in `Log.txt`.

**Recommendation.**

- If any file in `mappings/` fails to open or parse, do not create or save a stub for an aircraft that has no matching file. Distinguish "missing" from "unreadable".
- Surface load errors to the UI (e.g., a `loadError` field in initial state / `aircraftChanged`) and block aircraft saves until resolved or explicitly overridden.
- Detect and warn when multiple files claim the same `aircraft_relative_path`; choose deterministically (e.g., most recently modified) and log it.
- Log `ifstream` open failures.

### 3. Lossy normalization written back on save

- [ ] Fix

**Finding.** Loading normalizes values, and any subsequent save persists the normalized result:

- Unknown mapping `type` → `command_once`.
- Unknown LED rule `op` → `==`.
- Unrecognized color strings → Green (states and rules).
- `button` clamped to `kButtonCount - 1` (out-of-range entries collapse onto the last button and become duplicates); `mode` clamped to 1–3.
- Unknown top-level, mapping, and rule fields are dropped.
- `schema_version` is persisted as read.

This affects downgrades, hand edits, and typos. It also happens without user action: `LoadOrCreateAircraft` re-saves when the simulator UI name differs from the stored `aircraft_name`.

**Recommendation.**

- Preserve unrecognized values and unknown fields through a round trip (e.g., keep the raw JSON for entries that fail to parse and re-emit it, or merge onto the original document).
- Skip or flag invalid entries instead of coercing them.
- Do not auto-save on name change; update `aircraft_name` in memory and persist on the next explicit save.
- Refuse to save (or warn) when the file's `schema_version` is newer than `kConfigSchemaVersion`.

---

## Medium

### 4. Save reports success without persisting when no aircraft is active

- [ ] Fix

**Finding.** In `HandleSaveConfig`, the relative-path mismatch guard only runs when `active.aircraftRelativePath` is non-empty. With an empty active config, any draft (including one built for aircraft A) is accepted, `SaveAircraft` is skipped, the engine's in-memory config is replaced, `ok: true` is returned, and the UI clears the dirty flag and shows "Configuration saved." The edits are lost on the next aircraft load. Reachable when `ApplyLoadedAircraft` receives an empty relative path (startup, aircraft transitions).

**Recommendation.** Reject aircraft saves when the active relative path is empty, or when the incoming relative path does not exactly match the active one (including empty vs. non-empty). Return an error the UI displays.

### 5. Unsaved UI drafts silently replaced

- [ ] Fix

**Finding.**

- `aircraftChanged` in `ui/app.js` replaces `draftConfig` even when dirty, with no prompt. `XPLM_MSG_PLANE_LOADED` calls `gDetector->Reset()`, so this fires for the *same* aircraft too (flight reset, situation load, aircraft reload).
- The same handler calls `renderAll(false)`, which clears `isGlobalDirty` while leaving edited `draftGlobal` values in place. Global edits remain visible but are no longer sent on the next save and are discarded when the window closes.
- Copy From builds its result from the saved active config (`m_engine.ActiveAircraftConfig()` in `HandleCopyFromAircraft`), not the UI draft. Unsaved LED rule / state / brightness edits are reverted even with "include lighting" unchecked; the confirmation dialog only mentions mappings.

**Recommendation.**

- On `aircraftChanged`, if the draft is dirty and the relative path is unchanged, keep the draft (or prompt). If the aircraft changed, notify the user that unsaved changes were discarded.
- Only clear `isAircraftDirty` on aircraft change; leave `isGlobalDirty` and `draftGlobal` intact.
- Apply Copy From to the current UI draft: send the draft to the bridge, or return only the copied sections and merge them client-side.

### 6. Write durability

- [ ] Fix

**Finding.** `WriteJsonAtomic` does not `fsync` the temp file or the parent directory before/after `rename`, and does not check errors from the implicit `close()`. On ext4 with `auto_da_alloc` the rename-over pattern is mostly protected, but a power loss or kernel crash can leave a zero-length or stale file. A zero-length file is invalid JSON and feeds into finding 2. No backup copy is kept. `rename` also replaces a symlinked `mappings/*.json` with a regular file.

**Recommendation.**

- `fsync` the temp file, explicitly `close()` and check for errors, `rename`, then `fsync` the directory.
- Keep a rotating backup (e.g., copy the existing file to `<name>.json.bak` before replacing). Exclude `.bak` from directory scans (already excluded by the `.json` extension check).
- Resolve symlinks before writing, or document that symlinked mapping files are replaced.

---

## Low

### 7. Corrupt `settings.json` overwritten with defaults

- [ ] Fix

**Finding.** `LoadGlobalSettings` returns defaults without writing when `settings.json` is invalid. The next global-settings save replaces the corrupt but repairable file with defaults plus the one changed field.

**Recommendation.** Same approach as finding 2: surface the error, back up the corrupt file (e.g., `settings.json.corrupt-<timestamp>`) before any overwrite, or block global saves until resolved.

### 8. Aircraft identity tied to exact `acf_relative_path`

- [ ] Fix

**Finding.** Files are matched by exact `sim/aircraft/view/acf_relative_path` string (read with a 512-byte limit). Moving or renaming an aircraft folder creates a new blank stub. The old mappings remain on disk and are recoverable via Copy From, but appear lost.

**Recommendation.** When no exact match exists, offer to adopt a saved file whose `aircraft_name` or path stem matches (UI prompt), rather than silently creating a stub.

### 9. Partial success in `HandleSaveConfig`

- [ ] Fix

**Finding.** `settings.json` is written before the aircraft file. If the aircraft write fails, the response is `ok: false` but global settings are already committed and applied.

**Recommendation.** Validate both payloads first, write the aircraft file first (higher value), and report per-section results so the UI can clear dirty flags independently.

---

## Testing

- [ ] Add `ConfigRepository` tests for: invalid JSON in primary and non-primary files, unreadable files, duplicate `aircraft_relative_path`, null/wrong-type fields, unknown enum values round-trip, newer `schema_version`.
- [ ] Add `BrowserBridge` tests for: save with empty active relative path, save with mismatched relative path, malformed payload types, Copy From preserving draft lighting.
- [ ] Update `README.md` and `documentation/` when behavior changes (load-error reporting, backups, save rejection rules).
