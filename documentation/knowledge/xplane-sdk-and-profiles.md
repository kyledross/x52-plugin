# X-Plane 12.4.4 SDK, Aircraft Detection & Packaging Knowledge

This document summarizes the X-Plane SDK capabilities, aircraft identification, Command/DataRef discovery APIs, input-conflict considerations, and Linux packaging conventions for the X52 Pro plugin.

---

## 1. X-Plane SDK 4.4.0 (`XPLM440`) Browser Windows

### Availability & Verification
- Target simulator version: **X-Plane 12.4.4+** (verified installed: `12.4.4-r2`).
- SDK headers: **X-Plane SDK 4.4.0** (`https://github.com/X-Plane/xpsdk`, defining `XPLM440`).
- Verified exported symbols in `Resources/plugins/XPLM_64.so`:
  - `XPLMWindowSetURL`
  - `XPLMWindowRefresh`
  - `XPLMWindowInjectScript`
  - `XPLMWindowAddBrowserFunction`
  - `XPLMReturnString`

### Creating a Browser-Backed Window
- X-Plane 12.4.4 bundles **Chromium Embedded Framework (CEF)** natively.
- Create a window via `XPLMCreateWindowEx` (`XPLMDisplay.h`) with:
  - `contentType = xplm_WindowContentTypeBrowser` (`2`)
  - `drawWindowFunc = NULL` (CEF renders the window directly)
  - Optional `browserLoadFinishedFunc` (`XPLMBrowserLoadFinished_f`) and `browserLoadErrorFunc` (`XPLMBrowserLoadError_f`)
  - Modern window decoration (`xplm_WindowDecorationRoundRectangle` or `xplm_WindowDecorationSelfDecoratedResizable`) and layer (`xplm_WindowLayerFloatingWindows`), supporting native pop-out OS windows.

### Loading Local UI Assets
- `XPLMWindowSetURL(XPLMWindowID, const char* inURL)` queues or loads a URL (supports queuing immediately after `XPLMCreateWindowEx`).
- Bundled UI files (`ui/index.html`, CSS, JS) stored inside the plugin directory can be loaded via `file://` URLs without running an embedded HTTP server.
- *Verification item for Phase 0 spike:* Confirm CEF's `file://` origin behavior (relative script/stylesheet imports and ES modules/fetch restrictions under `file://`). If CEF blocks relative module/fetch loads over `file://`, bundle assets cleanly or use classic `<script>` tags / inline data passed through the XPLM JS bridge.

### Bidirectional C++ ↔ JavaScript Bridge

#### JS → C++ (`XPLMWindowAddBrowserFunction`)
- `XPLMWindowAddBrowserFunction(windowID, inName, callback, refcon)` exposes `window.xplane.<inName>(arg)` in the window's JavaScript context, returning a `Promise`.
- Each window has an isolated `xplane.*` namespace; each function name can be registered only once per window.
- Callback signature (`XPLMBrowserCallback_f`):
  ```cpp
  const char* callback(XPLMWindowID inWindowID, const char* inJSON, void* inRefcon);
  ```
- **Strict `XPLMReturnString` contract:**
  - The callback **must** return `XPLMReturnString(jsonString)` where `jsonString` is valid JSON (or `"null"`).
  - Returning `NULL`, a raw string literal, a stack buffer, or invalid JSON triggers a plugin error and resolves the JS `Promise` to `null`.
  - `XPLMReturnString` may be called **at most once** per callback invocation, and **never** outside a `const char*`-returning XPLM callback (doing so terminates X-Plane).

#### C++ → JS (`XPLMWindowInjectScript`)
- `XPLMWindowInjectScript(windowID, inScript)` runs JavaScript in the browser's main frame once loaded.
- Used to push asynchronous C++ state changes into the open UI:
  - Live X52 Pro button press / release events (for highlighting or auto-creating mapping rows)
  - Current Mode (`1..3`) and Pinky Shift (`true`/`false`) updates
  - Controller connect / disconnect status
  - Active aircraft switch notifications
