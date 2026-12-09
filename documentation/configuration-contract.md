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

# X52 Pro Plugin Configuration Contract (`x52-plugin`)

This document is the authoritative schema and behavioral specification for the JSON configuration files read and written by `x52-plugin` (`com.kyleross.x52plugin`), the Linux X-Plane 12 plugin for the Saitek / Logitech G X52 Pro HOTAS.

It is shipped into the installed plugin directory as `AGENTS.md` so automated agents and external tools can inspect, create, or modify plugin configurations reliably without requiring the plugin source tree.

---

## 1. Directory Layout & File Discovery

When installed, the plugin resides at `<X-Plane 12>/Resources/plugins/x52-plugin/` (referred to below as the plugin root `.`).

```text
<X-Plane 12>/Resources/plugins/x52-plugin/
├── AGENTS.md              # This configuration contract
├── lin_x64/
│   └── x52-plugin.xpl     # Plugin binary
├── ui/                    # In-sim CEF configuration UI assets
├── settings.json          # Global plugin preferences (1 file)
└── mappings/
    └── <aircraft>.json    # Per-aircraft mappings and lighting (1 file per .acf)
```

Relative to the plugin root:
- X-Plane's `Resources/plugins/` directory is `..`
- X-Plane's root directory (`<X-Plane 12>/`) is `../../..`
- Static X-Plane reference lists are `../Commands.txt` and `../DataRefs.txt`

### Aircraft File Matching & Naming Rules

- **Matching is by content, not filename:** The plugin scans every regular `*.json` file directly inside `mappings/` and selects the file whose top-level `aircraft_relative_path` string **exactly matches** X-Plane's `sim/aircraft/view/acf_relative_path` dataref (case-sensitive, forward slashes, relative to `<X-Plane 12>/`, e.g. `Aircraft/Laminar Research/Cessna 172 SP/Cessna_172SP.acf`).
- **Never create duplicate files for the same aircraft:** Before creating a new file in `mappings/`, scan all existing `mappings/*.json` files for a matching `aircraft_relative_path` and edit that file in place.
- **Filename convention when creating a new file:**
  1. Take `aircraft_name` (or the `.acf` filename stem if `aircraft_name` is empty).
  2. Replace any contiguous run of characters outside `[A-Za-z0-9_-]` with a single `_`, strip leading/trailing `_`, default to `"aircraft"` if empty, and truncate to at most 64 characters.
  3. Use `mappings/<sanitized_stem>.json`. If that filename already exists for a different aircraft, append `_<8-char-lowercase-hex-fnv1a32-of-aircraft_relative_path>.json`.
- **Non-`.json` files** (such as `*.json.bak` or `*.tmp`) are ignored by the plugin's directory scan.

### Operational Rules for External Editors & Agents

1. **Strict JSON types (critical):** Every field MUST have the exact JSON type specified in this contract. Do **not** write `null` for non-optional fields (such as `button`, `mode`, `shifted`, `description`, `target`, `enter_command`, `leave_command`, `dataref`, `blink`, `schema_version`, or any field in `settings.json`). Only `mappings[].value`, `mappings[].min`, and `mappings[].max` accept `null`. Type mismatches or unexpected `null` values can cause JSON deserialization errors when the plugin loads the file.
2. **Atomic writes:** Write changes to a temporary file (e.g., `<target>.json.tmp`) and rename it over the destination so the plugin never reads a partially written file.
3. **When changes take effect:**
   - `settings.json` is loaded on plugin enable.
   - `mappings/*.json` is loaded when an aircraft loads (`XPLM_MSG_PLANE_LOADED`) or changes.
   - If X-Plane is running, reload the aircraft (or restart X-Plane) for external edits to `mappings/*.json` to take effect, and restart X-Plane / reload plugins for external edits to `settings.json`.
   - Do not edit files while the in-sim **X52 Pro Config** window has unsaved changes; clicking **Save** in the UI will overwrite the file with the UI's in-memory draft.
4. **Preserve user data:** Keep existing mappings, LED states, and LED rules intact unless explicitly asked to modify or replace them.
5. **Avoid double-firing with X-Plane Joystick Settings:** X-Plane still receives raw HID button presses from the X52 Pro alongside this plugin (analog flight axes and Main POV 1 are intentionally left to X-Plane). Any button mapped in `mappings/*.json` should be assigned **Do Nothing** in X-Plane's Joystick Settings.

---

## 2. Per-Aircraft Configuration (`mappings/<aircraft>.json`)

### Top-Level Schema

