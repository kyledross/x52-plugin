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
IMAGE_NAME="x52-plugin-builder"
CONTAINER_NAME="x52-plugin-build-temp"

echo "=========================================="
echo "X52 Pro X-Plane Plugin - Docker Build"
echo "=========================================="
echo ""

if ! command -v docker &> /dev/null; then
    echo "Error: Docker is not installed or not in PATH"
    exit 1
fi

if ! docker ps &> /dev/null; then
    echo "Error: Cannot connect to Docker daemon."
    exit 1
fi

echo "Building Docker image: $IMAGE_NAME"
docker build -t "$IMAGE_NAME" "$SCRIPT_DIR"
echo ""

docker rm -f "$CONTAINER_NAME" 2>/dev/null || true

mkdir -p "$SCRIPT_DIR/docker-build"
mkdir -p "$SCRIPT_DIR/docker-output"

if [ -f "$SCRIPT_DIR/CMakeCache.txt" ]; then
    rm -f "$SCRIPT_DIR/CMakeCache.txt"
fi
if [ -d "$SCRIPT_DIR/CMakeFiles" ]; then
    rm -rf "$SCRIPT_DIR/CMakeFiles"
fi

DOCKER_USER_ARGS=()
if docker info 2>/dev/null | grep -qiE 'rootless:\s*true'; then
    echo "Detected rootless container runtime; running container as root (maps to host user)"
else
    DOCKER_USER_ARGS=(--user "$(id -u):$(id -g)")
    echo "Detected rootful container runtime; running container as host UID $(id -u)"
fi
echo ""

docker run --rm \
    --name "$CONTAINER_NAME" \
    "${DOCKER_USER_ARGS[@]}" \
    -v "$SCRIPT_DIR:/source:ro,Z" \
    -v "$SCRIPT_DIR/docker-build:/build:Z" \
    -v "$SCRIPT_DIR/docker-output:/output:Z" \
    "$IMAGE_NAME" \
    bash -c '
        set -euo pipefail
        echo "Configuring build with CMake..."
        cd /build
        cmake /source \
            -DCMAKE_BUILD_TYPE=Release \
            -DCMAKE_C_COMPILER=clang \
            -DCMAKE_CXX_COMPILER=clang++
        echo ""
        echo "Building plugin..."
        cmake --build . --target x52plugin -j"$(nproc)"
        echo ""
        echo "Building tests..."
        cmake --build . --target x52plugin_tests -j"$(nproc)"
        echo ""
        echo "Running tests..."
        ctest --output-on-failure
        echo ""
        echo "Staging output to /output..."
        rm -f /output/*.xpl
        cp -v /build/x52-plugin.xpl /output/x52-plugin.xpl
        cp -v /source/LICENSE /output/LICENSE
        cp -v /source/LICENSES /output/LICENSES
        cp -v /source/NOTICE /output/NOTICE
        cp -v /source/documentation/configuration-contract.md /output/AGENTS.md
        cp -v /source/resources/60-saitek-x52pro.rules /output/60-saitek-x52pro.rules
        cp -v /source/install.sh /output/install.sh
        cp -v /source/uninstall.sh /output/uninstall.sh
        chmod 755 /output/install.sh /output/uninstall.sh
        rm -rf /output/ui
        cp -rv /source/ui /output/ui
        echo ""
        echo "Runtime shared library dependencies:"
        ldd /output/x52-plugin.xpl || true
    '

echo ""
echo "=========================================="
echo "Build Complete: $SCRIPT_DIR/docker-output/"
echo "Run ./docker-output/install.sh to install (or ./docker-output/uninstall.sh to remove)."
echo "=========================================="
