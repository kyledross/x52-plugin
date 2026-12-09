# Logitech G / Saitek X52 Pro Hardware Protocol (Linux)

This document captures the USB/HID communication protocol, hardware capabilities, limits, and Linux integration details for the Logitech G / Saitek X52 Pro Flight Control System.

---

## 1. USB Device Identification

| Model | Vendor ID | Product ID | HID Input Report Size | Per-LED Color Control |
| :--- | :---: | :---: | :---: | :--- |
| **X52 Pro Flight Control System** | `0x06a3` | `0x0762` | 15 bytes | Yes (bi-color Red/Green/Amber + single-color On/Off) |
| X52 (non-Pro, reference only) | `0x06a3` | `0x0255` / `0x075c` | 14 bytes | No (brightness only) |

---

## 2. Linux Driver Architecture & Coexistence with X-Plane

### Input Path (`hidapi` / `hidraw`)
- The Linux kernel `usbhid` driver binds the X52 Pro automatically, exposing `/dev/input/event*` (consumed natively by X-Plane) and `/dev/hidraw*`.
- The plugin reads raw 15-byte HID input reports via `hidapi` (`hidapi-hidraw` backend) on a dedicated reader thread.
- Reading via `hidraw` does **not** detach or grab the kernel `usbhid` / `evdev` driver. X-Plane continues to receive all 9 analog axes natively (roll, pitch, rudder twist, throttle, 2 rotaries, thumb slider, and ministick mouse X/Y) with standard X-Plane calibration and response curves.

### Output Path (`libusb-1.0` Endpoint 0 Control Transfers)
- MFD text, MFD/LED brightness, LED colors, shift/blink indicators, and clock/date updates use vendor-specific USB control transfers sent to **Endpoint 0 (default control pipe)**:
  - `bmRequestType`: `0x40` (`LIBUSB_REQUEST_TYPE_VENDOR | LIBUSB_RECIPIENT_DEVICE | LIBUSB_ENDPOINT_OUT`)
  - `bRequest`: `0x91`
  - `wLength`: `0` (`data = NULL`)
  - `wValue`, `wIndex`: 16-bit command and payload parameters
- **No `libusb_detach_kernel_driver()` or `libusb_claim_interface()` is required** on Linux because Endpoint 0 vendor control requests bypass HID interface ownership. `usbhid` stays attached, so X-Plane does not lose joystick axes.

### Firmware Pacing & Threading Quirk
- Rapid consecutive USB vendor control transfers can be silently dropped by X52 Pro firmware.
- Sequential control transfers should be paced (e.g., ~2 ms delay between transfers) on a dedicated background worker thread—never on X-Plane's main flight loop thread—with retry handling (up to 3 attempts) on transient errors.

### Hotplug & Resilience
- The controller may be absent at startup, unplugged during flight, or reconnected at any time.
- On `LIBUSB_ERROR_NO_DEVICE` or HID read failure, both handles should close cleanly and enter a disconnected state without stalling X-Plane.
- Reconnection can be detected via `libusb` hotplug callbacks (when supported) or periodic background polling. Upon reconnection, the full MFD text, brightness, LED states, shift indicator, and clock/date configuration must be re-applied.

### Linux `udev` Permissions
Non-root users require read/write permissions on both the USB device node (for `libusb` control transfers) and the `hidraw` node (for `hidapi` input reads). Example `/etc/udev/rules.d/60-saitek-x52pro.rules`:

```udev
ACTION=="remove", GOTO="x52pro_rules_end"

# Logitech G / Saitek X52 Pro Flight Control System (06a3:0762)
SUBSYSTEM=="usb", ATTRS{idVendor}=="06a3", ATTRS{idProduct}=="0762", MODE="0664", GROUP="input", TAG+="uaccess"
SUBSYSTEM=="hidraw", ATTRS{idVendor}=="06a3", ATTRS{idProduct}=="0762", MODE="0660", GROUP="input", TAG+="uaccess"

# Virtual mouse support for throttle ministick emulation
SUBSYSTEM=="misc", KERNEL=="uinput", MODE="0660", GROUP="input", TAG+="uaccess"

LABEL="x52pro_rules_end"
```

---