| Field | Type | Required | Default | Description |
| :--- | :--- | :--- | :--- | :--- |
| `schema_version` | `integer` | Yes | `1` | Schema version. Must be `1`. |
| `aircraft_relative_path` | `string` | Yes | `""` | Exact canonical X-Plane `.acf` path from `sim/aircraft/view/acf_relative_path` (max 512 bytes, forward slashes, relative to `<X-Plane 12>/`). Used as the primary key. |
| `aircraft_name` | `string` | Yes | `.acf` stem | Human-readable aircraft display name from `sim/aircraft/view/acf_ui_name`. Shown in the UI. |
| `mfd` | `object` | Yes | `{"brightness": 100}` | Per-aircraft MFD settings. |
| `mfd.brightness` | `integer` | Yes | `100` | MFD backlight brightness, `0` (off) to `128` (maximum). Clamped to `[0, 128]`. |
| `leds` | `object` | Yes | See below | Per-aircraft LED brightness, per-mode default states, and dataref-driven LED rules. |
| `leds.brightness` | `integer` | Yes | `100` | Global LED intensity for this aircraft, `0` (off) to `128` (maximum). Clamped to `[0, 128]`. |
| `leds.modes` | `object` | Yes | Keys `"1"`, `"2"`, `"3"` | Per-mode LED configuration keyed by mode number string (`"1"`, `"2"`, `"3"`). |
| `modes` | `object` | Optional | Keys `"1"`, `"2"`, `"3"` | Per-mode one-off enter/leave X-Plane commands keyed by mode number string (`"1"`, `"2"`, `"3"`). |
| `mappings` | `array<ButtonMapping>` | Yes | `[]` | List of button action bindings across all modes and shift states. |

