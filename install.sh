#!/bin/bash
# Copyright 2026 Kyle D. Ross
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
UDEV_RULE_NAME="60-saitek-x52pro.rules"
UDEV_DEST="/etc/udev/rules.d/$UDEV_RULE_NAME"

NON_INTERACTIVE=false
SKIP_UDEV=false
XPLANE_DIR=""

usage() {
    cat <<EOF
Usage: $(basename "$0") [OPTIONS]

Install or upgrade the X52 Pro plugin for X-Plane 12 on Linux.
Existing aircraft mappings (mappings/*.json) and settings.json are preserved.

Options:
  --xplane-dir <path>   Path to X-Plane 12 root directory
  -y, --non-interactive Skip confirmation prompts and use defaults
  --skip-udev           Skip installing udev rules into /etc/udev/rules.d
  -h, --help            Show this help message
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --xplane-dir)
            if [[ $# -lt 2 || -z "$2" ]]; then
                echo "Error: --xplane-dir requires a directory argument." >&2
                exit 1
            fi
            XPLANE_DIR="$2"
            shift 2
            ;;
        -y|--non-interactive)
            NON_INTERACTIVE=true
            shift
            ;;
        --skip-udev)
            SKIP_UDEV=true
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "Error: Unknown option: $1" >&2
            usage >&2
            exit 1
            ;;
    esac
done

resolve_user_home() {
    if [[ -n "${SUDO_USER:-}" ]]; then
        getent passwd "$SUDO_USER" | cut -d: -f6
    else
        printf '%s\n' "$HOME"
    fi
}

run_privileged() {
    if [[ "${EUID:-$(id -u)}" -eq 0 ]]; then
        "$@"
    elif sudo -n true 2>/dev/null; then
        sudo -n "$@"
    elif command -v pkexec >/dev/null 2>&1; then
        pkexec "$@"
    else
        echo "Error: Elevated privileges required, but neither passwordless sudo nor pkexec is available." >&2
        return 1
    fi
}

# Locate staged build artifacts (works from release/docker-output dir or repo root)
SOURCE_DIR="$SCRIPT_DIR"
if [[ ! -f "$SOURCE_DIR/x52-plugin.xpl" && -f "$SCRIPT_DIR/docker-output/x52-plugin.xpl" ]]; then
    SOURCE_DIR="$SCRIPT_DIR/docker-output"
fi

PLUGIN_BIN="$SOURCE_DIR/x52-plugin.xpl"
UI_SRC="$SOURCE_DIR/ui"
if [[ ! -d "$UI_SRC" && -d "$SCRIPT_DIR/ui" ]]; then
    UI_SRC="$SCRIPT_DIR/ui"
fi

UDEV_SRC="$SOURCE_DIR/$UDEV_RULE_NAME"
if [[ ! -f "$UDEV_SRC" && -f "$SCRIPT_DIR/resources/$UDEV_RULE_NAME" ]]; then
    UDEV_SRC="$SCRIPT_DIR/resources/$UDEV_RULE_NAME"
fi

UNINSTALL_SRC="$SOURCE_DIR/uninstall.sh"
if [[ ! -f "$UNINSTALL_SRC" && -f "$SCRIPT_DIR/uninstall.sh" ]]; then
    UNINSTALL_SRC="$SCRIPT_DIR/uninstall.sh"
fi

if [[ "$SOURCE_DIR" == "$SCRIPT_DIR" && -f "$SCRIPT_DIR/documentation/configuration-contract.md" ]]; then
    AGENTS_SRC="$SCRIPT_DIR/documentation/configuration-contract.md"
else
    AGENTS_SRC="$SOURCE_DIR/AGENTS.md"
    if [[ ! -f "$AGENTS_SRC" && -f "$SCRIPT_DIR/documentation/configuration-contract.md" ]]; then
        AGENTS_SRC="$SCRIPT_DIR/documentation/configuration-contract.md"
    fi
fi

for required_file in "$PLUGIN_BIN" "$SOURCE_DIR/LICENSE" "$SOURCE_DIR/LICENSES" "$SOURCE_DIR/NOTICE" "$AGENTS_SRC" "$UNINSTALL_SRC"; do
    if [[ ! -f "$required_file" ]]; then
        echo "Error: Required artifact not found: $required_file" >&2
        echo "Run ./docker-build.sh first if running from the source repository." >&2
        exit 1
    fi
done

if [[ ! -d "$UI_SRC" ]]; then
    echo "Error: Required UI directory not found: $UI_SRC" >&2
    exit 1
fi

echo "=========================================="
echo "  X52 Pro X-Plane 12 Plugin Installer"
echo "=========================================="
echo ""

# Verify runtime shared library dependencies
if command -v ldd >/dev/null 2>&1; then
    missing_deps="$(ldd "$PLUGIN_BIN" 2>/dev/null | grep 'not found' || true)"
    if [[ -n "$missing_deps" ]]; then
        echo "Error: Missing shared library dependencies for x52-plugin.xpl:" >&2
        echo "$missing_deps" >&2
        echo "Install missing packages (e.g. libusb-1.0-0, libudev1, libdbus-1-3) and try again." >&2
        exit 1
    fi
fi

# Detect X-Plane 12 installation directory
if [[ -z "$XPLANE_DIR" ]]; then
    USER_HOME="$(resolve_user_home)"
    XP_INSTALL_LIST="$USER_HOME/.x-plane/x-plane_install_12.txt"
    declare -a CANDIDATES=()

    if [[ -f "$XP_INSTALL_LIST" ]]; then
        while IFS= read -r line || [[ -n "$line" ]]; do
            line="${line//$'\r'/}"
            [[ -z "$line" ]] && continue
            if [[ -d "$line/Resources/plugins" ]]; then
                CANDIDATES+=("$line")
            fi
        done < "$XP_INSTALL_LIST"
    fi

    if [[ "${#CANDIDATES[@]}" -eq 1 ]]; then
        XPLANE_DIR="${CANDIDATES[0]}"
    elif [[ "${#CANDIDATES[@]}" -gt 1 ]]; then
        latest_dir=""
        latest_mtime=0
        for dir in "${CANDIDATES[@]}"; do
            mtime="$(stat -c %Y "$dir" 2>/dev/null || echo 0)"
            if [[ "$mtime" -gt "$latest_mtime" ]]; then
                latest_mtime="$mtime"
                latest_dir="$dir"
            fi
        done
        if [[ "$NON_INTERACTIVE" == true ]]; then
            XPLANE_DIR="$latest_dir"
        else
            echo "Multiple X-Plane 12 installations found:"
            for i in "${!CANDIDATES[@]}"; do
                echo "  [$((i + 1))] ${CANDIDATES[$i]}"
            done
            read -r -p "Select installation [1-${#CANDIDATES[@]}] (default: $latest_dir): " selection
            if [[ -z "$selection" ]]; then
                XPLANE_DIR="$latest_dir"
            elif [[ "$selection" =~ ^[0-9]+$ ]] && [[ "$selection" -ge 1 && "$selection" -le "${#CANDIDATES[@]}" ]]; then
                XPLANE_DIR="${CANDIDATES[$((selection - 1))]}"
            else
                echo "Error: Invalid selection." >&2
                exit 1
            fi
        fi
    else
        if [[ "$NON_INTERACTIVE" == true ]]; then
            echo "Error: Could not auto-detect X-Plane 12. Pass --xplane-dir <path>." >&2
            exit 1
        fi
        read -r -p "Enter path to X-Plane 12 root directory: " XPLANE_DIR
    fi
fi

XPLANE_DIR="${XPLANE_DIR%/}"
if [[ ! -d "$XPLANE_DIR/Resources/plugins" ]]; then
    echo "Error: Invalid X-Plane 12 directory (missing Resources/plugins): $XPLANE_DIR" >&2
    exit 1
fi

DEST_DIR="$XPLANE_DIR/Resources/plugins/x52-plugin"
echo "Target X-Plane directory : $XPLANE_DIR"
echo "Target plugin directory  : $DEST_DIR"
echo ""

if [[ "$NON_INTERACTIVE" == false ]]; then
    if [[ -d "$DEST_DIR" ]]; then
        read -r -p "Existing x52-plugin installation found. Upgrade it (preserving mappings and settings)? [Y/n]: " confirm
    else
        read -r -p "Proceed with installation? [Y/n]: " confirm
    fi
    if [[ -n "$confirm" && ! "$confirm" =~ ^[Yy]$ ]]; then
        echo "Installation cancelled."
        exit 0
    fi
fi

# Install binary, UI, licenses, and uninstaller while preserving mappings/ and settings.json
mkdir -p "$DEST_DIR/lin_x64"
mkdir -p "$DEST_DIR/mappings"

rm -f "$DEST_DIR/lin_x64/x52plugin.xpl" "$DEST_DIR/lin_x64/x52-plugin.xpl"
cp -f "$PLUGIN_BIN" "$DEST_DIR/lin_x64/x52-plugin.xpl"
chmod 755 "$DEST_DIR/lin_x64/x52-plugin.xpl"

rm -rf "$DEST_DIR/ui"
cp -r "$UI_SRC" "$DEST_DIR/ui"

cp -f "$SOURCE_DIR/LICENSE" "$DEST_DIR/LICENSE"
cp -f "$SOURCE_DIR/LICENSES" "$DEST_DIR/LICENSES"
cp -f "$SOURCE_DIR/NOTICE" "$DEST_DIR/NOTICE"
cp -f "$AGENTS_SRC" "$DEST_DIR/AGENTS.md"
cp -f "$UNINSTALL_SRC" "$DEST_DIR/uninstall.sh"
chmod 755 "$DEST_DIR/uninstall.sh"

echo "Installed plugin files to $DEST_DIR"

# Install udev rule for non-root access to Saitek/Logitech X52 Pro (06a3:0762) and /dev/uinput
if [[ "$SKIP_UDEV" == false && -f "$UDEV_SRC" ]]; then
    if [[ -f "$UDEV_DEST" ]] && cmp -s "$UDEV_SRC" "$UDEV_DEST"; then
        echo "udev rules already up to date at $UDEV_DEST"
    else
        install_udev=true
        if [[ "$NON_INTERACTIVE" == false ]]; then
            echo ""
            read -r -p "Install udev rules to $UDEV_DEST for non-root X52 Pro and virtual mouse (/dev/uinput) access? [Y/n]: " udev_confirm
            if [[ -n "$udev_confirm" && ! "$udev_confirm" =~ ^[Yy]$ ]]; then
                install_udev=false
            fi
        fi

        if [[ "$install_udev" == true ]]; then
            run_privileged sh -c 'install -m 644 "$1" "$2" && (modprobe uinput 2>/dev/null || true) && udevadm control --reload-rules && (udevadm trigger --subsystem-match=usb --subsystem-match=hidraw || true) && (udevadm trigger --subsystem-match=misc --sysname-match=uinput || true)' _ "$UDEV_SRC" "$UDEV_DEST"
            echo "Installed udev rules to $UDEV_DEST"
            echo "Note: Unplug and replug the X52 Pro (or log out/in) if permissions do not take effect immediately."
        else
            echo "Skipped udev rules installation."
        fi
    fi
fi

echo ""
echo "Installation complete."
echo "Mappings directory: $DEST_DIR/mappings"
