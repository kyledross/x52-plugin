# X52 Pro X-Plane 12 Plugin — Architecture & Implementation Plan

> **Status:** Phase 0–4 complete (offline verified; pending physical hardware flight test)  
> **Target Platform:** Ubuntu 26.04 LTS / Linux x86_64 (`lin_x64/x52-plugin.xpl`), X-Plane 12.4.4+ (SDK 4.4.0 / `XPLM440`)  
> **Build Environment:** Docker (`Dockerfile` on `ubuntu:26.04` + `docker-build.sh`), GitHub Actions (`.github/workflows/build.yml`), C++23, CMake, Clang, GoogleTest  
> **License:** Apache License, Version 2.0 (`Copyright 2026 Kyle D. Ross`)  
> **Plugin Signature:** `com.kyleross.x52plugin`

---

## 1. Overview & Finalized Design Decisions

This plugin enables per-aircraft, mode-aware and shifted button mapping, MFD control, and LED control for the Logitech G / Saitek X52 Pro HOTAS in X-Plane 12 on Linux.

1. **Per-Aircraft Mappings (Replacing X-Plane Active Profile Detection):**
   - Because X-Plane provides no public SDK API or reliable live notification for Joystick Active Profiles, mappings are stored **per aircraft**, keyed by `sim/aircraft/view/acf_relative_path` with friendly name from `sim/aircraft/view/acf_ui_name`.
   - When an unconfigured aircraft loads, a blank stubbed aircraft mapping file is created automatically.
   - The UI provides a **"Copy From..."** action (with a Yes/No overwrite confirmation dialog) to copy another configured aircraft's mappings (and optionally lighting) into the current aircraft's draft before saving.
2. **Input Scope (POV 1 & Firmware MFD Clock Controls Out of Scope):**
   - Analog axes and **Main POV 1** (8-way hat) remain mapped directly in X-Plane and are intentionally ignored by the plugin.
   - Hardware modifier inputs (`Mode 1/2/3`, `Pinky`, `Button Info`) and firmware-owned MFD clock/stopwatch controls (`MFD Function` / left MFD wheel press `31`, `MFD Start/Stop` `32`, `MFD Reset` `33`) are reserved and not user-mappable. The remaining action buttons, including the MFD wheel rolls and right MFD wheel select (`34`–`38`), toggles, POV 2, Throttle Hat, and stick/throttle buttons, are handled by the plugin.
3. **Per-Mode & Shifted Button Matrix + Behaviors:**
   - Supports **Mode 1 / 2 / 3** and **Pinky Shift (`false` / `true`)** — 6 contexts per button, plus optional per-mode `description` (shown on MFD line 1) and `enter_command` / `leave_command` one-off X-Plane commands dispatched on mode entry/exit (`leave_command` of the previous mode before `enter_command` of the new mode, and `enter_command` on startup/aircraft load).
   - Supports five behavior types:
     - `command_once`: Fires `XPLMCommandOnce`.
     - `command_hold`: Fires `XPLMCommandBegin` on press and `XPLMCommandEnd` on release, tracking active command handles per physical button so releases remain safe across Mode/Shift transitions.
     - `set_dataref`: Sets scalar (`int`, `float`, `double`) or indexed array (`dataref_name[N]` for `int[]`/`float[]`) datarefs to a static value.
     - `adjust_dataref`: Adds a signed delta (`+/-`) to a scalar or indexed array dataref, clamped to optional `min` and `max` bounds.
     - `adjust_dataref_with_wrap`: Adds a signed delta (`+/-`) to a scalar or indexed array dataref and wraps around between `min` and `max` limits when both bounds are provided.