- Note: Do not inject scripts before `browserLoadFinishedFunc` fires; queue or guard until the page is ready.

### Threading Requirement
- All XPLM functions (windows, browser APIs, commands, datarefs, menus, flight-loop callbacks) are **not thread-safe** and must be called exclusively from X-Plane's main thread. Background USB/HID threads must communicate via thread-safe queues/state snapshots drained in an `XPLMFlightLoopCallback`.

---

## 2. Aircraft Identification vs. X-Plane Active Profiles

### Why Active Profile Detection Was Replaced with Per-Aircraft Mappings
- X-Plane provides **no public XPLM API function, dataref, or plugin message** to query the active joystick/keyboard profile name or receive an immediate notification when the user switches profiles in **Settings → Joystick**.
- X-Plane persists aircraft-to-profile bindings on disk only in `Output/preferences/Miscellaneous.prf` (`P acf_profile ...`, `P acf_class_profile ...`).
- Because relying on disk preference flushes for active joystick profiles is fragile, this plugin uses **per-aircraft mappings** directly, paired with a UI feature to **copy mappings from another aircraft** into the current aircraft.

### Aircraft Identification DataRefs & Triggers
- **`sim/aircraft/view/acf_relative_path`** (`byte[512]` via `XPLMGetDatab`):
  - Unique canonical key identifying the loaded `.acf` file (e.g., `Aircraft/Laminar Research/Cessna 172 SP/Cessna_172SP.acf`). Prevents collisions between variants or third-party aircraft with similar display names.
- **`sim/aircraft/view/acf_ui_name`** (`byte[250]` via `XPLMGetDatab`):
  - Friendly aircraft name for display in the `X52 Pro Config` UI header, on MFD Line 2, and in the "Copy from another aircraft" selector.
