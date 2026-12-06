# Project Agent Guidelines (`x52-plugin`)

## Overview & Layout

`x52-plugin` is a Linux C++23 X-Plane 12 plugin (`com.kyleross.x52plugin`) for the Saitek / Logitech G X52 Pro HOTAS.

- `src/hardware/` — X52 Pro USB/HID protocol definitions, report parsing, EP0 control transfer builders, and background device I/O (`X52Protocol`, `IX52Device`, `X52Device`).
- `src/aircraft/` — Aircraft identity detection, JSON config models (`AircraftConfig`, `GlobalSettings`), and persistence (`ConfigRepository`).
- `src/catalog/` — Command and DataRef indexing and search (`SimulatorCatalog`).
- `src/engine/` — Button mapping execution (`MappingEngine`), button info state (`ButtonInfoController`), MFD presentation (`MfdPresenter`), and LED rule/identify controller (`LedController`).
- `src/ui/` — XPLM440 CEF browser window (`BrowserWindow`) and JSON bridge (`BrowserBridge`).
- `src/xplane/` — X-Plane SDK abstraction (`IXPlaneApi`, `XPlaneApiImpl`).
- `ui/` — Frontend assets (`index.html`, `app.js`, `style.css`) loaded by the in-sim browser window.
- `tests/` — GoogleTest / GoogleMock unit tests (`x52plugin_tests`).
- `documentation/` — Design docs, implementation plan, and hardware/SDK knowledge base.

## Build & Verification

- Build the plugin and run unit tests using `./docker-build.sh`. This builds `x52plugin` (`x52-plugin.xpl`) and `x52plugin_tests` with Clang/C++23, runs `ctest`, and stages output to `docker-output/`.
- After editing `ui/app.js`, run `node --check ui/app.js` to verify syntax.
- Keep builds warning-free under `-Wall -Wextra -Wpedantic`.

## Architecture & Coding Rules

- **Single Source of Truth for Hardware Protocol:** Define button IDs, LED IDs, hardware mappings, and USB/HID encoding in `src/hardware/X52Protocol.h` and `src/hardware/X52Protocol.cpp`. Expose metadata to the UI through `BrowserBridge` / `BrowserWindow` rather than duplicating hardware mappings in JavaScript (maintain `FALLBACK_*` constants in `ui/app.js` only for standalone preview mode).
- **Keep Core Testable:** Keep `x52_core` free of direct XPLM SDK calls; interact with X-Plane and hardware through `xp::IXPlaneApi` and `IX52Device`.
- **Non-Blocking Flight Loop:** Never perform synchronous USB or HID I/O on X-Plane's flight loop thread. All device communication must stay on the background threads managed by `X52Device`.
- **Config Compatibility:** Preserve backward compatibility for existing user `mappings/*.json` and `settings.json` files when extending configuration schemas, and never overwrite or delete user config files in `install.sh` / `uninstall.sh`.
- **License Headers:** Include the Apache License 2.0 copyright header (`Copyright 2026 Kyle D. Ross`) at the top of all new source, test, UI, and script files.

## Testing

- Add or update unit tests in `tests/` whenever adding or modifying logic in `src/hardware/`, `src/aircraft/`, `src/catalog/`, `src/engine/`, or `src/ui/BrowserBridge.*`.
- Run `./docker-build.sh` and confirm all tests pass before considering a task complete.

## Documentation

- **Keep Documentation in Sync:** Whenever features, UI behavior, configuration schemas, CLI flags, build/install steps, or hardware/protocol functionality are created or updated, update `README.md` and any other relevant files in `documentation/` (such as `documentation/configuration-contract.md`, `documentation/user-design-document.md`, `documentation/implementation-plan.md`, and `documentation/knowledge/`).
- Keep documentation factual, concise, and free of promotional language.
- Use paths relative to the project root in all documentation and agent instructions.