4. **MFD, Clock/Date & Button Info Behavior:**
   - **3×16 MFD Text:** Before an aircraft loads, displays `X52 Pro Config` / `Copyright 2026` / `Kyle D. Ross`. Once an aircraft is loaded, Line 1 displays the active mode's optional `description` (blank if empty); Line 2 displays transient status (`Ready`, `Config Saved`) or the pressed button's `Description` (or `Unmapped`), clearing automatically once that button has been released, at least 4 seconds have elapsed, and (for messages wider than 16 characters) one full scroll cycle including the 2 s end halt has completed; Line 3 displays `[Button Info]` when Button Info mode is engaged, or otherwise the latest persistent `IFR-1: <message>` received over D-Bus (blank if none). Each line wider than 16 characters independently scrolls horizontally (1 s initial pause, 3 chars/s left scroll until the right-most character is visible, 2 s end halt, restart).
   - **MFD Tab Controls:** MFD brightness slider (`0..128`), Clock 1/2/3 synchronization (12h/24h format, Clock 2/3 fixed GMT offsets or dynamic simulator local time tracking via `sim/time/local_time_sec`, source toggle between System Time and Simulator Time), Date format (`DD-MM-YY`, `MM-DD-YY`, `YY-MM-DD`), and Button Info settings (`Enable Button Info Safe Mode`, `Latched Button Info`).
   - **Button Info Safe Mode:** Suppresses simulator command/dataref execution while engaged and flashes the Button Info & POV2 LEDs (`0xb4`), letting the pilot press buttons to inspect their MFD descriptions safely.
