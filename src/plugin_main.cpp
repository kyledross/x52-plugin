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

#include "aircraft/AircraftDetector.h"
#include "aircraft/ConfigRepository.h"
#include "catalog/SimulatorCatalog.h"
#include "catalog/WebApiCommandFetcher.h"
#include "engine/LedController.h"
#include "engine/MappingEngine.h"
#include "engine/MfdPresenter.h"
#include "engine/MouseController.h"
#include "hardware/UinputVirtualMouse.h"
#include "hardware/X52Device.h"
#include "ipc/DbusMessageListener.h"
#include "ui/BrowserBridge.h"
#include "ui/BrowserWindow.h"
#include "xplane/XPlaneApiImpl.h"

#include <XPLMMenus.h>
#include <XPLMPlugin.h>
#include <XPLMProcessing.h>
#include <XPLMUtilities.h>

#include <cstring>
#include <ctime>
#include <filesystem>
#include <memory>
#include <string>

namespace {

std::unique_ptr<x52::xp::XPlaneApiImpl> gXPlane;
std::unique_ptr<x52::X52Device> gDevice;
std::unique_ptr<x52::UinputVirtualMouse> gVirtualMouse;
std::unique_ptr<x52::engine::MouseController> gMouseController;
std::unique_ptr<x52::aircraft::ConfigRepository> gRepository;
std::unique_ptr<x52::aircraft::AircraftDetector> gDetector;
std::unique_ptr<x52::engine::MappingEngine> gEngine;
std::unique_ptr<x52::engine::MfdPresenter> gPresenter;
std::unique_ptr<x52::engine::LedController> gLedController;
std::unique_ptr<x52::catalog::SimulatorCatalog> gCatalog;
std::unique_ptr<x52::catalog::WebApiCommandFetcher> gCommandFetcher;
std::unique_ptr<x52::ipc::DbusMessageListener> gDbusListener;
std::unique_ptr<x52::ui::BrowserBridge> gBridge;
std::unique_ptr<x52::ui::BrowserWindow> gBrowserWindow;

x52::aircraft::GlobalSettings gGlobalSettings;

XPLMCommandRef gToggleConfigCmd = nullptr;
XPLMFlightLoopID gFlightLoopId = nullptr;

bool gPrevConnected = false;
std::string gPrevDeviceError;
bool gPrevMouseAvailable = false;
std::string gPrevMouseError;
int gPrevMode = 1;
bool gPrevShifted = false;
bool gPrevButtonInfo = false;
bool gPrevUiVisible = false;
int gLastAircraftPollFrame = -100;

std::filesystem::path ResolvePluginRoot() {
    char pluginFilePath[1024] = {};
    XPLMGetPluginInfo(XPLMGetMyID(), nullptr, pluginFilePath, nullptr, nullptr);
    // Plugin binary resides in <plugin_root>/lin_x64/x52-plugin.xpl
    return std::filesystem::path(pluginFilePath).parent_path().parent_path();
}

void LoadSimulatorCatalog() {
    if (!gCatalog || !gXPlane) {
        return;
    }
    const std::filesystem::path xpRoot(gXPlane->GetSystemPath());
    const std::filesystem::path pluginsDir = xpRoot / "Resources" / "plugins";
    gCatalog->LoadCommandsFile(pluginsDir / "Commands.txt");
    gCatalog->LoadDataRefsFile(pluginsDir / "DataRefs.txt");
    gCatalog->MergeLiveDataRefs(gXPlane->EnumerateLiveDataRefs());
    gXPlane->LogInfo("Catalog indexed " + std::to_string(gCatalog->CommandCount()) +
                     " commands and " + std::to_string(gCatalog->DataRefCount()) + " datarefs");
}

void RefreshMfdDisplay() {
    if (!gDevice || !gEngine || !gPresenter) {
        return;
    }
    const auto& cfg = gEngine->ActiveAircraftConfig();
    const int mode = gDevice->CurrentMode();
    const bool aircraftActive =
        !cfg.aircraftRelativePath.empty() || !cfg.aircraftName.empty();
    gPresenter->UpdateDisplay(
        gDevice->IsPinkyShifted(),
        gEngine->IsButtonInfoEngaged(),
        aircraftActive,
        aircraftActive ? cfg.ModeAction(mode).description : std::string_view{});
}

void ApplyLoadedAircraft(const x52::aircraft::AircraftIdentity& identity) {
    if (!gRepository || !gEngine || !gPresenter || !gXPlane) {
        return;
    }

    if (identity.relativePath.empty()) {
        x52::aircraft::AircraftConfig emptyCfg;
        if (gLedController) {
            gLedController->SetConfig(emptyCfg);
            if (!gBrowserWindow || !gBrowserWindow->IsVisible()) {
                gLedController->Update(0.0f, gDevice ? gDevice->CurrentMode() : 1, true);
            }
        }
        gEngine->SetAircraftConfig(std::move(emptyCfg));
        gPresenter->ClearAction();
        if (gBrowserWindow) {
            gBrowserWindow->NotifyAircraftChanged();
        }
        RefreshMfdDisplay();
        return;
    }

    x52::aircraft::AircraftConfig cfg =
        gRepository->LoadOrCreateAircraft(identity.relativePath, identity.uiName);
    gXPlane->LogInfo("Loaded mappings for aircraft: " + cfg.aircraftName +
                     " (" + std::to_string(cfg.mappings.size()) + " mappings)");
    if (gLedController) {
        gLedController->SetConfig(cfg);
        if (!gBrowserWindow || !gBrowserWindow->IsVisible()) {
            gLedController->Update(0.0f, gDevice ? gDevice->CurrentMode() : 1, true);
        }
    }
    gEngine->SetAircraftConfig(std::move(cfg));
    gPresenter->ShowAction("Ready");
    if (gBrowserWindow) {
        gBrowserWindow->NotifyAircraftChanged();
    }
    RefreshMfdDisplay();
}

void PollAircraftIfNeeded(int counter, bool force) {
    if (!gDetector) {
        return;
    }
    if (!force && (counter - gLastAircraftPollFrame) < 20 && counter >= gLastAircraftPollFrame) {
        return;
    }
    gLastAircraftPollFrame = counter;
    if (const auto changed = gDetector->Poll()) {
        ApplyLoadedAircraft(*changed);
    }
}

int ToggleConfigCommandHandler(XPLMCommandRef /*inCommand*/,
                               XPLMCommandPhase inPhase,
                               void* /*inRefcon*/) {
    if (inPhase == xplm_CommandBegin && gBrowserWindow) {
        gBrowserWindow->Toggle();
    }
    return 0;
}

float FlightLoopCallback(float inElapsedSinceLastCall,
                         float /*inElapsedTimeSinceLastFlightLoop*/,
                         int inCounter,
                         void* /*inRefcon*/) {
    if (!gDevice || !gEngine || !gPresenter || !gXPlane) {
        return -1.0f;
    }

    if (gPrevConnected && gDevice->IsConnected()) {
        gPresenter->Update(inElapsedSinceLastCall);
    }

    PollAircraftIfNeeded(inCounter, false);

    if (gCommandFetcher && gCatalog) {
        if (const auto liveCommands = gCommandFetcher->TakePendingCommands()) {
            const std::size_t added = gCatalog->MergeLiveCommands(*liveCommands);
            if (added > 0) {
                gXPlane->LogInfo("Merged " + std::to_string(added) +
                                 " live commands from X-Plane Web API (total " +
                                 std::to_string(gCatalog->CommandCount()) + " commands)");
            }
        }
    }

    const bool uiVisible = gBrowserWindow && gBrowserWindow->IsVisible();
    if (!gPrevUiVisible && uiVisible && gCommandFetcher) {
        gCommandFetcher->RequestRefresh();
    }
    if (gPrevUiVisible && !uiVisible) {
        // Restore saved MFD/LED state and notify UI if closed via the title-bar button.
        if (gBridge) {
            gBridge->RestoreSavedHardware();
        }
        if (gBrowserWindow) {
            gBrowserWindow->NotifyWindowHidden();
        }
    }
    gPrevUiVisible = uiVisible;
    gEngine->SetUiSuppressed(uiVisible);

    const bool connected = gDevice->IsConnected();
    const std::string deviceError = gDevice->ConnectionError();
    const bool justConnected = connected && !gPrevConnected;
    const bool justDisconnected = !connected && gPrevConnected;

    if (justDisconnected) {
        gEngine->ReleaseAllHeldCommands();
        gPresenter->ReleaseHeldButton();
    }

    bool errorChanged = (deviceError != gPrevDeviceError);
    if (errorChanged) {
        gPrevDeviceError = deviceError;
        if (!deviceError.empty()) {
            gXPlane->LogError(deviceError);
        }
    }

    const bool mouseAvailable = gMouseController && gMouseController->IsAvailable();
    const std::string mouseError = gMouseController ? gMouseController->StatusError() : std::string{};
    bool mouseStatusChanged = (mouseAvailable != gPrevMouseAvailable || mouseError != gPrevMouseError);
    if (mouseStatusChanged) {
        gPrevMouseAvailable = mouseAvailable;
        if (mouseError != gPrevMouseError) {
            gPrevMouseError = mouseError;
            if (!mouseError.empty()) {
                gXPlane->LogError(mouseError);
            }
        }
    }

    const int mode = gDevice->CurrentMode();
    const bool shifted = gDevice->IsPinkyShifted();
    bool stateChanged = (connected != gPrevConnected ||
                         mode != gPrevMode ||
                         shifted != gPrevShifted ||
                         errorChanged ||
                         mouseStatusChanged);

    if (connected && gLedController) {
        if (uiVisible) {
            gLedController->UpdateIdentify(inElapsedSinceLastCall);
        } else {
            gLedController->Update(inElapsedSinceLastCall, mode, justConnected);
        }
    }

    if (connected) {
        gPresenter->SyncClockAndDate(gGlobalSettings, *gXPlane, std::time(nullptr), justConnected);
        if (gDevice->HasInputState() &&
            !gEngine->ActiveAircraftConfig().aircraftRelativePath.empty()) {
            gEngine->SyncMode(mode);
        }
    }

    const auto events = gDevice->DrainEvents();
    bool needMfdRefresh = justConnected;

    if (gDbusListener) {
        const auto externalMessages = gDbusListener->DrainMessages();
        if (connected && !uiVisible && !externalMessages.empty()) {
            gPresenter->ShowIfr1Message(externalMessages.back());
        }
    }

    const bool mouseEmulationEnabled = gMouseController && gMouseController->IsEnabled();
    const bool scrollClickRightClick =
        gMouseController && gMouseController->IsScrollClickRightClickEnabled();
    for (const auto& ev : events) {
        const bool isEmulatedMouseControl =
            mouseEmulationEnabled &&
            (ev.button == static_cast<int>(x52::X52Button::MouseClick) ||
             ev.button == static_cast<int>(x52::X52Button::ScrollDn) ||
             ev.button == static_cast<int>(x52::X52Button::ScrollUp) ||
             (scrollClickRightClick && ev.button == static_cast<int>(x52::X52Button::ScrollPress)));
        if (uiVisible && gBrowserWindow && !isEmulatedMouseControl) {
            gBrowserWindow->NotifyButtonEvent(ev);
        }

        const auto action = gEngine->HandleButtonEvent(ev);
        if (action.buttonInfoStateChanged) {
            stateChanged = true;
            needMfdRefresh = true;
        }
        if (ev.pressed && !action.mfdDescription.empty()) {
            gPresenter->ShowAction(action.mfdDescription, ev.button);
        } else if (!ev.pressed) {
            gPresenter->NotifyButtonReleased(ev.button);
        }
    }

    const bool buttonInfoEngaged = gEngine->IsButtonInfoEngaged();
    if (buttonInfoEngaged != gPrevButtonInfo) {
        stateChanged = true;
        needMfdRefresh = true;
    }

    if (stateChanged) {
        gPrevConnected = connected;
        gPrevMode = mode;
        gPrevShifted = shifted;
        gPrevButtonInfo = buttonInfoEngaged;
        needMfdRefresh = true;

        if (gBrowserWindow) {
            gBrowserWindow->NotifyStatusChanged();
        }
    }

    if (needMfdRefresh) {
        RefreshMfdDisplay();
    }

    return -1.0f;
}

void ShutdownHardware() {
    if (gMouseController) {
        gMouseController->Stop();
    }
    if (gLedController) {
        gLedController->ClearIdentifyLed();
    }
    if (gPresenter) {
        gPresenter->ApplyShutdownState();
    }
    if (gDevice) {
        gDevice->Stop();
    }
    gPrevConnected = false;
    gPrevDeviceError.clear();
    gPrevMouseAvailable = false;
    gPrevMouseError.clear();
    gPrevUiVisible = false;
}

} // namespace