## 3. 15-Byte HID Input Report Layout (X52 Pro)

Each input report from `/dev/hidraw*` is **15 bytes** (little-endian bit packing):

| Byte(s) | Bit Range | Field | Resolution / Notes |
| :---: | :---: | :--- | :--- |
| `0..3` | bits `0..9` | Stick X (Roll) | 10-bit unsigned (`0..1023`) |
| `0..3` | bits `10..19` | Stick Y (Pitch) | 10-bit unsigned (`0..1023`) |
| `0..3` | bits `20..21` | Unused padding | 2 bits |
| `0..3` | bits `22..31` | Stick Rz (Twist) | 10-bit unsigned (`0..1023`) |
| `4` | `0..7` | Throttle Z | 8-bit unsigned (`0..255`) |
| `5` | `0..7` | Small Rotary Rx | 8-bit unsigned (`0..255`) |
| `6` | `0..7` | Large Rotary Ry | 8-bit unsigned (`0..255`) |
| `7` | `0..7` | Thumb Slider | 8-bit unsigned (`0..255`) |
| `8..12` | bits `0..38` | Buttons `0..38` | 39 button bits packed little-endian (`data[8]` = bits 0–7, ..., `data[12]` bits 0–6 = buttons 32–38; bit 7 of `data[12]` unused) |
| `13` | bits `4..7` (`>> 4`) | Main POV 1 Hat | `0`=Center, `1`=N, `2`=NE, `3`=E, `4`=SE, `5`=S, `6`=SW, `7`=W, `8`=NW |
| `14` | bits `0..3` (`& 0x0F`) | Mouse Ministick X | 4-bit unsigned |
| `14` | bits `4..7` (`>> 4`) | Mouse Ministick Y | 4-bit unsigned |

### Complete Button Map (0-Indexed)

The 0-indexed bit positions in bytes `8..12` align with X-Plane's Linux `.joy` numbering (`Resources/joystick configs/Saitek X52 Pro - Linux.joy`):

| Bit Index | Physical Control | Unit | Notes |
| :---: | :--- | :--- | :--- |
| `0` | Trigger Stage 1 | Stick | First detent |
| `1` | Fire | Stick | Guarded button under spring-loaded flip cover |
| `2` | A | Stick | |
| `3` | B | Stick | |
| `4` | C | Stick | |
| `5` | Pinky Switch | Stick | Used as shift modifier in plugin |
| `6` | D | Throttle | |
| `7` | E | Throttle | |
| `8` | T1 (Up) | Stick Base | Spring-loaded toggle 1 up |
| `9` | T2 (Down) | Stick Base | Spring-loaded toggle 1 down |
| `10` | T3 (Up) | Stick Base | Spring-loaded toggle 2 up |
| `11` | T4 (Down) | Stick Base | Spring-loaded toggle 2 down |
| `12` | T5 (Up) | Stick Base | Spring-loaded toggle 3 up |
| `13` | T6 (Down) | Stick Base | Spring-loaded toggle 3 down |
| `14` | Trigger Stage 2 | Stick | Full pull; keeps bit `0` (Stage 1) asserted simultaneously |
| `15` | Mouse Click (Primary) | Throttle | Left mouse button below ministick |
| `16` | Scroll Wheel Down | Throttle | Rear index-finger wheel pulse |
| `17` | Scroll Wheel Up | Throttle | Rear index-finger wheel pulse |
| `18` | Scroll Wheel Press | Throttle | Rear index-finger wheel click |
| `19` | POV 2 North (Up) | Stick | 4 cardinal bits; diagonals assert two adjacent bits |
| `20` | POV 2 East (Right) | Stick | |
| `21` | POV 2 South (Down) | Stick | |
| `22` | POV 2 West (Left) | Stick | |
| `23` | Throttle Hat North (Up) | Throttle | 4 cardinal bits; diagonals assert two adjacent bits |
| `24` | Throttle Hat East (Right) | Throttle | |
| `25` | Throttle Hat South (Down) | Throttle | |
| `26` | Throttle Hat West (Left) | Throttle | |
| `27` | Mode 1 | Stick | 3-position rotary switch |
| `28` | Mode 2 | Stick | 3-position rotary switch |
| `29` | Mode 3 | Stick | 3-position rotary switch |
| `30` | Button Info (`i`) | Throttle | Standard button on Linux; software implements Button Info safe-mode |
| `31` | MFD Function | Throttle | Left MFD wheel press; toggles Time / Stopwatch locally in firmware (reserved by plugin) |
| `32` | MFD Start/Stop | Throttle | Operates Stopwatch / Clock zone up locally in firmware (reserved by plugin) |
| `33` | MFD Reset | Throttle | Operates Stopwatch reset / Clock zone down locally in firmware (reserved by plugin) |
| `34` | MFD Left Wheel PgUp | Throttle | Left MFD roller up (`Pg Up` in official FSX plugin; mappable in `x52-plugin`) |
| `35` | MFD Left Wheel PgDn | Throttle | Left MFD roller down (`Pg Dn` in official FSX plugin; mappable in `x52-plugin`) |
| `36` | MFD Right Wheel Up | Throttle | Right MFD roller up (mappable in `x52-plugin`) |
| `37` | MFD Right Wheel Down | Throttle | Right MFD roller down (mappable in `x52-plugin`) |
| `38` | MFD Right Wheel Select | Throttle | Press on right MFD roller (mappable in `x52-plugin`) |

