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

#pragma once

#include "hardware/IX52Device.h"
#include "ui/BrowserBridge.h"

#include <XPLMDisplay.h>

#include <string>

namespace x52::ui {

/**
 * @brief Manages the X-Plane SDK 4.4.0 (XPLM440) CEF browser configuration window.
 */
class BrowserWindow final {
public:
    BrowserWindow(std::string uiHtmlPath, BrowserBridge& bridge);
    ~BrowserWindow();

    BrowserWindow(const BrowserWindow&) = delete;
    BrowserWindow& operator=(const BrowserWindow&) = delete;

    void Toggle();
    void Show();
    void Hide();
    bool IsVisible() const;
    void Destroy();

    void NotifyButtonEvent(const X52ButtonEvent& event);
    void NotifyStatusChanged();
    void NotifyAircraftChanged();
    void NotifyWindowHidden();

private:
    void EnsureCreated();
    void InjectJsonCall(const char* jsFunctionName, const std::string& jsonPayload);

    static void OnBrowserLoadFinished(XPLMWindowID inWindow,
                                      const char* inURL,
                                      void* inRefcon);
    static void OnBrowserLoadError(XPLMWindowID inWindow,
                                   const char* inURL,
                                   const char* inError,
                                   void* inRefcon);

    static const char* OnGetInitialState(XPLMWindowID inWindowID,
                                         const char* inJSON,
                                         void* inRefcon);
    static const char* OnSearchCommands(XPLMWindowID inWindowID,
                                        const char* inJSON,
                                        void* inRefcon);
    static const char* OnSearchDataRefs(XPLMWindowID inWindowID,
                                        const char* inJSON,
                                        void* inRefcon);
    static const char* OnReadDataRefs(XPLMWindowID inWindowID,
                                      const char* inJSON,
                                      void* inRefcon);
    static const char* OnIdentifyLed(XPLMWindowID inWindowID,
                                     const char* inJSON,
                                     void* inRefcon);
    static const char* OnPreviewHardware(XPLMWindowID inWindowID,
                                         const char* inJSON,
                                         void* inRefcon);
    static const char* OnCopyFromAircraft(XPLMWindowID inWindowID,
                                          const char* inJSON,
                                          void* inRefcon);
    static const char* OnSaveConfig(XPLMWindowID inWindowID,
                                    const char* inJSON,
                                    void* inRefcon);
    static const char* OnDiscardConfig(XPLMWindowID inWindowID,
                                       const char* inJSON,
                                       void* inRefcon);
    static const char* OnGetLegalText(XPLMWindowID inWindowID,
                                      const char* inJSON,
                                      void* inRefcon);
    static const char* OnOpenExternalUrl(XPLMWindowID inWindowID,
                                         const char* inJSON,
                                         void* inRefcon);

    std::string m_uiHtmlPath;
    BrowserBridge& m_bridge;
    XPLMWindowID m_window = nullptr;
    bool m_loaded = false;
    bool m_notifiedVisible = false;
};

} // namespace x52::ui