PLUGIN_API int XPluginStart(char* outName, char* outSig, char* outDesc) {
    std::strcpy(outName, "X52 Pro Config");
    std::strcpy(outSig, "com.kyleross.x52plugin");
    std::strcpy(outDesc, "Logitech G Saitek X52 Pro HOTAS integration for X-Plane 12.");

    XPLMEnableFeature("XPLM_USE_NATIVE_PATHS", 1);

    const std::filesystem::path pluginRoot = ResolvePluginRoot();

    gXPlane = std::make_unique<x52::xp::XPlaneApiImpl>();
    gDevice = std::make_unique<x52::X52Device>();
    gVirtualMouse = std::make_unique<x52::UinputVirtualMouse>();
    gMouseController = std::make_unique<x52::engine::MouseController>(*gDevice, *gVirtualMouse);
    gRepository = std::make_unique<x52::aircraft::ConfigRepository>(pluginRoot, gXPlane.get());
    gDetector = std::make_unique<x52::aircraft::AircraftDetector>(*gXPlane);
    gEngine = std::make_unique<x52::engine::MappingEngine>(*gXPlane);
    gPresenter = std::make_unique<x52::engine::MfdPresenter>(*gDevice);
    gLedController = std::make_unique<x52::engine::LedController>(*gDevice, *gXPlane);
    gCatalog = std::make_unique<x52::catalog::SimulatorCatalog>();
    gCommandFetcher = std::make_unique<x52::catalog::WebApiCommandFetcher>();
    gDbusListener = std::make_unique<x52::ipc::DbusMessageListener>();

    gGlobalSettings = gRepository->LoadGlobalSettings();
    gEngine->SetGlobalSettings(gGlobalSettings);
    gMouseController->SetSettings(gGlobalSettings.mouse);
    LoadSimulatorCatalog();

    gBridge = std::make_unique<x52::ui::BrowserBridge>(
        *gDevice, *gRepository, *gEngine, *gPresenter, *gLedController, *gCatalog, *gXPlane,
        gGlobalSettings, gMouseController.get());
    gBrowserWindow = std::make_unique<x52::ui::BrowserWindow>(
        (pluginRoot / "ui" / "index.html").string(), *gBridge);

    gToggleConfigCmd = XPLMCreateCommand("com/kyleross/x52plugin/toggle_config",
                                         "Toggle X52 Pro Config window");
    if (gToggleConfigCmd) {
        XPLMRegisterCommandHandler(gToggleConfigCmd, ToggleConfigCommandHandler, 1, nullptr);
        const XPLMMenuID rootMenu = XPLMFindPluginsMenu();
        if (rootMenu) {
            XPLMAppendMenuItemWithCommand(rootMenu, "X52 Pro Config", gToggleConfigCmd);
        }
    }

    XPLMCreateFlightLoop_t flParams{};
    flParams.structSize = sizeof(XPLMCreateFlightLoop_t);
    flParams.phase = xplm_FlightLoop_Phase_BeforeFlightModel;
    flParams.callbackFunc = FlightLoopCallback;
    flParams.refcon = nullptr;
    gFlightLoopId = XPLMCreateFlightLoop(&flParams);

    return 1;
}