### Hardware Input Quirks
- **Mode Selector Transient Zero:** While rotating the 3-position mode switch between detents, all three bits (`27`, `28`, `29`) can briefly read `0`. Software should retain the last valid mode (`1`, `2`, or `3`) whenever none of the three bits is set.
- **Two-Stage Trigger:** Pulling Trigger Stage 2 (`14`) keeps Stage 1 (`0`) depressed.
- **Cardinal Hat Bits vs. Main POV 1:** POV 2 (`19..22`) and Throttle Hat (`23..26`) report as 4 cardinal button bits (diagonals assert 2 bits simultaneously), whereas Main POV 1 is reported as an 8-direction enum (`0..8`) in byte `13`. Main POV 1 is left mapped directly in X-Plane and intentionally ignored by this plugin.
- **Pinky & Button Info on Linux:** Neither Pinky (`5`) nor Button Info (`30`) intercepts reports in hardware/kernel on Linux; both appear as normal button bits, so shift-layer and Button Info safe-mode behavior must be implemented in plugin logic.

---

## 4. USB Vendor Control Protocol (`bRequest = 0x91`)

All commands below use `bmRequestType = 0x40`, `bRequest = 0x91`, `wLength = 0`, `data = NULL`.

### Command Index Table (`wIndex`)

| `wIndex` | Function | `wValue` Encoding |
| :---: | :--- | :--- |
| `0xb1` | Set MFD Brightness | `0..128` (`0` = off, `128` = max) |
| `0xb2` | Set LED Brightness | `0..128` (`0` = off, `128` = max) |
| `0xb4` | Blink Button Info & POV LEDs | `0x51` = blink ON, `0x50` = blink OFF |
| `0xb8` | Set Individual LED State | `(led_id << 8) \| (on ? 1 : 0)` |
| `0xd1` | Write MFD Line 1 (2 chars) | `(char_odd << 8) \| char_even` (little-endian pair) |
| `0xd2` | Write MFD Line 2 (2 chars) | `(char_odd << 8) \| char_even` |
| `0xd4` | Write MFD Line 3 (2 chars) | `(char_odd << 8) \| char_even` |
| `0xd9` | Clear MFD Line 1 (`0xd1 \| 0x08`) | `0` |
| `0xda` | Clear MFD Line 2 (`0xd2 \| 0x08`) | `0` |
| `0xdc` | Clear MFD Line 3 (`0xd4 \| 0x08`) | `0` |
| `0xfd` | MFD `SHIFT` Icon | `0x51` = ON, `0x50` = OFF |
| `0xc0` | Set MFD Clock 1 | `(is_24h << 15) \| ((hour & 0x7F) << 8) \| (minute & 0xFF)` |
| `0xc1` | Set MFD Clock 2 Offset | `(is_24h << 15) \| (negative << 10) \| (abs_offset_min & 0x3FF)` |
| `0xc2` | Set MFD Clock 3 Offset | `(is_24h << 15) \| (negative << 10) \| (abs_offset_min & 0x3FF)` |
| `0xc4` | Set MFD Date (Day/Month fields) | Depends on format (DDMMYY: `(month << 8) \| day`; MMDDYY: `(day << 8) \| month`; YYMMDD: `(month << 8) \| year`) |
| `0xc8` | Set MFD Date (Year/3rd field) | DDMMYY/MMDDYY: `year` (`0..99`); YYMMDD: `day` |

