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

# Ubuntu 26.04 LTS build environment for X-Plane 12 plugin
FROM docker.io/library/ubuntu:26.04

ENV DEBIAN_FRONTEND=noninteractive

RUN for i in 1 2 3; do \
    apt-get update && apt-get install -y --no-install-recommends \
        ca-certificates \
        clang \
        cmake \
        git \
        libudev-dev \
        libusb-1.0-0-dev \
        libdbus-1-dev \
        lld \
        make \
        ninja-build \
        pkg-config \
    && break || { \
        echo "apt-get attempt $i failed, retrying in 15s..."; \
        sleep 15; \
    }; \
done && rm -rf /var/lib/apt/lists/*

WORKDIR /workspace

CMD ["/bin/bash"]
