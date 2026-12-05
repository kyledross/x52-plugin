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

Uninstall the X52 Pro plugin from X-Plane 12 on Linux.
Preserves aircraft mappings (mappings/*.json) and settings.json.

Options:
  --xplane-dir <path>   Path to X-Plane 12 root directory
  -y, --non-interactive Skip confirmation prompts and proceed with defaults
  --skip-udev           Leave udev rules in /etc/udev/rules.d untouched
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

echo "=========================================="
echo "  X52 Pro X-Plane 12 Plugin Uninstaller"
echo "=========================================="
echo ""

# If running directly from <XPLANE_DIR>/Resources/plugins/x52-plugin/uninstall.sh, infer XPLANE_DIR
if [[ -z "$XPLANE_DIR" ]]; then
    parent_dir="$(dirname "$SCRIPT_DIR")"
    if [[ "$(basename "$SCRIPT_DIR")" == "x52-plugin" && "$parent_dir" == */Resources/plugins ]]; then
        XPLANE_DIR="${parent_dir%/Resources/plugins}"
    fi
fi

if [[ -z "$XPLANE_DIR" ]]; then
    USER_HOME="$(resolve_user_home)"
    XP_INSTALL_LIST="$USER_HOME/.x-plane/x-plane_install_12.txt"
    declare -a CANDIDATES=()

    if [[ -f "$XP_INSTALL_LIST" ]]; then
        while IFS= read -r line || [[ -n "$line" ]]; do
            line="${line//$'\r'/}"
            [[ -z "$line" ]] && continue
            if [[ -d "$line/Resources/plugins/x52-plugin" ]]; then
                CANDIDATES+=("$line")
            fi
        done < "$XP_INSTALL_LIST"
    fi

    if [[ "${#CANDIDATES[@]}" -eq 1 ]]; then
        XPLANE_DIR="${CANDIDATES[0]}"
    elif [[ "${#CANDIDATES[@]}" -gt 1 ]]; then
        if [[ "$NON_INTERACTIVE" == true ]]; then
            XPLANE_DIR="${CANDIDATES[0]}"
        else
            echo "Multiple X-Plane 12 installations with x52-plugin found:"
            for i in "${!CANDIDATES[@]}"; do
                echo "  [$((i + 1))] ${CANDIDATES[$i]}"
            done
            read -r -p "Select installation to uninstall from [1-${#CANDIDATES[@]}]: " selection
            if [[ "$selection" =~ ^[0-9]+$ ]] && [[ "$selection" -ge 1 && "$selection" -le "${#CANDIDATES[@]}" ]]; then
                XPLANE_DIR="${CANDIDATES[$((selection - 1))]}"
            else
                echo "Error: Invalid selection." >&2
                exit 1
            fi
        fi
    else
        if [[ "$NON_INTERACTIVE" == true ]]; then
            echo "Error: Could not auto-detect x52-plugin installation. Pass --xplane-dir <path>." >&2
            exit 1
        fi
        read -r -p "Enter path to X-Plane 12 root directory: " XPLANE_DIR
    fi
fi

XPLANE_DIR="${XPLANE_DIR%/}"
DEST_DIR="$XPLANE_DIR/Resources/plugins/x52-plugin"

if [[ ! -d "$DEST_DIR" ]]; then
    echo "Plugin directory not found at $DEST_DIR; nothing to remove."
else
    if [[ "$NON_INTERACTIVE" == false ]]; then
        read -r -p "Remove x52-plugin binaries and UI from $DEST_DIR (preserving mappings and settings)? [y/N]: " confirm
        if [[ ! "$confirm" =~ ^[Yy]$ ]]; then
            echo "Uninstall cancelled."
            exit 0
        fi
    fi

    rm -rf "$DEST_DIR/lin_x64"
    rm -rf "$DEST_DIR/ui"
    rm -f "$DEST_DIR/LICENSE" "$DEST_DIR/LICENSES" "$DEST_DIR/NOTICE" "$DEST_DIR/AGENTS.md" "$DEST_DIR/uninstall.sh"

    # Preserve mappings/ and settings.json; only remove top directory if empty
    rmdir "$DEST_DIR" 2>/dev/null || true

    echo "Removed plugin binaries and UI files."
    if [[ -d "$DEST_DIR/mappings" ]]; then
        echo "Preserved mappings directory: $DEST_DIR/mappings"
    fi
    if [[ -f "$DEST_DIR/settings.json" ]]; then
        echo "Preserved settings file     : $DEST_DIR/settings.json"
    fi
fi

# Optionally remove udev rules
if [[ "$SKIP_UDEV" == false && -f "$UDEV_DEST" ]]; then
    remove_udev=true
    if [[ "$NON_INTERACTIVE" == false ]]; then
        echo ""
        read -r -p "Remove udev rules at $UDEV_DEST? [y/N]: " udev_confirm
        if [[ ! "$udev_confirm" =~ ^[Yy]$ ]]; then
            remove_udev=false
        fi
    fi

    if [[ "$remove_udev" == true ]]; then
        run_privileged sh -c 'rm -f "$1" && udevadm control --reload-rules && (udevadm trigger --subsystem-match=usb --subsystem-match=hidraw || true) && (udevadm trigger --subsystem-match=misc --sysname-match=uinput || true)' _ "$UDEV_DEST"
        echo "Removed udev rules from $UDEV_DEST"
    else
        echo "Left udev rules at $UDEV_DEST"
    fi
fi

echo ""
echo "Uninstall complete."