PLUGIN_API void XPluginStop(void) {
    if (gFlightLoopId) {
        XPLMDestroyFlightLoop(gFlightLoopId);
        gFlightLoopId = nullptr;
    }
    if (gEngine) {
        gEngine->ReleaseAllHeldCommands();
    }
    if (gBrowserWindow) {
        gBrowserWindow->Destroy();
        gBrowserWindow.reset();
    }
    if (gToggleConfigCmd) {
        XPLMUnregisterCommandHandler(gToggleConfigCmd, ToggleConfigCommandHandler, 1, nullptr);
        gToggleConfigCmd = nullptr;
    }
    ShutdownHardware();
    if (gCommandFetcher) {
        gCommandFetcher->Stop();
        gCommandFetcher.reset();
    }
    if (gDbusListener) {
        gDbusListener->Stop();
        gDbusListener.reset();
    }
    gMouseController.reset();
    gVirtualMouse.reset();
    gDevice.reset();
    gBridge.reset();
    gCatalog.reset();
    gLedController.reset();
    gPresenter.reset();
    gEngine.reset();
    gDetector.reset();
    gRepository.reset();
    gXPlane.reset();
}

PLUGIN_API int XPluginEnable(void) {
    if (gDevice) {
        gDevice->Start();
    }
    if (gMouseController) {
        gMouseController->Start();
    }
    if (gCommandFetcher) {
        gCommandFetcher->Start();
        gCommandFetcher->RequestRefresh();
    }
    if (gDbusListener) {
        gDbusListener->Start();
    }
    if (gDetector) {
        gDetector->Reset();
        PollAircraftIfNeeded(0, true);
    }
    if (gFlightLoopId) {
        XPLMScheduleFlightLoop(gFlightLoopId, -1.0f, 1);
    }
    return 1;
}