5. **LEDs Tab (Per-Mode Static Defaults & DataRef-Driven Rules):**
   - Per-aircraft LED brightness slider (`0..128`), shared across modes.
   - Per-mode (`Mode 1`, `Mode 2`, `Mode 3`) default LED colors and DataRef rules following the controller's active mode (or the top-bar mode selector when disconnected):
     - 9 bi-color LEDs (`Fire A`, `Fire B`, `POV 2`, `Fire D`, `Fire E`, `Button Info`, `T1/T2`, `T3/T4`, `T5/T6`) offer `Off`, `Red`, `Amber`, `Green`.
     - 2 single-color LEDs (`Fire`, `Throttle`) offer `Off`, `On`.
     - Ordered per-LED DataRef rules evaluated top-to-bottom at 20 Hz (first match wins, falling back to that mode's default color and optional 2 Hz default blink) with scalar or `dataref[N]` targets, operators (`==`, `!=`, `>`, `>=`, `<`, `<=`), and optional 2 Hz software blinking.
   - Rapid ~5.5 Hz LED identification blinking while configuring an LED card, plus live DataRef value readouts.
6. **Configuration UI (`X52 Pro Config`) & Suppression:**
   - Opened via **Plugins → X52 Pro Config** (or command `com/kyleross/x52plugin/toggle_config`) using X-Plane SDK 4.4.0's native CEF browser window (`xplm_WindowContentTypeBrowser`).
   - **Simulator execution is suppressed while the `X52 Pro Config` window is visible**: the **Buttons**, **Modes**, and **LEDs** tabs all follow the controller's active mode (with a top-bar manual mode selector shown only while the controller is disconnected); pressing controller buttons on **Buttons** highlights/scrolls or creates the matching `(button, mode, shifted)` row; pressing buttons on **LEDs** selects/identifies the associated LED; presses are ignored on **Modes**, **MFD**, **Mouse**, and **About**.
   - Explicit **Save** (validating duplicate `(button, mode, shifted)` rows and `adjust_dataref_with_wrap` bounds across all modes, reporting the offending mode when a validation error is in another mode) and **Discard** buttons. Clicking **Discard** or closing the window reverts both hardware MFD/LEDs and unsaved UI drafts back to the last saved state, and pauses background DataRef polling while hidden.
7. **Hotplug & Disconnect Resilience:**
   - Handles absent controller at startup, mid-flight disconnect, and reconnection at any time, restoring MFD text, brightness, LED states, shift indicator, and clock/date automatically.
8. **Installation, Removal & Licensing:**
   - Bash scripts `install.sh` and `uninstall.sh`: `install.sh` installs the plugin, UI assets, license files, and `udev` rules; `uninstall.sh` removes the plugin binary, UI assets, and metadata while **leaving `mappings/` (and `settings.json`) intact**.
   - **Apache License, Version 2.0** (`Copyright 2026 Kyle D. Ross`), root `LICENSE`, root `NOTICE` (with Logitech/Saitek/X52 Pro and Laminar Research/X-Plane trademark disclaimers), `LICENSES` documenting every third-party dependency, and Apache 2.0 boilerplate headers on every source file.

---

## 2. System Architecture & Repository Layout

```text
x52-plugin/
├── .github/workflows/
│   ├── build.yml                 # CI build & test workflow using Docker
│   └── release.yml               # Release archive workflow on v* tags
├── CMakeLists.txt                # Fetches XPLM440 SDK, nlohmann_json, hidapi, GoogleTest
├── CMakePresets.json
├── Dockerfile                    # Ubuntu 26.04 LTS container build environment
├── docker-build.sh               # Reproducible Docker/Podman build & test runner
├── LICENSE                       # Apache License 2.0 (+ third-party dependency section)
├── LICENSES                      # Third-party project names, URLs, license types, full copies
├── NOTICE                        # Copyright 2026 Kyle D. Ross + trademark disclaimers
├── README.md
├── install.sh                    # Linux installer (binary, UI, udev rules; preserves existing mappings)
├── uninstall.sh                  # Linux uninstaller (removes binary/UI; preserves mappings/)
├── documentation/
│   ├── implementation-plan.md
│   ├── user-design-document.md
│   └── knowledge/
│       ├── Active Profile settings in X-Plane.png
│       ├── x52-professional-hotas.pdf
│       ├── x52-pro-hardware-protocol.md
│       └── xplane-sdk-and-profiles.md
├── resources/
│   ├── 60-saitek-x52pro.rules    # Linux udev permissions for 06a3:0762 (usb + hidraw)
│   └── x52plugin.lds             # Linker version script exporting only XPlugin* entrypoints
├── src/
│   ├── plugin_main.cpp           # XPluginStart/Stop/Enable/Disable, flight loop, menu, messages
│   ├── hardware/                 # X52Protocol, X52ReportEdgeTracker, IX52Device, X52Device
│   ├── aircraft/                 # AircraftConfig, AircraftDetector, ConfigRepository
│   ├── engine/                   # DataRefUtils, MappingEngine, ButtonInfoController, MfdPresenter, LedController
│   ├── catalog/                  # SimulatorCatalog + WebApiCommandFetcher (GET /api/v2/commands)
│   ├── xplane/                   # IXPlaneApi, XPlaneApiImpl
│   └── ui/                       # BrowserBridge, BrowserWindow
├── ui/                           # Bundled HTML/CSS/JS loaded via file://
│   ├── index.html
│   ├── style.css
│   └── app.js
└── tests/                        # GoogleTest / GoogleMock unit tests
```

Deployed layout inside X-Plane (`Resources/plugins/x52-plugin/`):
```text
Resources/plugins/x52-plugin/
├── lin_x64/
│   └── x52-plugin.xpl            # 64-bit Linux plugin shared library
├── ui/                           # index.html, style.css, app.js
├── mappings/                     # Per-aircraft JSON files (preserved on uninstall)
├── settings.json                 # Global MFD clock/date & button info preferences (preserved on uninstall)
├── LICENSE
├── LICENSES
└── NOTICE
```

### 2.1 Hardware Layer (`src/hardware/`)
- **`X52Protocol` & `X52ReportEdgeTracker`:** Single source of truth for button IDs (`0..38`), LED IDs, USB EP0 control transfer encoding, UTF-8-to-ASCII MFD line sanitization, and stateful HID report edge tracking (establishing baseline mode selector bits without swallowing an initial button press).
- **`IX52Device`:** Mockable interface for device connection state, permission/access diagnostics (`ConnectionError()`), button/mode/pinky events, and MFD/LED/clock updates.
- **`X52Device` (Background Reader & Writer Threads):**
  - Reader thread opens `0x06a3:0x0762` via `hidapi` (`hidapi-hidraw`) without detaching `usbhid`, reads 15-byte HID reports, ignores Main POV 1 (byte `13`), and pushes edge events to a thread-safe queue drained on X-Plane's main thread.
  - Writer thread opens `0x06a3:0x0762` via `libusb-1.0` without detaching `usbhid`, coalesces dirty state (3 MFD lines, MFD/LED brightness, 11 LED states, Shift icon, Blink indicator, Clock 1/2/3, Date), paces transfers (~2 ms delay, up to 3 retries), and treats persistent/disconnect transfer failures as device loss for automatic reconnect recovery.
  - Both threads use condition-variable waits for immediate shutdown on `XPluginDisable` / `XPluginStop` and flush a clean power-up MFD/LED state before closing.

### 2.2 Aircraft & Persistence Layer (`src/aircraft/`)
- **`AircraftDetector`:**
  - Reads `sim/aircraft/view/acf_relative_path` (unique key) and `sim/aircraft/view/acf_ui_name` (display name) on `XPLM_MSG_PLANE_LOADED` (`param == 0`), `XPLM_MSG_PLANE_UNLOADED`, and periodic flight-loop checks (every 20 frames).
- **`ConfigRepository`:**
  - Persists per-aircraft `AircraftConfig` files (`mappings/<sanitized_name>.json`, hashed on `uiName` collision) and global `GlobalSettings` (`settings.json`) using atomic temp-file renames.
  - Logs JSON parse/write errors via `IXPlaneApi` without overwriting or duplicating broken hand-edited files.
  - Creates a blank stubbed JSON on first load for an aircraft; lists all saved aircraft (`aircraft_relative_path`, `aircraft_name`, filename) for the UI's **"Copy From..."** feature.
  - Per-aircraft JSON schema (`v1`, with per-mode `leds.modes["1".."3"]` and backward-compatible loading for legacy flat `leds.states` / `leds.rules`):
    ```json
    {
      "schema_version": 1,
      "aircraft_relative_path": "Aircraft/Laminar Research/Cessna 172 SP/Cessna_172SP.acf",
      "aircraft_name": "Cessna Skyhawk",
      "mfd": {
        "brightness": 100
      },
      "leds": {
        "brightness": 100,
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
              "fire_a": [
                {
                  "dataref": "sim/cockpit2/autopilot/servos_on",
                  "op": ">=",
                  "value": 1.0,
                  "color": "green",
                  "blink": false
                }
              ]
            }
          },
          "2": { "states": { "...": "..." } },
          "3": { "states": { "...": "..." } }
        }
      },
      "mappings": [
        {
          "button": 8,
          "mode": 1,
          "shifted": false,
          "description": "Landing Gear Up",
          "type": "command_once",
          "target": "sim/flight_controls/landing_gear_up",
          "value": null,
          "min": null,
          "max": null
        }
      ]
    }
    ```
  - Global `settings.json` schema (`v1`):
    ```json
    {
      "schema_version": 1,
      "button_info": {
        "enabled": true,
        "latched": false
      },
      "clock": {
        "source": "system",
        "clock1_24h": true,
        "clock2_mode": "fixed",
        "clock2_offset_minutes": 0,
        "clock2_24h": true,
        "clock3_mode": "fixed",
        "clock3_offset_minutes": 0,
        "clock3_24h": true,
        "date_format": "MMDDYY"
      }
    }
    ```

### 2.3 Mapping & Execution Engine (`src/engine/`)
- **`DataRefUtils.h` (`ParseDataRef`, `ReadNumericDataRef`):**
  - Parses `"dataref_name[N]"` into `{name, index}` (`index = -1` for scalar datarefs) and reads scalar/array numeric values uniformly.
- **`MappingEngine`:**
  - Evaluates `(button_id, mode, pinky_shifted)` against the active aircraft's mappings, caching resolved `XPLMCommandRef` and `XPLMDataRef` handles per aircraft and retrying unresolved handles on `XPLM_MSG_DATAREFS_ADDED`.
  - **UI Suppression:** When `BrowserWindow::IsVisible()` is true, suppresses all simulator execution (releasing any held `command_hold` commands when the UI opens).
  - **Button Info Suppression:** When Button Info safe mode is active, suppresses simulator execution while displaying pressed button descriptions on MFD Line 2 and `[Button Info]` on Line 3.
  - **Execution via `IXPlaneApi`:** `command_once`, `command_hold`, `set_dataref`, `adjust_dataref`, and `adjust_dataref_with_wrap`.
- **`ButtonInfoController`:** Implements momentary hold vs. latched toggle on Button Info (`30`), disengaging cleanly if reconfigured from latched to momentary while released.
- **`MfdPresenter`:**
  - Formats 3×16 lines with UTF-8 transliteration (startup/no aircraft: `X52 Pro Config` / `Copyright 2026` / `Kyle D. Ross`; with aircraft loaded: Line 1 active mode's `description` or blank if empty, Line 2 transient status or pressed button `Description`/`Unmapped` that auto-clears after button release, 4 s minimum, and one full scroll cycle including the 2 s end halt for messages exceeding 16 characters, Line 3 `[Button Info]` when Button Info mode is engaged or otherwise the latest persistent `IFR-1: <message>` from D-Bus, blank if none), and drives independent per-line horizontal scrolling for lines exceeding 16 characters via `MfdPresenter::Update(float elapsedSec)` (1 s initial pause, 3 chars/s scroll, 2 s end halt, restart).
  - Syncs `SHIFT` icon (`0xfd`), Button Info blink (`0xb4`), Clock 1/2/3 (`0xc0`–`0xc2`, computing Clock 2/3 offsets dynamically from `sim/time/local_time_sec` when configured for simulator local time), and UTC Date (`0xc4`, `0xc8`, accounting for UTC vs. local day offsets in Simulator Clock mode), and restores centered power-up MFD text with LEDs off on shutdown.
- **`LedController`:**
  - Evaluates the active mode's ordered per-LED DataRef rules at 20 Hz with cached DataRef handles, immediate re-evaluation on mode change, 2 Hz software blinking, and ~5.5 Hz rapid LED identification while configuring an LED card in the UI.

### 2.4 Simulator Catalog (`src/catalog/`)
- **`SimulatorCatalog`:** Parses `Resources/plugins/Commands.txt` and `Resources/plugins/DataRefs.txt` on startup, merges live registered datarefs via `XPLMCountDataRefs` / `XPLMGetDataRefInfo` on `XPLM_MSG_DATAREFS_ADDED`, and merges live commands from `WebApiCommandFetcher`.
- **`WebApiCommandFetcher`:** Queries `GET http://127.0.0.1:<port>/api/v2/commands` (honoring `--web_server_port`) asynchronously on a non-blocking `poll()` worker thread so custom aircraft and plugin commands appear in autocomplete without stalling the flight loop.

### 2.5 Browser UI (`src/ui/` + `ui/`)
- Registers **Plugins → X52 Pro Config** menu item and `com/kyleross/x52plugin/toggle_config` command to toggle the `XPLM440` browser window (`XPLMCreateWindowEx` with `contentType = xplm_WindowContentTypeBrowser` and RFC 3986 percent-encoded `file://` URL).
- **JS ↔ C++ Bridge (`BrowserBridge` + `XPLMWindowAddBrowserFunction`):**
  - `getInitialState()` — returns active aircraft info, known aircraft list, connection status/error, hardware metadata, saved aircraft config, and global settings.
  - `searchCommands(req)` / `searchDataRefs(req)` — returns top matching catalog entries.
  - `readDataRefs(req)` — reads live numeric DataRef values (with handle caching) while the LEDs tab is visible.
  - `identifyLed(req)` — starts or clears rapid ~5.5 Hz hardware identification on the selected LED.
  - `previewHardware(req)` — applies live MFD/LED/clock preview without persisting to disk.
  - `copyFromAircraft(req)` — copies another aircraft's mappings (and optionally MFD/LED settings and rules) into the current draft.
  - `saveConfig(req)` — persists per-aircraft JSON + `settings.json`, updates runtime controllers, and applies to hardware.
  - `discardConfig()` — restores saved state and reverts hardware MFD/LEDs; closing the window pushes `windowVisibility` (`visible: false`) to pause live polling and reset unsaved UI drafts in lockstep with hardware revert.
  - `getLegalText()` — reads and concatenates `LICENSE`, `LICENSES`, and `NOTICE` from the plugin root for the **About** tab's scrolling readonly viewer.
  - `openExternalUrl(req)` — validates `https://` URLs and launches the host browser via detached `xdg-open` (used by the **About** tab's donation link and QR code).

---

## 3. Phased Delivery Roadmap

### Phase 0: Project Scaffolding & SDK Verification Spike
- Set up CMake + Clang + C++23 project structure, `SDK/` (X-Plane SDK 4.4.0), Apache 2.0 `LICENSE`, `LICENSES`, `NOTICE`, and `resources/60-saitek-x52pro.rules`.
- Apply Apache 2.0 boilerplate headers to all source/build files from the start.
- Build a minimal spike `lin_x64/x52-plugin.xpl` verifying `XPLM440` `file://` browser window rendering, `XPLMWindowAddBrowserFunction` + `XPLMReturnString`, and `XPLMWindowInjectScript` inside X-Plane 12.4.4.

### Phase 1: Hardware Communication Layer (`hidapi` + `libusb`)
- Implement `X52HidReader`, `X52UsbWriter`, and hotplug/reconnect recovery.
- Verify on real X52 Pro hardware (standalone test CLI + in-sim):
  - All 39 buttons, Mode 1/2/3 (with detent debounce), Pinky, and Button Info read cleanly while X-Plane continues reading analog axes and Main POV 1 natively.
  - 3×16 MFD text, MFD/LED brightness, all 11 LEDs, Shift icon, Blink indicator, and Clock/Date commands work reliably with ~2 ms pacing.
  - Unplugging/replugging restores full state cleanly.

### Phase 2: Core Engine, Aircraft Persistence & Tests
- Implement `AircraftDetector`, `AircraftMappingRepository`, `GlobalSettingsRepository`, `DataRefUtils` (`ParseDataRef` + scalar/array dispatch), `MappingEngine` (`command_once`, `command_hold`, `set_dataref`, `adjust_dataref`), `ButtonInfoController`, and `MfdPresenter` (including minute-rollover clock sync).
- Write comprehensive GoogleTest unit tests covering mapping lookup, Mode/Pinky transitions, `command_hold` release safety, array indexing & clamping, UI-open suppression, Button Info safe mode, Copy-From logic, and disconnect/reconnect recovery.

### Phase 3: Configuration Browser UI (`X52 Pro Config`)
- Implement `Commands.txt` / `DataRefs.txt` + `XPLM400` live dataref catalog & search RPC.
- Build the 3-tab HTML/CSS/JS UI (`MFD`, `LEDs`, `Buttons`), live button capture with simulator suppression, "Copy From..." aircraft workflow, live MFD/LED preview, and Save/Discard with hardware revert.

### Phase 4: Installer/Uninstaller, Audit & Final Verification
- Implement `install.sh` and `uninstall.sh` (following `~/.x-plane/x-plane_install_12.txt` discovery, `glibc`/`libusb-1.0`/`ldd` checks, `udev` rule management, and preserving `mappings/` + `settings.json` on uninstall).
- Audit `ldd` runtime dependencies, Apache 2.0 headers on all source files, `LICENSES`, and `NOTICE`.
- Write `README.md` (including X-Plane button unbinding guidance to avoid double-firing) and perform end-to-end flight verification in X-Plane 12.4.4.

---

## 4. Planned Third-Party Dependencies & Licensing

| Dependency | Purpose | License | Linkage | Required Documentation |
| :--- | :--- | :--- | :--- | :--- |
| **X-Plane SDK 4.4.0** | Plugin host API (`XPLM440`) | MIT-style / X-Plane SDK License | Compile-time headers (`XPLM_64.so` loaded by host) | Full license in `LICENSES` & `LICENSE` |
| **nlohmann/json** | JSON persistence & UI bridge | MIT | Header-only (`FetchContent`) | Full license in `LICENSES` & `LICENSE` |
| **hidapi** (`hidraw`) | Reading 15-byte X52 Pro HID reports | BSD-3-Clause / HIDAPI | Static (`FetchContent`, `HIDAPI_WITH_HIDRAW`) | Full license in `LICENSES` & `LICENSE` |
| **libusb-1.0** | USB EP0 vendor control transfers | LGPL-2.1-or-later | Dynamic system shared library (`libusb-1.0.so.0`) | Full LGPL-2.1 text in `LICENSES` & `LICENSE` |
| **GoogleTest** | Unit testing (not shipped in `.xpl`) | BSD-3-Clause | Test binary only (`FetchContent`) | Full license in `LICENSES` |

---

## 5. Minor Design Notes to Confirm Before Phase 0

1. **Global vs. Per-Aircraft Split for `settings.json`:**
   - Plan stores **Clock/Date** and **Button Info (Enable / Latched)** globally in `settings.json` (so timezones, 12h/24h, date format, and Button Info preference persist across aircraft) while keeping **Button mappings**, **LED colors**, **LED brightness**, and **MFD brightness** per-aircraft in `mappings/*.json`.
2. **Clock Time Source Default:**
   - The MFD tab will provide a selector for **System Time** vs. **Simulator Time** (defaulting to System Time so the MFD clock matches the real-world clock immediately on load).
