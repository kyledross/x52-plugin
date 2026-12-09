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

#include "ui/BrowserWindow.h"

#include "hardware/X52Protocol.h"

#include <XPLMUtilities.h>
#include <nlohmann/json.hpp>

#include <string>
#include <sys/wait.h>
#include <unistd.h>

namespace x52::ui {

namespace {

constexpr int kDefaultWidth = 1120;
constexpr int kDefaultHeight = 760;

void OpenExternalUrl(const std::string& url) {
    // Double-fork to detach xdg-open without leaving zombie processes.
    const pid_t pid = fork();
    if (pid == 0) {
        if (fork() == 0) {
            execlp("xdg-open", "xdg-open", url.c_str(), static_cast<char*>(nullptr));
            _exit(0);
        }
        _exit(0);
    }
    if (pid > 0) {
        waitpid(pid, nullptr, 0);
    }
}

} // namespace

BrowserWindow::BrowserWindow(std::string uiHtmlPath, BrowserBridge& bridge)
    : m_uiHtmlPath(std::move(uiHtmlPath)),
      m_bridge(bridge) {}

BrowserWindow::~BrowserWindow() {
    Destroy();
}

void BrowserWindow::EnsureCreated() {
    if (m_window != nullptr) {
        return;
    }

    int screenLeft = 0;
    int screenTop = 1080;
    int screenRight = 1920;
    int screenBottom = 0;
    XPLMGetScreenBoundsGlobal(&screenLeft, &screenTop, &screenRight, &screenBottom);

    const int centerX = (screenLeft + screenRight) / 2;
    const int centerY = (screenBottom + screenTop) / 2;

    XPLMCreateWindow_t params{};
    params.structSize = sizeof(XPLMCreateWindow_t);
    params.left = centerX - (kDefaultWidth / 2);
    params.top = centerY + (kDefaultHeight / 2);
    params.right = centerX + (kDefaultWidth / 2);
    params.bottom = centerY - (kDefaultHeight / 2);
    params.visible = 0;
    params.drawWindowFunc = nullptr;
    params.handleMouseClickFunc = nullptr;
    params.handleKeyFunc = nullptr;
    params.handleCursorFunc = nullptr;
    params.handleMouseWheelFunc = nullptr;
    params.refcon = this;
    params.decorateAsFloatingWindow = xplm_WindowDecorationRoundRectangle;
    params.layer = xplm_WindowLayerFloatingWindows;
    params.handleRightClickFunc = nullptr;
    params.contentType = xplm_WindowContentTypeBrowser;
    params.browserLoadFinishedFunc = &BrowserWindow::OnBrowserLoadFinished;
    params.browserLoadErrorFunc = &BrowserWindow::OnBrowserLoadError;

    m_window = XPLMCreateWindowEx(&params);
    if (!m_window) {
        XPLMDebugString("x52plugin: Failed to create XPLM440 browser window\n");
        return;
    }

    XPLMSetWindowTitle(m_window, "X52 Pro Config");
    XPLMSetWindowResizingLimits(m_window, 760, 520, 2200, 1400);

    XPLMWindowAddBrowserFunction(m_window, "getInitialState", &BrowserWindow::OnGetInitialState, this);
    XPLMWindowAddBrowserFunction(m_window, "searchCommands", &BrowserWindow::OnSearchCommands, this);
    XPLMWindowAddBrowserFunction(m_window, "searchDataRefs", &BrowserWindow::OnSearchDataRefs, this);
    XPLMWindowAddBrowserFunction(m_window, "readDataRefs", &BrowserWindow::OnReadDataRefs, this);
    XPLMWindowAddBrowserFunction(m_window, "identifyLed", &BrowserWindow::OnIdentifyLed, this);
    XPLMWindowAddBrowserFunction(m_window, "previewHardware", &BrowserWindow::OnPreviewHardware, this);
    XPLMWindowAddBrowserFunction(m_window, "copyFromAircraft", &BrowserWindow::OnCopyFromAircraft, this);
    XPLMWindowAddBrowserFunction(m_window, "saveConfig", &BrowserWindow::OnSaveConfig, this);
    XPLMWindowAddBrowserFunction(m_window, "discardConfig", &BrowserWindow::OnDiscardConfig, this);
    XPLMWindowAddBrowserFunction(m_window, "getLegalText", &BrowserWindow::OnGetLegalText, this);
    XPLMWindowAddBrowserFunction(m_window, "openExternalUrl", &BrowserWindow::OnOpenExternalUrl, this);

    const std::string url = BrowserBridge::PathToFileUrl(m_uiHtmlPath);
    XPLMWindowSetURL(m_window, url.c_str());
}

void BrowserWindow::Toggle() {
    if (IsVisible()) {
        Hide();
    } else {
        Show();
    }
}

void BrowserWindow::Show() {
    EnsureCreated();
    if (!m_window) {
        return;
    }
    XPLMSetWindowIsVisible(m_window, 1);
    XPLMBringWindowToFront(m_window);
    m_notifiedVisible = true;
    if (m_loaded) {
        InjectJsonCall("x52OnEvent", m_bridge.BuildWindowVisibilityEventJson(true));
    }
    NotifyStatusChanged();
}

void BrowserWindow::Hide() {
    if (m_window) {
        XPLMSetWindowIsVisible(m_window, 0);
        m_bridge.RestoreSavedHardware();
        NotifyWindowHidden();
    }
}

bool BrowserWindow::IsVisible() const {
    return m_window != nullptr && XPLMGetWindowIsVisible(m_window) != 0;
}

void BrowserWindow::Destroy() {
    if (m_window) {
        XPLMDestroyWindow(m_window);
        m_window = nullptr;
        m_loaded = false;
        m_notifiedVisible = false;
    }
}

void BrowserWindow::NotifyButtonEvent(const X52ButtonEvent& event) {
    if (!IsVisible() || !m_loaded) {
        return;
    }

    nlohmann::json payload = {
        {"type", "button"},
        {"button", event.button},
        {"buttonName", ButtonName(event.button)},
        {"pressed", event.pressed},
        {"mode", event.mode},
        {"shifted", event.shifted},
        {"modifier", IsModifierButton(event.button)},
        {"firmwareReserved", IsFirmwareReservedButton(event.button)},
    };
    if (const auto led = LedForButton(event.button); led.has_value()) {
        payload["led"] = LedKeyName(*led);
    }
    InjectJsonCall("x52OnEvent", payload.dump());
}

void BrowserWindow::NotifyStatusChanged() {
    if (!IsVisible() || !m_loaded) {
        return;
    }
    InjectJsonCall("x52OnEvent", m_bridge.BuildStatusEventJson());
}

void BrowserWindow::NotifyAircraftChanged() {
    if (!m_window || !m_loaded) {
        return;
    }
    InjectJsonCall("x52OnEvent", m_bridge.BuildAircraftChangedEventJson());
}

void BrowserWindow::NotifyWindowHidden() {
    if (!m_notifiedVisible) {
        return;
    }
    m_notifiedVisible = false;
    if (m_window && m_loaded) {
        InjectJsonCall("x52OnEvent", m_bridge.BuildWindowVisibilityEventJson(false));
    }
}

void BrowserWindow::InjectJsonCall(const char* jsFunctionName, const std::string& jsonPayload) {
    if (!m_window || !m_loaded) {
        return;
    }
    std::string script = "if (typeof window.";
    script += jsFunctionName;
    script += " === 'function') { window.";
    script += jsFunctionName;
    script += "(";
    script += jsonPayload;
    script += "); }";
    XPLMWindowInjectScript(m_window, script.c_str());
}

void BrowserWindow::OnBrowserLoadFinished(XPLMWindowID /*inWindow*/,
                                          const char* inURL,
                                          void* inRefcon) {
    auto* self = static_cast<BrowserWindow*>(inRefcon);
    if (!self) {
        return;
    }
    self->m_loaded = true;
    std::string msg = "x52plugin: Browser UI loaded: ";
    msg += (inURL ? inURL : "(null)");
    msg += "\n";
    XPLMDebugString(msg.c_str());
    self->InjectJsonCall("x52OnEvent", self->m_bridge.BuildInitialStateEventJson());
}

void BrowserWindow::OnBrowserLoadError(XPLMWindowID /*inWindow*/,
                                       const char* inURL,
                                       const char* inError,
                                       void* inRefcon) {
    auto* self = static_cast<BrowserWindow*>(inRefcon);
    if (self) {
        self->m_loaded = false;
    }
    std::string msg = "x52plugin: Browser UI failed to load ";
    msg += (inURL ? inURL : "(null)");
    msg += ": ";
    msg += (inError ? inError : "unknown error");
    msg += "\n";
    XPLMDebugString(msg.c_str());
}

const char* BrowserWindow::OnGetInitialState(XPLMWindowID /*inWindowID*/,
                                             const char* /*inJSON*/,
                                             void* inRefcon) {
    auto* self = static_cast<BrowserWindow*>(inRefcon);
    if (!self) {
        return XPLMReturnString("null");
    }
    const std::string res = self->m_bridge.HandleGetInitialState();
    return XPLMReturnString(res.c_str());
}

const char* BrowserWindow::OnSearchCommands(XPLMWindowID /*inWindowID*/,
                                            const char* inJSON,
                                            void* inRefcon) {
    auto* self = static_cast<BrowserWindow*>(inRefcon);
    if (!self) {
        return XPLMReturnString("{\"items\":[]}");
    }
    const std::string res = self->m_bridge.HandleSearchCommands(inJSON ? inJSON : "{}");
    return XPLMReturnString(res.c_str());
}

const char* BrowserWindow::OnSearchDataRefs(XPLMWindowID /*inWindowID*/,
                                            const char* inJSON,
                                            void* inRefcon) {
    auto* self = static_cast<BrowserWindow*>(inRefcon);
    if (!self) {
        return XPLMReturnString("{\"items\":[]}");
    }
    const std::string res = self->m_bridge.HandleSearchDataRefs(inJSON ? inJSON : "{}");
    return XPLMReturnString(res.c_str());
}

const char* BrowserWindow::OnReadDataRefs(XPLMWindowID /*inWindowID*/,
                                          const char* inJSON,
                                          void* inRefcon) {
    auto* self = static_cast<BrowserWindow*>(inRefcon);
    if (!self) {
        return XPLMReturnString("{\"values\":{}}");
    }
    const std::string res = self->m_bridge.HandleReadDataRefs(inJSON ? inJSON : "{}");
    return XPLMReturnString(res.c_str());
}

const char* BrowserWindow::OnIdentifyLed(XPLMWindowID /*inWindowID*/,
                                         const char* inJSON,
                                         void* inRefcon) {
    auto* self = static_cast<BrowserWindow*>(inRefcon);
    if (!self) {
        return XPLMReturnString("{\"ok\":false}");
    }
    const std::string res = self->m_bridge.HandleIdentifyLed(inJSON ? inJSON : "{}");
    return XPLMReturnString(res.c_str());
}

const char* BrowserWindow::OnPreviewHardware(XPLMWindowID /*inWindowID*/,
                                             const char* inJSON,
                                             void* inRefcon) {
    auto* self = static_cast<BrowserWindow*>(inRefcon);
    if (!self) {
        return XPLMReturnString("{\"ok\":false}");
    }
    const std::string res = self->m_bridge.HandlePreviewHardware(inJSON ? inJSON : "{}");
    return XPLMReturnString(res.c_str());
}

const char* BrowserWindow::OnCopyFromAircraft(XPLMWindowID /*inWindowID*/,
                                              const char* inJSON,
                                              void* inRefcon) {
    auto* self = static_cast<BrowserWindow*>(inRefcon);
    if (!self) {
        return XPLMReturnString("{\"ok\":false}");
    }
    const std::string res = self->m_bridge.HandleCopyFromAircraft(inJSON ? inJSON : "{}");
    return XPLMReturnString(res.c_str());
}

const char* BrowserWindow::OnSaveConfig(XPLMWindowID /*inWindowID*/,
                                        const char* inJSON,
                                        void* inRefcon) {
    auto* self = static_cast<BrowserWindow*>(inRefcon);
    if (!self) {
        return XPLMReturnString("{\"ok\":false}");
    }
    const std::string res = self->m_bridge.HandleSaveConfig(inJSON ? inJSON : "{}");
    return XPLMReturnString(res.c_str());
}

const char* BrowserWindow::OnDiscardConfig(XPLMWindowID /*inWindowID*/,
                                           const char* /*inJSON*/,
                                           void* inRefcon) {
    auto* self = static_cast<BrowserWindow*>(inRefcon);
    if (!self) {
        return XPLMReturnString("{\"ok\":false}");
    }
    const std::string res = self->m_bridge.HandleDiscardConfig();
    return XPLMReturnString(res.c_str());
}

const char* BrowserWindow::OnGetLegalText(XPLMWindowID /*inWindowID*/,
                                          const char* /*inJSON*/,
                                          void* inRefcon) {
    auto* self = static_cast<BrowserWindow*>(inRefcon);
    if (!self) {
        return XPLMReturnString("{\"ok\":false,\"text\":\"\"}");
    }
    const std::string res = self->m_bridge.HandleGetLegalText();
    return XPLMReturnString(res.c_str());
}

const char* BrowserWindow::OnOpenExternalUrl(XPLMWindowID /*inWindowID*/,
                                             const char* inJSON,
                                             void* /*inRefcon*/) {
    const std::string raw = inJSON ? inJSON : "{}";
    const nlohmann::json req = nlohmann::json::parse(raw.begin(), raw.end(), nullptr, false);
    if (req.is_discarded() || !req.is_object()) {
        return XPLMReturnString("{\"ok\":false,\"error\":\"Invalid request\"}");
    }
    const std::string url = req.value("url", std::string{});
    if (!BrowserBridge::IsAllowedExternalUrl(url)) {
        return XPLMReturnString("{\"ok\":false,\"error\":\"Unsupported URL\"}");
    }
    OpenExternalUrl(url);
    return XPLMReturnString("{\"ok\":true}");
}

} // namespace x52::ui