> **Legacy schema note:** On read, the plugin accepts a legacy flat `leds.states` / `leds.rules` format if `leds.modes` is absent, copying `states` across all 3 modes and placing rules in Mode 1 (or the rule's optional `mode` field). Always emit the canonical `leds.modes["1" | "2" | "3"]` structure when creating or updating files.

---

### `mappings[]` — Button Mapping Objects

Each element in `mappings` binds one `(button, mode, shifted)` slot to an X-Plane command or writable DataRef action.

| Field | Type | Required | Default | Constraints / Semantics |
| :--- | :--- | :--- | :--- | :--- |
| `button` | `integer` | Yes | `0` | 0-indexed physical button ID (`0`–`38`, clamped to `[0, 38]`). Must be a mappable button (see [Button ID Reference](#button-id-reference)). |
| `mode` | `integer` | Yes | `1` | Hardware rotary mode selector position: `1`, `2`, or `3` (clamped to `[1, 3]`). |
| `shifted` | `boolean` | Yes | `false` | `false` = unshifted (`M1`/`M2`/`M3`); `true` = Pinky Switch held (`S1`/`S2`/`S3`). |
| `description` | `string` | Yes | `""` | Label shown on MFD line 2 when the button is pressed or previewed in Button Info mode. Falls back to `target` if empty. Non-ASCII characters are transliterated to 7-bit ASCII; labels longer than 16 characters scroll automatically on the MFD. |
| `type` | `string` (enum) | Yes | `"command_once"` | Action behavior. One of: `"command_once"`, `"command_hold"`, `"set_dataref"`, `"adjust_dataref"`, `"adjust_dataref_with_wrap"`. (Legacy alias `"command"` is accepted on read as `"command_once"`, but always write `"command_once"`.) |
| `target` | `string` | Yes | `""` | X-Plane command path (for `command_*`) or writable DataRef path (for `*_dataref`). Supports 0-based array indexing `dataref_path[N]` for `int[]` and `float[]` datarefs. |
| `value` | `number \| null` | Conditional | `null` | Required numeric value for `set_dataref` (assigned value) and `adjust_dataref` / `adjust_dataref_with_wrap` (signed delta added on each press). Set to `null` for `command_once` and `command_hold`. |
| `min` | `number \| null` | Conditional | `null` | Optional lower clamp bound for `adjust_dataref`. **Required** (with `min < max`) for `adjust_dataref_with_wrap`. Set to `null` for other types. |
| `max` | `number \| null` | Conditional | `null` | Optional upper clamp bound for `adjust_dataref`. **Required** (with `min < max`) for `adjust_dataref_with_wrap`. Set to `null` for other types. |

#### Uniqueness & Runtime Execution Semantics

- **Uniqueness:** Each `(button, mode, shifted)` triple MUST be unique within `mappings`. At runtime, the plugin executes the first matching entry; the in-sim UI blocks saving if duplicates exist.
- **`command_once`:** Calls `XPLMCommandOnce(cmd)` on button press.
- **`command_hold`:** Calls `XPLMCommandBegin(cmd)` on press and `XPLMCommandEnd(cmd)` on release. The active command handle is tracked per physical button so releasing after a Mode or Pinky Shift change still ends the started command. All held commands are ended if Button Info engages, the Config UI opens, the device disconnects, or the aircraft changes.
- **`set_dataref`:** Writes `value` to the writable DataRef `target` on press.
  - Scalar dispatch order: `double` → `float` → `int` (rounded with `std::lround`).
  - Array dispatch (`target` ends in `[N]` where `N >= 0`): `float[]` → `int[]` (rounded with `std::lround`).
  - Read-only, missing, or non-numeric (`byte[]`) datarefs fail without crashing and log an error to `Log.txt`.
- **`adjust_dataref`:** Reads the current numeric value of `target`, computes `next = current + value`, clamps `next` to `min` (if non-null) and `max` (if non-null), and writes `next` back.
- **`adjust_dataref_with_wrap`:** Reads `target`, computes `next = current + value`:
  - When both `min` and `max` are non-null and `min < max`: if `next > max + 1e-6`, wraps to `min`; if `next < min - 1e-6`, wraps to `max`; otherwise clamps to `[min, max]`.
  - If `min` or `max` is `null`, or `min >= max`, falls back to non-wrapping clamp (note: the in-sim UI requires both `min` and `max` with `min < max` to save).

---

### Button ID Reference

All 39 0-indexed hardware buttons from the X52 Pro HID report (`0`–`38`). Analog axes and **Main POV 1** are not in this table and remain handled natively by X-Plane.

| ID | Hardware Label | Category | Associated LED | Notes |
| :---: | :--- | :--- | :--- | :--- |
| `0` | Trigger Stage 1 | Mappable | — | First detent of main trigger |
| `1` | Fire | Mappable | `fire` | Covered safety-guard fire button on stick |
| `2` | Button A | Mappable | `fire_a` | Stick top-left button |
| `3` | Button B | Mappable | `fire_b` | Stick top-right button |
| `4` | Button C | Mappable | — | Stick thumb button |
| `5` | Pinky Switch | **Modifier (Unmappable)** | — | Controls `shifted: true/false` state; ignored by `MappingEngine` |
| `6` | Button D | Mappable | `fire_d` | Throttle thumb button |
| `7` | Button E | Mappable | `fire_e` | Throttle upper button |
| `8` | Toggle T1 (Up) | Mappable | `t1_t2` | Stick base left toggle up |
| `9` | Toggle T2 (Down) | Mappable | `t1_t2` | Stick base left toggle down |
| `10` | Toggle T3 (Up) | Mappable | `t3_t4` | Stick base middle toggle up |
| `11` | Toggle T4 (Down) | Mappable | `t3_t4` | Stick base middle toggle down |
| `12` | Toggle T5 (Up) | Mappable | `t5_t6` | Stick base right toggle up |
| `13` | Toggle T6 (Down) | Mappable | `t5_t6` | Stick base right toggle down |
| `14` | Trigger Stage 2 | Mappable | — | Full pull of main trigger (Stage 1 also remains asserted) |
| `15` | Mouse Click | Conditional | — | Ignored by `MappingEngine` when `settings.json` has `mouse.enabled: true` (acts as Left Click) |
| `16` | Scroll Wheel Down | Conditional | — | Ignored by `MappingEngine` when `mouse.enabled: true` (acts as Scroll Down) |
| `17` | Scroll Wheel Up | Conditional | — | Ignored by `MappingEngine` when `mouse.enabled: true` (acts as Scroll Up) |
| `18` | Scroll Wheel Press | Conditional | — | Ignored by `MappingEngine` when `mouse.enabled: true` AND `mouse.scroll_click_right_click: true` (acts as Right Click) |
| `19` | POV 2 North | Mappable | `pov_2` | Stick lower 4-way hat Up |
| `20` | POV 2 East | Mappable | `pov_2` | Stick lower 4-way hat Right |
| `21` | POV 2 South | Mappable | `pov_2` | Stick lower 4-way hat Down |
| `22` | POV 2 West | Mappable | `pov_2` | Stick lower 4-way hat Left |
| `23` | Throttle Hat North | Mappable | — | Throttle index-finger 4-way hat Up |
| `24` | Throttle Hat East | Mappable | — | Throttle index-finger 4-way hat Right |
| `25` | Throttle Hat South | Mappable | — | Throttle index-finger 4-way hat Down |
| `26` | Throttle Hat West | Mappable | — | Throttle index-finger 4-way hat Left |
| `27` | Mode 1 | **Modifier (Unmappable)** | — | Rotary mode dial position 1; ignored by `MappingEngine` |
| `28` | Mode 2 | **Modifier (Unmappable)** | — | Rotary mode dial position 2; ignored by `MappingEngine` |
| `29` | Mode 3 | **Modifier (Unmappable)** | — | Rotary mode dial position 3; ignored by `MappingEngine` |
| `30` | Button Info (i) | **Modifier (Unmappable)** | `button_info` | Throttle `i` button; engages safe-mode MFD preview when `button_info.enabled: true` |
| `31` | MFD Function | **Firmware-Reserved (Unmappable)** | — | Left MFD wheel press; owned by firmware clock/stopwatch |
| `32` | MFD Start/Stop | **Firmware-Reserved (Unmappable)** | — | MFD stopwatch start/stop; owned by firmware |
| `33` | MFD Reset | **Firmware-Reserved (Unmappable)** | — | MFD stopwatch reset; owned by firmware |
| `34` | MFD PgUp | Mappable | — | Left MFD scroll wheel up |
| `35` | MFD PgDn | Mappable | — | Left MFD scroll wheel down |
| `36` | MFD Wheel Up | Mappable | — | Right MFD scroll wheel up |
| `37` | MFD Wheel Down | Mappable | — | Right MFD scroll wheel down |
| `38` | MFD Wheel Select | Mappable | — | Right MFD scroll wheel press |

---

### `leds.modes["1" | "2" | "3"]` — Per-Mode LED States & Rules

Each mode object (`"1"`, `"2"`, `"3"`) contains:
- `states` (`object`, required): Map of LED key → default static color string for that mode. Missing keys fall back to their default color.
- `state_blinks` (`object`, optional): Map of LED key → `boolean` indicating whether that LED's default state blinks at 2 Hz when no rule matches and its color is not `"off"`. Defaults to `false` for all LEDs; omitted when all are `false`.
- `rules` (`object`, optional): Map of LED key → ordered `array<LedRule>`. Keys with no rules may be omitted (and `rules` itself may be omitted when empty).

#### LED Identifier Reference

| LED Key | Color Capability | Valid Color Values | Default | Physical Location / Button(s) |
| :--- | :--- | :--- | :--- | :--- |
| `fire` | Single-color | `"off"`, `"on"` | `"on"` | Fire button (`1`) |
| `fire_a` | Bi-color | `"off"`, `"red"`, `"amber"`, `"green"` | `"green"` | Button A (`2`) |
| `fire_b` | Bi-color | `"off"`, `"red"`, `"amber"`, `"green"` | `"green"` | Button B (`3`) |
| `pov_2` | Bi-color | `"off"`, `"red"`, `"amber"`, `"green"` | `"green"` | POV 2 hat (`19`–`22`) |
| `fire_d` | Bi-color | `"off"`, `"red"`, `"amber"`, `"green"` | `"green"` | Button D (`6`) |
| `fire_e` | Bi-color | `"off"`, `"red"`, `"amber"`, `"green"` | `"green"` | Button E (`7`) |
| `button_info` | Bi-color | `"off"`, `"red"`, `"amber"`, `"green"` | `"green"` | Button Info (`i`) button (`30`). Legacy `"clutch"` key is also accepted on read. |
| `throttle` | Single-color | `"off"`, `"on"` | `"on"` | Throttle grip illumination |
| `t1_t2` | Bi-color | `"off"`, `"red"`, `"amber"`, `"green"` | `"green"` | Toggle T1/T2 (`8`, `9`) |
| `t3_t4` | Bi-color | `"off"`, `"red"`, `"amber"`, `"green"` | `"green"` | Toggle T3/T4 (`10`, `11`) |
| `t5_t6` | Bi-color | `"off"`, `"red"`, `"amber"`, `"green"` | `"green"` | Toggle T5/T6 (`12`, `13`) |

> **Color sanitization:** On single-color LEDs (`fire`, `throttle`), any color other than `"off"` is sanitized to `"on"`. On bi-color LEDs, `"on"` is sanitized to `"green"`. Always write the canonical lowercase color names shown above.

#### `LedRule` Object Schema

Each element in `leds.modes.<mode>.rules.<led_key>[]`:

| Field | Type | Required | Default | Constraints / Semantics |
| :--- | :--- | :--- | :--- | :--- |
| `dataref` | `string` | Yes | `""` | Numeric X-Plane DataRef path (readable; need not be writable). Supports scalar (`int`, `float`, `double`) and 0-based indexed array (`dataref_path[N]` for `int[]`, `float[]`). |
| `op` | `string` (enum) | Yes | `"=="` | Comparison operator: `"=="`, `"!="`, `">"`, `">="`, `"<"`, `"<="`. (Alias `"="` accepted on read for `"=="`.) |
| `value` | `number` | Yes | `1.0` | Threshold/target numeric value to compare against. |
| `color` | `string` (enum) | Yes | `"green"` | Color applied when the rule matches (sanitized per LED capability: `"off"`/`"on"` for single-color, `"off"`/`"red"`/`"amber"`/`"green"` for bi-color). |
| `blink` | `boolean` | Yes | `false` | When `true` and `color != "off"`, toggles the LED between `color` and `"off"` at 2 Hz (0.25 s on / 0.25 s off). |

#### LED Rule Evaluation Semantics

- Rules for the active mode are evaluated at **20 Hz** (every 0.05 s), plus immediately on mode change or blink phase flip.
- Rules for each LED are evaluated **top-to-bottom (index 0 first); the first matching rule wins**.
- If no rule matches (or a rule's dataref is empty, unresolved, or non-numeric), that rule is skipped and the LED falls back to `leds.modes.<mode>.states.<led_key>` (and blinks at 2 Hz if `leds.modes.<mode>.state_blinks.<led_key>` is `true` and the default color is not `"off"`).
- Floating-point comparisons use epsilon `1e-5`:
  - `==`: `|actual - value| <= 1e-5`
  - `!=`: `|actual - value| > 1e-5`
  - `>`: `actual > value + 1e-5`
  - `>=`: `actual >= value - 1e-5`
  - `<`: `actual < value - 1e-5`
  - `<=`: `actual <= value + 1e-5`
- Unresolved datarefs (e.g., custom aircraft datarefs registered after initial load) are retried every 2.0 s and immediately on `XPLM_MSG_DATAREFS_ADDED`.

---

### `modes["1" | "2" | "3"]` — Per-Mode Description and Enter/Leave Commands

Each mode object (`"1"`, `"2"`, `"3"`) contains an optional description and optional one-off X-Plane command paths executed on mode transitions:

| Field | Type | Required | Default | Constraints / Semantics |
| :--- | :--- | :--- | :--- | :--- |
| `description` | `string` | No | `""` | Optional mode description displayed on MFD line 1 while this mode is active (horizontally scrolled if wider than 16 characters; left blank if empty). |
| `enter_command` | `string` | No | `""` | X-Plane command path executed via `XPLMCommandOnce` when entering this mode (or when the plugin starts / loads an aircraft while already in this mode). Empty or whitespace-only disables the action. |
| `leave_command` | `string` | No | `""` | X-Plane command path executed via `XPLMCommandOnce` when leaving this mode. Empty or whitespace-only disables the action. |

#### Mode Transition Execution Semantics

- **Order on switch:** When switching from mode `A` to mode `B`, `modes[A].leave_command` (if non-empty) is dispatched **before** `modes[B].enter_command` (if non-empty).
- **Startup / aircraft load:** When the controller first reports its initial mode for the loaded aircraft, `modes[initial_mode].enter_command` (if non-empty) is dispatched.
- **Suppression:** Mode transition commands are suppressed while the **X52 Pro Config** window is open or Button Info safe mode is engaged. Saving configuration in the UI does not re-fire the active mode's `enter_command`.

---

### Complete Example: `mappings/Cessna_172SP.json`

```json
{
  "schema_version": 1,
  "aircraft_relative_path": "Aircraft/Laminar Research/Cessna 172 SP/Cessna_172SP.acf",
  "aircraft_name": "Cessna Skyhawk",
  "mfd": {
    "brightness": 80
  },
  "leds": {
    "brightness": 64,
    "modes": {
      "1": {
        "states": {
          "fire": "on",
          "fire_a": "green",
          "fire_b": "green",
          "pov_2": "green",
          "fire_d": "green",
          "fire_e": "green",
          "button_info": "green",
          "throttle": "on",
          "t1_t2": "green",
          "t3_t4": "green",
          "t5_t6": "green"
        },
        "rules": {
          "fire_b": [
            {
              "dataref": "sim/cockpit2/autopilot/servos_on",
              "op": "==",
              "value": 1.0,
              "color": "green",
              "blink": false
            },
            {
              "dataref": "sim/cockpit2/autopilot/servos_on",
              "op": "==",
              "value": 0.0,
              "color": "red",
              "blink": false
            }
          ],
          "t5_t6": [
            {
              "dataref": "sim/cockpit2/annunciators/low_voltage",
              "op": "==",
              "value": 1.0,
              "color": "amber",
              "blink": true
            }
          ]
        }
      },
      "2": {
        "states": {
          "fire": "on",
          "fire_a": "amber",
          "fire_b": "amber",
          "pov_2": "amber",
          "fire_d": "amber",
          "fire_e": "amber",
          "button_info": "green",
          "throttle": "on",
          "t1_t2": "amber",
          "t3_t4": "amber",
          "t5_t6": "amber"
        }
      },
      "3": {
        "states": {
          "fire": "on",
          "fire_a": "red",
          "fire_b": "red",
          "pov_2": "red",
          "fire_d": "red",
          "fire_e": "red",
          "button_info": "green",
          "throttle": "on",
          "t1_t2": "red",
          "t3_t4": "red",
          "t5_t6": "red"
        }
      }
    }
  },
  "modes": {
    "1": {
      "description": "Takeoff / Climb",
      "enter_command": "",
      "leave_command": ""
    },
    "2": {
      "description": "Cruise",
      "enter_command": "sim/autopilot/heading",
      "leave_command": ""
    },
    "3": {
      "description": "",
      "enter_command": "",
      "leave_command": ""
    }
  },
  "mappings": [
    {
      "button": 3,
      "mode": 1,
      "shifted": false,
      "description": "AP Toggle",
      "type": "command_once",
      "target": "sim/autopilot/servos_toggle",
      "value": null,
      "min": null,
      "max": null
    },
    {
      "button": 8,
      "mode": 1,
      "shifted": false,
      "description": "Trim Nose Up",
      "type": "command_hold",
      "target": "sim/flight_controls/pitch_trim_up",
      "value": null,
      "min": null,
      "max": null
    },
    {
      "button": 12,
      "mode": 1,
      "shifted": false,
      "description": "Panel Bright +",
      "type": "adjust_dataref",
      "target": "sim/cockpit2/switches/instrument_brightness_ratio[0]",
      "value": 0.1,
      "min": 0.0,
      "max": 1.0
    },
    {
      "button": 13,
      "mode": 1,
      "shifted": false,
      "description": "Nav Light On",
      "type": "set_dataref",
      "target": "sim/cockpit2/switches/navigation_lights_on",
      "value": 1.0,
      "min": null,
      "max": null
    }
  ]
}
```

---

## 3. Global Settings (`settings.json`)

`settings.json` resides directly in the plugin root (`./settings.json`) and applies across all aircraft.

### Schema

| Field | Type | Required | Default | Constraints / Semantics |
| :--- | :--- | :--- | :--- | :--- |
| `schema_version` | `integer` | Yes | `1` | Schema version. Must be `1`. |
| `button_info` | `object` | Yes | See below | Button Info (`i`) safe-mode preview behavior. Legacy `"clutch"` object key is also accepted on read. |
| `button_info.enabled` | `boolean` | Yes | `true` | Enables Button Info (button `30`) safe mode. When engaged, pressing mapped buttons previews their MFD description without firing into X-Plane, and line 3 shows `[Button Info]`. |
| `button_info.latched` | `boolean` | Yes | `false` | `false` = momentary (engaged while Button Info is held); `true` = latched (toggles on each Button Info press). |
| `clock` | `object` | Yes | See below | MFD Clock 1/2/3 and Date synchronization settings. |
| `clock.source` | `string` (enum) | Yes | `"system"` | Base time/date source for Clock 1 and Date: `"system"` (OS UTC clock) or `"simulator"` (X-Plane `sim/time/zulu_time_sec` and `sim/time/local_date_days`, falling back to system UTC if unavailable). |
| `clock.clock1_24h` | `boolean` | Yes | `true` | `true` = 24-hour format for Clock 1; `false` = 12-hour format. |
| `clock.clock2_mode` | `string` (enum) | Yes | `"fixed"` | Offset mode for Clock 2: `"fixed"` (uses `clock2_offset_minutes`) or `"simulator_local"` (dynamically tracks offset from X-Plane `sim/time/local_time_sec`; alias `"local"` accepted on read). |
| `clock.clock2_offset_minutes` | `integer` | Yes | `0` | Signed minute offset from Clock 1 when `clock2_mode == "fixed"`. Clamped to `[-1440, 1440]`; hardware wraps offsets beyond `±1023` modulo `1440`. Ignored at runtime when `clock2_mode == "simulator_local"`. |
| `clock.clock2_24h` | `boolean` | Yes | `true` | `true` = 24-hour format for Clock 2; `false` = 12-hour format. |
| `clock.clock3_mode` | `string` (enum) | Yes | `"fixed"` | Offset mode for Clock 3: `"fixed"` or `"simulator_local"`. |
| `clock.clock3_offset_minutes` | `integer` | Yes | `0` | Signed minute offset from Clock 1 when `clock3_mode == "fixed"`. Clamped to `[-1440, 1440]`. |
| `clock.clock3_24h` | `boolean` | Yes | `true` | `true` = 24-hour format for Clock 3; `false` = 12-hour format. |
| `clock.date_format` | `string` (enum) | Yes | `"MMDDYY"` | MFD date display order: `"DDMMYY"`, `"MMDDYY"`, or `"YYMMDD"`. (Hyphenated aliases `"DD-MM-YY"`, `"MM-DD-YY"`, `"YY-MM-DD"` accepted on read.) |
| `mouse` | `object` | Yes | See below | Linux `/dev/uinput` throttle ministick & scroll wheel mouse emulation. |
| `mouse.enabled` | `boolean` | Yes | `true` | Enables OS-level virtual mouse emulation. When `true`, buttons `15` (Mouse Click), `16` (Scroll Down), and `17` (Scroll Up) are captured by mouse emulation and ignored by `MappingEngine`. |
| `mouse.speed` | `integer` | Yes | `20` | Pointer speed, `1`–`100` (clamped to `[1, 100]`). Maps linearly from `100` px/s (`1`) to `1800` px/s (`100`) with a 1.5 response curve; pointer velocity ramps smoothly from zero and between stick deflection levels while stopping immediately when centered. |
| `mouse.deadzone` | `integer` | Yes | `1` | Center deadzone radius on the 0–15 ministick axis, `0`–`4` (clamped to `[0, 4]`). |
| `mouse.rotation_degrees` | `integer` (enum) | Yes | `0` | Clockwise axis rotation applied to ministick X/Y before inversion: `0`, `90`, `180`, or `270`. Any other integer sanitizes to `0`. |
| `mouse.invert_x` | `boolean` | Yes | `false` | Invert horizontal pointer axis (applied after rotation). |
| `mouse.invert_y` | `boolean` | Yes | `false` | Invert vertical pointer axis (applied after rotation). |
| `mouse.invert_scroll` | `boolean` | Yes | `false` | Invert throttle scroll wheel direction. |
| `mouse.scroll_click_right_click` | `boolean` | Yes | `true` | When `true` and `mouse.enabled` is `true`, Button `18` (Scroll Wheel Press) acts as Right Click and is suppressed from `MappingEngine`. When `false`, Button `18` can be mapped normally. |

### Complete Example: `settings.json`

```json
{
  "schema_version": 1,
  "button_info": {
    "enabled": true,
    "latched": false
  },
  "clock": {
    "source": "simulator",
    "clock1_24h": true,
    "clock2_mode": "simulator_local",
    "clock2_offset_minutes": 0,
    "clock2_24h": false,
    "clock3_mode": "fixed",
    "clock3_offset_minutes": -300,
    "clock3_24h": true,
    "date_format": "YYMMDD"
  },
  "mouse": {
    "enabled": true,
    "speed": 25,
    "deadzone": 1,
    "rotation_degrees": 0,
    "invert_x": false,
    "invert_y": false,
    "invert_scroll": false,
    "scroll_click_right_click": true
  }
}
```

---

## 4. Discovering X-Plane Commands, DataRefs & Aircraft Identity

When creating or updating `mappings/*.json` autonomously, **never guess** command or dataref paths. Gather the exact catalog from X-Plane's static files, the target aircraft's files, and (whenever X-Plane is running) X-Plane's built-in Local Web API.

### Source 1: Static Simulator Reference Files (Always Available)

Located one directory up from the plugin root (`../` = `<X-Plane 12>/Resources/plugins/`):

1. **`../Commands.txt`** (~3,100+ standard simulator commands)
   - Format: `<command_path><whitespace><description>` (one per line, strip `\r`, skip blank lines).
   - Example: `sim/autopilot/servos_toggle    Servos toggle.`
2. **`../DataRefs.txt`** (~5,600+ standard simulator datarefs)
   - Format: Tab-separated columns:
     `<path>\t<type>\t<writable (y|n)>\t<units>\t<description>`
   - Skip the first line if it starts with a digit (version header such as `2 1210 ...`).
   - Check column 3 (`y` = writable) before using a dataref in `set_dataref` / `adjust_dataref*`. Read-only (`n`) datarefs are valid for `leds.modes.*.rules` but cannot be written by button mappings.
   - Check column 2 (`int`, `float`, `double`, `int[N]`, `float[N]`, `byte[N]`). Array datarefs require an explicit `[index]` suffix (e.g., `sim/cockpit2/switches/instrument_brightness_ratio[0]`); `byte[N]` datarefs are not numeric and cannot be used in button mappings or LED rules.

### Source 2: X-Plane Local Web API (Live Simulator, Custom Aircraft & Third-Party Plugins)

Static `Commands.txt` and `DataRefs.txt` **do not** include custom commands or datarefs registered by third-party plugins or aircraft-specific Lua/SASL/C++ systems.

X-Plane 12.1.4+ hosts a built-in **Local Web API** on `http://127.0.0.1:8086` by default (configurable via X-Plane's `--web_server_port=<port>` CLI flag; if unsure, inspect `tr '\0' ' ' < /proc/$(pgrep -f X-Plane | head -n1)/cmdline` for `--web_server_port`).

#### Live Endpoints

1. **List all live registered commands:**
   ```bash
   curl -s -H "Accept: application/json" http://127.0.0.1:8086/api/v2/commands
   ```
   Response shape:
   ```json
   {
     "data": [
       { "id": 123, "name": "sim/autopilot/servos_toggle", "description": "Servos toggle." }
     ]
   }
   ```
2. **List all live registered datarefs:**
   ```bash
   curl -s -H "Accept: application/json" http://127.0.0.1:8086/api/v2/datarefs
   ```
   Response shape:
   ```json
   {
     "data": [
       { "id": 456, "name": "sim/cockpit2/autopilot/servos_on", "value_type": "int", "is_writable": false }
     ]
   }
   ```
3. **Read a live dataref's current value** (useful for verifying active aircraft identity or inspecting switch/annunciator values for LED rules):
   ```bash
   curl -s -H "Accept: application/json" "http://127.0.0.1:8086/api/v2/datarefs/<id>/value"
   ```
   Note: `data` (`byte[]`) datarefs such as `sim/aircraft/view/acf_relative_path` and `sim/aircraft/view/acf_ui_name` are returned base64-encoded by the Web API and must be base64-decoded (stripping trailing NUL bytes).

### Merging Static Files with Live Web API Data

To build the most complete and accurate catalog (matching how `x52-plugin` merges its own internal catalog):

1. **Commands merge:**
   - Parse `../Commands.txt` into a map keyed by command `path` (`{path, description}`).
   - If the Local Web API is reachable, fetch `GET /api/v2/commands` and merge by `name`:
     - Add any command whose `name` is not already in the map.
     - If already present and the static `description` is empty, fill in the Web API `description`.
2. **DataRefs merge:**
   - Parse `../DataRefs.txt` into a map keyed by dataref `path` (`{path, type, writable, units, description}`).
   - If the Local Web API is reachable, fetch `GET /api/v2/datarefs` and merge by `name`:
     - Add any dataref whose `name` is not already in the map (using `value_type` and `is_writable`).
     - If already present, update `type` (from `value_type`, when non-empty) and `writable` (from `is_writable`) to reflect live runtime truth while **preserving** the `description` and `units` from `DataRefs.txt`.

#### Example Merge Script (Python 3, standard library only)

Run from the plugin root (`<X-Plane 12>/Resources/plugins/x52-plugin/`):

```python
import json, urllib.request
from pathlib import Path

plugins_dir = Path("..").resolve()
port = 8086  # Override if X-Plane was launched with --web_server_port

# 1. Load static Commands.txt
commands = {}
cmd_file = plugins_dir / "Commands.txt"
if cmd_file.is_file():
    for raw in cmd_file.read_text(errors="replace").splitlines():
        line = raw.strip()
        if not line:
            continue
        parts = line.split(None, 1)
        commands.setdefault(parts[0], parts[1].strip() if len(parts) > 1 else "")

# 2. Load static DataRefs.txt
datarefs = {}
dr_file = plugins_dir / "DataRefs.txt"
if dr_file.is_file():
    lines = dr_file.read_text(errors="replace").splitlines()
    for idx, line in enumerate(lines):
        if idx == 0 and line and line[0].isdigit():
            continue
        if not line:
            continue
        cols = line.split("\t")
        path = cols[0].strip()
        if not path or path in datarefs:
            continue
        datarefs[path] = {
            "type": cols[1].strip() if len(cols) > 1 else "",
            "writable": len(cols) > 2 and cols[2].strip() == "y",
            "units": cols[3].strip() if len(cols) > 3 else "",
            "description": cols[4].strip() if len(cols) > 4 else "",
        }

# 3. Merge live Local Web API (if X-Plane is running)
def fetch_json(endpoint):
    req = urllib.request.Request(
        f"http://127.0.0.1:{port}{endpoint}",
        headers={"Accept": "application/json"},
    )
    with urllib.request.urlopen(req, timeout=2.0) as resp:
        return json.loads(resp.read().decode("utf-8"))

try:
    for item in fetch_json("/api/v2/commands").get("data", []):
        name = item.get("name", "")
        desc = item.get("description", "")
        if name:
            if name not in commands or (not commands[name] and desc):
                commands[name] = desc

    for item in fetch_json("/api/v2/datarefs").get("data", []):
        name = item.get("name", "")
        if not name:
            continue
        live_type = item.get("value_type", "")
        live_writable = bool(item.get("is_writable", False))
        if name not in datarefs:
            datarefs[name] = {
                "type": live_type,
                "writable": live_writable,
                "units": "",
                "description": "Live registered dataref",
            }
        else:
            if live_type:
                datarefs[name]["type"] = live_type
            datarefs[name]["writable"] = live_writable
except Exception as exc:
    print(f"Web API unavailable on port {port} (using static files only): {exc}")

print(f"Merged catalog: {len(commands)} commands, {len(datarefs)} datarefs")
```

### Source 3: Offline Aircraft Inspection (When X-Plane Is Not Running)

If X-Plane is not running and the aircraft uses custom commands or datarefs:
- Inspect the aircraft's cockpit `.obj` files (e.g., `../../../<aircraft_dir>/*_cockpit.obj` or `objects/*cockpit*.obj`) for `ATTR_manip_*` directives, which reference exact command and dataref paths bound to cockpit switches and knobs.
- Inspect Lua/SASL/xLua scripts under `../../../<aircraft_dir>/plugins/` for `create_command(...)`, `find_command(...)`, `create_dataref(...)`, and `find_dataref(...)` calls.
- Obtain `aircraft_relative_path` by locating the `.acf` file under `../../../Aircraft/` and expressing its path relative to `<X-Plane 12>/` (e.g., `Aircraft/Laminar Research/Cirrus Vision SF50/CirrusSF50.acf`).
- Obtain `aircraft_name` from the `P acf/_name ` line inside the `.acf` file (or from an existing `mappings/*.json` file for that aircraft).

---

## 5. Validation Checklist Before Writing

Before finalizing edits to `mappings/<aircraft>.json` or `settings.json`:

1. Valid JSON syntax with root object `{ ... }` (verify with `python3 -m json.tool <file> >/dev/null`).
2. `schema_version` is integer `1`.
3. No `null` values anywhere except `mappings[].value`, `mappings[].min`, and `mappings[].max`.
4. Every `mappings[]` entry has:
   - A mappable `button` ID (not `5`, `27`–`33`, and not `15`–`17` when `mouse.enabled` is `true`, nor `18` when both `mouse.enabled` and `mouse.scroll_click_right_click` are `true`).
   - A unique `(button, mode, shifted)` tuple within the aircraft file.
   - A valid `type` enum and matching `value` / `min` / `max` fields (`min < max` for `adjust_dataref_with_wrap`; non-null numeric `value` for all `*_dataref` types).
   - A verified `target` command or writable numeric DataRef (with `[index]` for array datarefs).
5. Every `leds.modes` key is `"1"`, `"2"`, or `"3"`, every LED key is one of the 11 canonical keys, single-color LEDs (`fire`, `throttle`) use only `"off"` / `"on"`, bi-color LEDs use only `"off"` / `"red"` / `"amber"` / `"green"`, and LED rules are ordered from highest priority to lowest priority.
6. Only one file in `mappings/` contains a given `aircraft_relative_path`.