- **Detection Triggers:**
  - `XPLM_MSG_PLANE_LOADED` (when `inParam == 0`, indicating the user's aircraft) and `XPLM_MSG_PLANE_UNLOADED`.
  - Periodic check in the flight-loop callback (e.g., every 20 frames) comparing `sim/aircraft/view/acf_relative_path` against the last loaded path to handle reloads or empty-aircraft states cleanly.

---

## 3. Commands, DataRefs & Array DataRef Indexing

### Static Reference Files
- **`Resources/plugins/Commands.txt`**: ~3,159 standard commands (`<command_path><spaces><description>`).
- **`Resources/plugins/DataRefs.txt`**: ~5,690 standard datarefs (tab-separated: `<path>\t<type>\t<writable y/n>\t<units>\t<description>`).

### Live Runtime DataRef Enumeration (`XPLM400+`)
- `XPLMCountDataRefs()`, `XPLMGetDataRefsByIndex()`, and `XPLMGetDataRefInfo()` enumerate all registered datarefs—including custom aircraft and third-party plugin datarefs—along with exact runtime `XPLMDataTypeID` (`xplmType_Int`, `Float`, `Double`, `IntArray`, `FloatArray`, `Data`) and `writable` flag.
- Listen for `XPLM_MSG_DATAREFS_ADDED` (coalesced by X-Plane) to refresh the runtime dataref catalog when new aircraft or plugins register datarefs.

### Custom & Third-Party Plugin Commands and Live Web API
- There is no `XPLMCountCommands()` in the XPLM C/C++ API (verified against `XPLM_64.so` in X-Plane 12.4.4).
- Starting with X-Plane 12.1.4, X-Plane's built-in **Local Web API** (enabled by default on `127.0.0.1:8086`, or `--web_server_port=<port>`) exposes:
  - `GET /api/v2/commands` — returns all live registered commands (including third-party plugin and custom aircraft commands) with `id`, `name`, and `description`.
  - `GET /api/v2/datarefs` — returns all live registered datarefs with `id`, `name`, `value_type`, and `is_writable`.
  - `GET /api/v2/datarefs/<id>/value` — reads a dataref's current live value (`byte[]` / `data` values are base64-encoded).
- `WebApiCommandFetcher` queries `GET /api/v2/commands` on a background thread (never blocking the flight loop) on enable, aircraft load, `XPLM_MSG_DATAREFS_ADDED`, and when opening the Config UI, merging results into `SimulatorCatalog`.
- If the Local Web API is disabled or unreachable, the UI falls back cleanly to `Commands.txt` while still allowing free-text entry of any custom command path (validated at runtime via `XPLMFindCommand`).

### Command Execution Modes
- **`command_once`**: Invokes `XPLMCommandOnce(cmd)` on press (for discrete toggles/triggers).
- **`command_hold`**: Invokes `XPLMCommandBegin(cmd)` on press and `XPLMCommandEnd(cmd)` on release (for continuous controls such as trim, starters, or push-to-talk). Track the started `XPLMCommandRef` per physical button so releasing after a Mode or Pinky Shift transition still ends the exact command that was begun.

### Array DataRef Syntax & Typed Dispatch
- Support indexed array datarefs using `dataref_name[N]` syntax, parsed into `{name, index}` (with `index = -1` for scalar datarefs).
- Dispatch read/write operations using `XPLMGetDataRefTypes(dr)`:
  - `xplmType_Int`: `XPLMGetDatai` / `XPLMSetDatai`
  - `xplmType_Float`: `XPLMGetDataf` / `XPLMSetDataf`
  - `xplmType_Double`: `XPLMGetDatad` / `XPLMSetDatad`
  - `xplmType_IntArray` (requires `index >= 0`): `XPLMGetDatavi(dr, &val, index, 1)` / `XPLMSetDatavi(dr, &val, index, 1)` (round float deltas with `std::lround` during `adjust_dataref`)
  - `xplmType_FloatArray` (requires `index >= 0`): `XPLMGetDatavf(dr, &val, index, 1)` / `XPLMSetDatavf(dr, &val, index, 1)`

---

## 4. Avoiding Double-Firing with X-Plane Native Joystick Settings

- Because the plugin intentionally leaves the kernel `usbhid` driver attached so X-Plane reads all 9 analog axes and **Main POV 1** natively, X-Plane's built-in joystick handler also receives raw button presses from the X52 Pro.
- Any button mapped in **both** X-Plane's Joystick Settings and this plugin will execute both actions when pressed.
- Recommended mitigations:
  1. Unbind X52 Pro buttons in X-Plane's Joystick Settings (keeping only the analog axes and Main POV 1 hat assigned).
  2. Document this setup step clearly and optionally provide a clean `.joy` template or warn in the UI if conflicts exist.

---

## 5. Linux Packaging & Installation Conventions

- **Plugin Binary Layout (Fat-Plugin Convention):**
  - `Resources/plugins/x52-plugin/lin_x64/x52-plugin.xpl` (64-bit ELF shared library). X-Plane 12's fat-plugin loader requires `Resources/plugins/<FolderName>/lin_x64/<FolderName>.xpl` to match `<FolderName>` identically; if the `.xpl` filename differs from the plugin directory name, X-Plane silently skips the directory without logging an error in `Log.txt`.
  - Companion runtime assets (`ui/`, `AGENTS.md`, `LICENSE`, `LICENSES`, `NOTICE`) and persistent user data (`mappings/`, `settings.json`) reside under `Resources/plugins/x52-plugin/`.
- **X-Plane 12 Install Discovery:**
  - Read `~/.x-plane/x-plane_install_12.txt` (respecting `$SUDO_USER` if invoked with `sudo`, stripping CRLF `\r`, skipping empty lines, and selecting the most recently modified valid directory).
- **Runtime Dependency Verification:**
  - Verify `glibc` compatibility, presence of `libusb-1.0.so.0` (with distro-specific install instructions if missing), and clean `ldd` resolution with no `not found` entries before copying the `.xpl` binary.
- **Safe Uninstallation:**
  - Removing `lin_x64/x52-plugin.xpl` (and `lin_x64/`, `ui/`, `AGENTS.md`, and license/notice metadata) disables and removes the plugin from X-Plane while **preserving `mappings/` (and `settings.json`) intact** so user-created aircraft mappings are retained across reinstalls or upgrades.
