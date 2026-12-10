# X52 Pro Plugin for X-Plane 12 (`x52-plugin`)

Linux X-Plane 12 plugin (`com.kyleross.x52plugin`) for the Saitek / Logitech G X52 Pro HOTAS.

This plugin is intended as an adjunct to X-Plane's built-in axis and button mappings. While mapping buttons directly in X-Plane is best, there are a number of situations where this plugin enables things that aren't possible directly in X-Plane. Some examples include:

- Mapping buttons to particular X-Plane commands or datarefs
- Mapping buttons to increment or decrement a DataRef
- Mapping LEDs to dataref values
- Enabling different button mappings depending on the mode selector (mode 1, 2, 3)
- Enabling different mappings depending on shifting using the pinky button

## Features

- **Mode & Pinky Shift Matrix:** Supports hardware modes `M1`, `M2`, `M3` (and `S1`, `S2`, `S3` with pinky trigger held) for button mapping, plus optional per-mode one-off X-Plane commands triggered when entering or leaving each mode (leaving command sent before the next mode's entering command, and the starting mode's entering command sent on startup).
- **Per-Aircraft Mappings:** Automatically loads `mappings/<aircraft>.json` keyed by X-Plane's `sim/aircraft/view/acf_relative_path`, with a **Copy From** workflow in the UI (including an overwrite confirmation dialog) to clone mappings and mode commands (and optionally MFD/LED settings) from another aircraft.
- **5 Action Behaviors (Scalar & Indexed Array DataRefs):**
  - `command_once`: Trigger an X-Plane command once on press.
  - `command_hold`: Begin an X-Plane command on press and end on release.
  - `set_dataref`: Assign a value to a scalar or `dataref[index]` DataRef.
  - `adjust_dataref`: Increment/decrement a DataRef clamped to `[min, max]`.
  - `adjust_dataref_with_wrap`: Increment/decrement a DataRef wrapping between `min` and `max`.
