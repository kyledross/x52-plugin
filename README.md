# X52 Pro Plugin for X-Plane 12 (`x52-plugin`)

Linux X-Plane 12 plugin (`com.kyleross.x52plugin`) for the Saitek / Logitech G X52 Pro HOTAS.

This plugin is intended as an adjunct to X-Plane's built-in axis and buttom mappings.  While mapping buttons directly in X-Plane is best, there are a number of situations where this plugin enables things that aren't possible directly in X-Plane.  Some examples include:

- Mapping buttons to particular X-Plane commands or datarefs
- Mapping buttons to increment or decrement a DataRef
- Mapping LEDs to dataref values
- Enabling different button mappings depending on the mode selector (mode 1, 2, 3)
- Enabling different mappings depending on shifting using the pinky button

## Features

- **Mode & Pinky Shift Matrix:** Supports hardware modes `M1`, `M2`, `M3` (and `S1`, `S2`, `S3` with pinky trigger held) for button mapping.
- **Per-Aircraft Mappings:** Automatically loads `mappings/<aircraft>.json` keyed by X-Plane's `sim/aircraft/view/acf_relative_path`, with a **Copy From...** workflow in the UI to clone mappings from another aircraft.
- **5 Action Behaviors (Scalar & Indexed Array DataRefs):**
  - `command_once`: Trigger an X-Plane command once on press.
  - `command_hold`: Begin an X-Plane command on press and end on release.
  - `set_dataref`: Assign a value to a scalar or `dataref[index]` DataRef.
  - `adjust_dataref`: Increment/decrement a DataRef clamped to `[min, max]`.
  - `adjust_dataref_with_wrap`: Increment/decrement a DataRef wrapping between `min` and `max`.
- **Direct X-Plane Axes & Main POV 1:** Analog flight axes and Main POV 1 remain unintercepted so they stay mapped directly in X-Plane Joystick Settings.
- **Multi-Function Display (MFD) & LEDs:** Displays active mode, pressed button description, and aircraft name on the 3x16 MFD; configures MFD brightness, Clock 1/2/3 + date sync (`system` or `simulator`), clutch safe mode (latched or momentary), single-color LEDs (`Fire`, `Throttle`: Off/On), and bi-color LEDs (`Fire A`, `Fire B`, `POV 2`, `Fire D`, `Fire E`, `Clutch`, `T1/T2`, `T3/T4`, `T5/T6`: Off/Red/Amber/Green).
- **X-52 Config Browser Window:** Native X-Plane SDK 4.4.0 (`XPLM440`) CEF UI with live hardware LED/MFD preview and explicit **Save** / **Discard** (hardware reverts on Discard or window close). Simulator mapping execution is suppressed while the configuration window is visible.

## Requirements

- **OS:** Ubuntu 26.04 LTS (`x86_64`)
- **Simulator:** X-Plane 12.4.4+ (SDK 4.4.0 / `XPLM440`)
- **Runtime Libraries:** `libusb-1.0-0`, `libudev1` (installed by default on desktop Ubuntu; checked by `install.sh`)
- **Hardware:** Logitech G / Saitek X52 Pro (`06a3:0762`)

## X-Plane Joystick Configuration Note

Because X-Plane also reads standard HID joystick buttons from the X52 Pro simultaneously, **unbind buttons in X-Plane's Joystick Settings** that you map through `x52-plugin` so X-Plane does not trigger duplicate actions. Keep all analog axes and **Main POV 1** mapped in X-Plane as normal.

## Installation & Removal

### From a Release Archive or `docker-output/`

```bash
./install.sh
```

`install.sh` verifies shared library dependencies, detects your X-Plane 12 installation from `~/.x-plane/x-plane_install_12.txt` (or accepts `--xplane-dir <path>`), installs `lin_x64/x52-plugin.xpl`, `ui/`, licenses, and `uninstall.sh` into `<X-Plane 12>/Resources/plugins/x52-plugin/`, and installs [resources/60-saitek-x52pro.rules](resources/60-saitek-x52pro.rules) to `/etc/udev/rules.d/` for non-root USB/hidraw access.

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

Outputs are staged to `docker-output/` (`x52-plugin.xpl`, `ui/`, `install.sh`, `uninstall.sh`, `60-saitek-x52pro.rules`, `LICENSE`, `LICENSES`, `NOTICE`). Test binaries can also be run directly on an Ubuntu 26.04 host via `./docker-build/x52plugin_tests`.

## Documentation & Knowledge Base

- [Implementation Plan](documentation/implementation-plan.md)
- [X52 Pro Hardware Protocol](documentation/knowledge/x52-pro-hardware-protocol.md)
- [X-Plane SDK and Aircraft Profiles](documentation/knowledge/xplane-sdk-and-profiles.md)

## License

Licensed under the [Apache License 2.0](LICENSE). See [NOTICE](NOTICE) and [LICENSES](LICENSES) for third-party dependency notices and license texts.