### LED Capabilities & Identifier Table (`wIndex = 0xb8`)

The X52 Pro LEDs are **not RGB-addressable**:
- **2 single-color LEDs** support only **Off / On**.
- **9 bi-color LEDs** each contain separate Red and Green diodes, supporting **4 states**:
  - **Off:** Red=0, Green=0
  - **Red:** Red=1, Green=0
  - **Green:** Red=0, Green=1
  - **Amber:** Red=1, Green=1
- The **Mode Selector LED** on the stick head is hardware-controlled (Green/Amber/Red for Modes 1/2/3) and is not software-configurable.

| Logical LED | Hardware Capability | Red / Single LED ID | Green LED ID |
| :--- | :--- | :---: | :---: |
| **Fire** (cover switch) | On / Off (flip cover mechanically shifts green/red) | `0x01` | — |
| **Fire A** | Off / Red / Amber / Green | `0x02` | `0x03` |
| **Fire B** | Off / Red / Amber / Green | `0x04` | `0x05` |
| **Fire D** | Off / Red / Amber / Green | `0x06` | `0x07` |
| **Fire E** | Off / Red / Amber / Green | `0x08` | `0x09` |
| **T1 / T2** | Off / Red / Amber / Green | `0x0a` | `0x0b` |
| **T3 / T4** | Off / Red / Amber / Green | `0x0c` | `0x0d` |
| **T5 / T6** | Off / Red / Amber / Green | `0x0e` | `0x0f` |
| **POV 2** | Off / Red / Amber / Green | `0x10` | `0x11` |
| **Button Info (`i`)** | Off / Red / Amber / Green | `0x12` | `0x13` |
| **Throttle** | On / Off | `0x14` | — |

### MFD Text & Display Behavior
- The MFD text area has **3 lines × 16 ASCII characters** (`0x20`–`0x7E` standard printable ASCII; odd-length strings pad the trailing byte with space `0x20`). Common UTF-8 punctuation and accented Latin characters are transliterated to single 7-bit ASCII characters before truncating to 16 characters.
- Writing a line requires clearing it first (`0xd9` / `0xda` / `0xdc`) and then sending up to 8 two-character transfers (`0xd1` / `0xd2` / `0xd4`).
- Chosen 3-line plugin layout:
  - **Startup (no aircraft loaded):**
    - **Line 1:** `X52 Pro Config`
    - **Line 2:** `Copyright 2026`
    - **Line 3:** `Kyle D. Ross`
  - **Active aircraft loaded:**
    - **Line 1:** Active mode's optional `description` (blank if empty; horizontally scrolled when wider than 16 characters)
    - **Line 2:** Transient status (`Ready`, `Config Saved`) or pressed button `Description` (or `Unmapped`), auto-clearing once the button is released, at least 4 seconds have elapsed, and (for messages wider than 16 characters) one full scroll cycle including the 2-second end halt has completed
    - **Line 3:** `[Button Info]` when Button Info mode is engaged; blank otherwise
- The **MODE `1` / `2` / `3`** indicator at the top of the MFD is controlled in hardware by the rotary switch; the **`SHIFT`** indicator is controlled by software via `0xfd`.
- The **Clock / Date / Stopwatch** section at the bottom of the MFD runs in controller firmware once initialized (`0xc0`–`0xc8`), synchronized on connect and on minute rollover.

---

## 5. Reference & Licensing Note

Protocol details in this document were verified against the open-source `nirenjan/libx52` project (`https://github.com/nirenjan/libx52`), which is licensed under `GPL-2.0-only WITH Classpath-exception-2.0`. This plugin will implement a clean-room C++23 USB/HID layer directly against `libusb-1.0` (LGPL-2.1 system shared library) and `hidapi` (BSD-3-Clause / HIDAPI) rather than incorporating GPL source code.