- **Command & DataRef Autocomplete:** Indexes X-Plane's `Commands.txt`, `DataRefs.txt`, live runtime-registered DataRefs (refreshed on aircraft load and `XPLM_MSG_DATAREFS_ADDED`), and live simulator/plugin/aircraft Commands queried asynchronously from X-Plane 12's Local Web API (`GET http://localhost:8086/api/v2/commands`, honoring `--web_server_port` and falling back gracefully to `Commands.txt` + free-text entry if disabled) for fast search in the configuration UI.
- **Direct X-Plane Axes & Main POV 1:** Analog flight axes and Main POV 1 remain unintercepted so they stay mapped directly in X-Plane Joystick Settings. Firmware-owned MFD clock/stopwatch controls (`MFD Function` / left MFD wheel press `31`, `MFD Start/Stop` `32`, and `MFD Reset` `33`) are reserved and not user-mappable, while the MFD wheel rolls and right wheel press (`34`–`38`) remain mappable.
- **Throttle Ministick & Scroll Wheel Mouse Emulation:** Emulates an OS-level mouse via Linux `/dev/uinput` (compatible with both Wayland and X11) using the throttle ministick for pointer movement, the adjacent Mouse Click button as Left Click, the rear throttle scroll wheel as the mouse scroll wheel, and an optional toggle to emulate Scroll Wheel Press as Right Click (overriding any Button 18 mapping without deleting it). Configured globally on the **Mouse** tab (enable/disable, pointer speed, center deadzone, 0°/90°/180°/270° axis rotation, scroll click right-click toggle, and scroll/X/Y inversion) with live preview.
- **Multi-Function Display (MFD) & Button Info:** Displays plugin name and copyright on startup before an aircraft loads, and shows the active joystick mode's optional description on line 1 (left blank if empty), transient status or the last pressed button description on line 2 (automatically clearing once the button has been released, at least 4 seconds have elapsed, and—for messages wider than 16 characters—one full scroll cycle including the 2-second end halt has completed), and on line 3 either `[Button Info]` when Button Info mode is engaged or the latest Octavi IFR-1 (`ifr1flex`) D-Bus status message prefixed with `IFR-1: ` (persisting until replaced or aircraft unload, blank otherwise) once an aircraft is loaded. Listens on the Linux D-Bus session bus (`com.kyleross.ifr1flex.ModeDisplay` / `ModeMessage`) with zero configuration when both plugins are active. Any individual MFD line wider than 16 characters holds the first 16 characters for 1 second, scrolls left at 3 characters per second until the right-most character is visible, halts for 2 seconds, and restarts from the beginning. Configures per-aircraft MFD brightness (`0`–`128`), global Clock 1/2/3 + date sync (`system` UTC or `simulator` Zulu for Clock 1, with fixed GMT offsets or dynamic simulator local time from `sim/time/local_time_sec` for Clocks 2 and 3), and global Button Info safe mode (momentary or latched, previewing button descriptions on the MFD without firing into X-Plane).
- **Static & DataRef-Driven LEDs:** Configures per-aircraft LED brightness (`0`–`128`) and per-mode (`M1`/`M2`/`M3`) default colors for single-color LEDs (`Fire`, `Throttle`: Off/On) and bi-color LEDs (`Fire A`, `Fire B`, `POV 2`, `Fire D`, `Fire E`, `Button Info`, `T1/T2`, `T3/T4`, `T5/T6`: Off/Red/Amber/Green). For each mode, every LED also supports ordered DataRef rules evaluated top-to-bottom at 20 Hz (first match wins, falling back to that mode's default color) with scalar or `dataref[index]` targets, comparison operators (`==`, `!=`, `>`, `>=`, `<`, `<=`), and optional 2 Hz software blinking.
- **X52 Pro Config Browser Window:** Native X-Plane SDK 4.4.0 (`XPLM440`) CEF UI with six tabs (**Buttons**, **Modes**, **MFD**, **LEDs**, **Mouse**, and **About**). Features per-tab button press handling (filters the **Buttons**, **Modes**, and **LEDs** tabs to the controller's active mode—with a top-bar mode selector shown only when disconnected—selects or creates a mapping row on button press on the **Buttons** tab, selects and identifies the associated LED on the **LEDs** tab, and ignores button presses on the **Modes**, **MFD**, **Mouse**, and **About** tabs), live hardware MFD/LED/mouse preview, rapid LED identification blinking (~5.5 Hz) while configuring an LED, live DataRef value readouts on LED rules, Save validation across all modes (duplicate `(Button, Mode, Shifted)` rows and `adjust_dataref_with_wrap` bounds), explicit **Save** / **Discard** (both hardware and unsaved UI drafts revert on Discard or window close), and an **About** tab with plugin attribution, donation QR code/link, and a concatenated readonly viewer of `LICENSE`, `LICENSES`, and `NOTICE`. Plugin mapping, mode transition commands, and Button Info execution are suppressed while the configuration window is visible.
- **Clean Hardware Shutdown:** On plugin disable or X-Plane exit, flushes pending USB writes, turns off the MFD backlight, LED brightness, all addressable LEDs, and shift/blink indicators, and restores the centered power-up MFD text (`X52 Professional` / `Space/Flight` / `H.O.T.A.S.`).

## Usage

Open the configuration window from X-Plane's menu bar via **Plugins → X52 Pro Config**, or bind the command `com/kyleross/x52plugin/toggle_config` to a key or button.

Because X-Plane also reads standard HID joystick buttons from the X52 Pro simultaneously, set any button you map through `x52-plugin` to **Do Nothing** in X-Plane's Joystick Settings so X-Plane does not trigger duplicate actions. When throttle ministick mouse emulation is enabled, leave the ministick X/Y axes set to **None** in X-Plane's Joystick Settings. Keep all flight analog axes and **Main POV 1** mapped in X-Plane as normal.

## Requirements

- **OS:** Ubuntu 26.04 LTS (`x86_64`)
- **Simulator:** X-Plane 12.4.4+ (SDK 4.4.0 / `XPLM440`)
- **Runtime Libraries:** `libusb-1.0-0`, `libudev1`, `libdbus-1-3` (installed by default on desktop Ubuntu; checked by `install.sh`)
- **Hardware:** Logitech G / Saitek X52 Pro (`06a3:0762`)

## Installation & Removal

### From a Release Archive or `docker-output/`

```bash
./install.sh
```

`install.sh` verifies shared library dependencies, detects your X-Plane 12 installation from `~/.x-plane/x-plane_install_12.txt` (or accepts `--xplane-dir <path>`), installs `lin_x64/x52-plugin.xpl`, `ui/`, `AGENTS.md` (the configuration contract), licenses, and `uninstall.sh` into `<X-Plane 12>/Resources/plugins/x52-plugin/`, and installs [resources/60-saitek-x52pro.rules](resources/60-saitek-x52pro.rules) to `/etc/udev/rules.d/` for non-root USB, `hidraw`, and `/dev/uinput` access.

Upgrading or reinstalling preserves `mappings/*.json` and `settings.json`.

### Uninstalling

```bash
./uninstall.sh
```

You can also run `uninstall.sh` directly from `<X-Plane 12>/Resources/plugins/x52-plugin/uninstall.sh`. Uninstalling removes the plugin binary, UI assets, license files, and optionally the udev rule while **leaving `mappings/` and `settings.json` intact** so aircraft profiles are not lost.

Installer/uninstaller CLI flags:

- `--xplane-dir <path>`: Target X-Plane 12 root directory explicitly.
- `-y`, `--non-interactive`: Skip confirmation prompts.
- `--skip-udev`: Do not install or remove `/etc/udev/rules.d/60-saitek-x52pro.rules`.

## Building with Docker

Build the plugin and run the GoogleTest unit suite in the Ubuntu 26.04 container (`docker` or `podman`):

```bash
./docker-build.sh
```

Outputs are staged to `docker-output/` (`x52-plugin.xpl`, `ui/`, `AGENTS.md`, `install.sh`, `uninstall.sh`, `60-saitek-x52pro.rules`, `LICENSE`, `LICENSES`, `NOTICE`). Test binaries can also be run directly on an Ubuntu 26.04 host via `./docker-build/x52plugin_tests`.

## Documentation & Knowledge Base

- [Configuration Contract](documentation/configuration-contract.md) (installed as `AGENTS.md` in the plugin directory)
- [Implementation Plan](documentation/implementation-plan.md)
- [X52 Pro Hardware Protocol](documentation/knowledge/x52-pro-hardware-protocol.md)
- [X-Plane SDK and Aircraft Profiles](documentation/knowledge/xplane-sdk-and-profiles.md)

## License

Licensed under the [Apache License 2.0](LICENSE). See [NOTICE](NOTICE) and [LICENSES](LICENSES) for third-party dependency notices and license texts.
