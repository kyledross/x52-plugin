/*
 * Copyright 2026 Kyle D. Ross
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "hardware/UinputVirtualMouse.h"

#include "hardware/X52Protocol.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace x52 {

UinputVirtualMouse::~UinputVirtualMouse() {
    Close();
}

bool UinputVirtualMouse::Open() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_fd >= 0) {
        return true;
    }

    const int fd = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        const int err = errno;
        if (err == EACCES || err == EPERM) {
            m_lastError =
                "Permission denied opening /dev/uinput; add a udev rule granting uaccess to /dev/uinput";
        } else if (err == ENOENT) {
            m_lastError = "/dev/uinput not found; ensure the uinput kernel module is loaded";
        } else {
            m_lastError = std::string("Failed to open /dev/uinput: ") + std::strerror(err);
        }
        return false;
    }

    auto failOpen = [&](const char* step) {
        const int err = errno;
        m_lastError = std::string("Failed to configure /dev/uinput (") + step + "): " + std::strerror(err);
        ::close(fd);
        return false;
    };

    if (::ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0) return failOpen("UI_SET_EVBIT EV_KEY");
    if (::ioctl(fd, UI_SET_KEYBIT, BTN_LEFT) < 0) return failOpen("UI_SET_KEYBIT BTN_LEFT");
    if (::ioctl(fd, UI_SET_KEYBIT, BTN_RIGHT) < 0) return failOpen("UI_SET_KEYBIT BTN_RIGHT");
    if (::ioctl(fd, UI_SET_KEYBIT, BTN_MIDDLE) < 0) return failOpen("UI_SET_KEYBIT BTN_MIDDLE");

    if (::ioctl(fd, UI_SET_EVBIT, EV_REL) < 0) return failOpen("UI_SET_EVBIT EV_REL");
    if (::ioctl(fd, UI_SET_RELBIT, REL_X) < 0) return failOpen("UI_SET_RELBIT REL_X");
    if (::ioctl(fd, UI_SET_RELBIT, REL_Y) < 0) return failOpen("UI_SET_RELBIT REL_Y");
    if (::ioctl(fd, UI_SET_RELBIT, REL_WHEEL) < 0) return failOpen("UI_SET_RELBIT REL_WHEEL");

    uinput_setup usetup{};
    usetup.id.bustype = BUS_USB;
    usetup.id.vendor = kVendorId;
    usetup.id.product = kProductIdX52Pro;
    usetup.id.version = 1;
    std::strncpy(usetup.name, "X52 Pro Virtual Mouse", UINPUT_MAX_NAME_SIZE - 1);

    if (::ioctl(fd, UI_DEV_SETUP, &usetup) < 0) return failOpen("UI_DEV_SETUP");
    if (::ioctl(fd, UI_DEV_CREATE) < 0) return failOpen("UI_DEV_CREATE");

    m_fd = fd;
    m_leftButtonDown = false;
    m_rightButtonDown = false;
    m_lastError.clear();
    return true;
}

void UinputVirtualMouse::Close() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_fd < 0) {
        return;
    }

    if (m_leftButtonDown) {
        WriteEventLocked(EV_KEY, BTN_LEFT, 0);
        m_leftButtonDown = false;
    }
    if (m_rightButtonDown) {
        WriteEventLocked(EV_KEY, BTN_RIGHT, 0);
        m_rightButtonDown = false;
    }
    WriteEventLocked(EV_SYN, SYN_REPORT, 0);

    ::ioctl(m_fd, UI_DEV_DESTROY);
    ::close(m_fd);
    m_fd = -1;
}

bool UinputVirtualMouse::IsOpen() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_fd >= 0;
}

std::string UinputVirtualMouse::LastError() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_lastError;
}

void UinputVirtualMouse::MoveRelative(int dx, int dy) {
    if (dx == 0 && dy == 0) {
        return;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_fd < 0) {
        return;
    }

    if (dx != 0) {
        WriteEventLocked(EV_REL, REL_X, dx);
    }
    if (dy != 0) {
        WriteEventLocked(EV_REL, REL_Y, dy);
    }
    WriteEventLocked(EV_SYN, SYN_REPORT, 0);
}

void UinputVirtualMouse::ScrollWheel(int delta) {
    if (delta == 0) {
        return;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_fd < 0) {
        return;
    }

    WriteEventLocked(EV_REL, REL_WHEEL, delta);
    WriteEventLocked(EV_SYN, SYN_REPORT, 0);
}

void UinputVirtualMouse::SetLeftButton(bool pressed) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_fd < 0 || m_leftButtonDown == pressed) {
        return;
    }

    m_leftButtonDown = pressed;
    WriteEventLocked(EV_KEY, BTN_LEFT, pressed ? 1 : 0);
    WriteEventLocked(EV_SYN, SYN_REPORT, 0);
}

void UinputVirtualMouse::SetRightButton(bool pressed) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_fd < 0 || m_rightButtonDown == pressed) {
        return;
    }

    m_rightButtonDown = pressed;
    WriteEventLocked(EV_KEY, BTN_RIGHT, pressed ? 1 : 0);
    WriteEventLocked(EV_SYN, SYN_REPORT, 0);
}

bool UinputVirtualMouse::WriteEventLocked(unsigned short type, unsigned short code, int value) {
    input_event ev{};
    ev.type = type;
    ev.code = code;
    ev.value = value;
    const ssize_t written = ::write(m_fd, &ev, sizeof(ev));
    return written == static_cast<ssize_t>(sizeof(ev));
}

} // namespace x52