PLUGIN_API void XPluginDisable(void) {
    if (gFlightLoopId) {
        XPLMScheduleFlightLoop(gFlightLoopId, 0.0f, 0);
    }
    if (gCommandFetcher) {
        gCommandFetcher->Stop();
    }
    if (gDbusListener) {
        gDbusListener->Stop();
    }
    if (gEngine) {
        gEngine->ReleaseAllHeldCommands();
    }
    if (gBrowserWindow) {
        gBrowserWindow->Hide();
    }
    ShutdownHardware();
}

PLUGIN_API void XPluginReceiveMessage(XPLMPluginID /*inFromWho*/,
                                      int inMessage,
                                      void* inParam) {
    if (inMessage == XPLM_MSG_PLANE_LOADED && inParam == nullptr) {
        if (gCatalog && gXPlane) {
            gCatalog->MergeLiveDataRefs(gXPlane->EnumerateLiveDataRefs());
        }
        if (gCommandFetcher) {
            gCommandFetcher->RequestRefresh();
        }
        if (gDetector) {
            gDetector->Reset();
            PollAircraftIfNeeded(0, true);
        }
    } else if (inMessage == XPLM_MSG_PLANE_UNLOADED && inParam == nullptr) {
        if (gEngine) {
            gEngine->ReleaseAllHeldCommands();
        }
        if (gPresenter) {
            gPresenter->ReleaseHeldButton();
        }
    } else if (inMessage == XPLM_MSG_DATAREFS_ADDED) {
        if (gCatalog && gXPlane) {
            gCatalog->MergeLiveDataRefs(gXPlane->EnumerateLiveDataRefs());
        }
        if (gCommandFetcher) {
            gCommandFetcher->RequestRefresh();
        }
        if (gEngine) {
            gEngine->NotifyDataRefsAdded();
        }
        if (gLedController) {
            gLedController->NotifyDataRefsAdded();
        }
    }
}
