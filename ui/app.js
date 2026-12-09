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

(function () {
  "use strict";

  const FALLBACK_BUTTONS = [
    { id: 0, name: "Trigger Stage 1", modifier: false },
    { id: 1, name: "Fire", modifier: false, led: "fire" },
    { id: 2, name: "Button A", modifier: false, led: "fire_a" },
    { id: 3, name: "Button B", modifier: false, led: "fire_b" },
    { id: 4, name: "Button C", modifier: false },
    { id: 6, name: "Button D", modifier: false, led: "fire_d" },
    { id: 7, name: "Button E", modifier: false, led: "fire_e" },
    { id: 8, name: "Toggle T1 (Up)", modifier: false, led: "t1_t2" },
    { id: 9, name: "Toggle T2 (Down)", modifier: false, led: "t1_t2" },
    { id: 10, name: "Toggle T3 (Up)", modifier: false, led: "t3_t4" },
    { id: 11, name: "Toggle T4 (Down)", modifier: false, led: "t3_t4" },
    { id: 12, name: "Toggle T5 (Up)", modifier: false, led: "t5_t6" },
    { id: 13, name: "Toggle T6 (Down)", modifier: false, led: "t5_t6" },
    { id: 14, name: "Trigger Stage 2", modifier: false },
    { id: 19, name: "POV 2 North", modifier: false, led: "pov_2" },
    { id: 20, name: "POV 2 East", modifier: false, led: "pov_2" },
    { id: 21, name: "POV 2 South", modifier: false, led: "pov_2" },
    { id: 22, name: "POV 2 West", modifier: false, led: "pov_2" },
    { id: 30, name: "Button Info (i)", modifier: true, led: "button_info" },
  ];

  const FALLBACK_LEDS = [
    { key: "fire", label: "Fire (Cover)", singleColor: true },
    { key: "fire_a", label: "Fire A", singleColor: false },
    { key: "fire_b", label: "Fire B", singleColor: false },
    { key: "pov_2", label: "POV 2", singleColor: false },
    { key: "fire_d", label: "Fire D", singleColor: false },
    { key: "fire_e", label: "Fire E", singleColor: false },
    { key: "button_info", label: "Button Info (i)", singleColor: false },
    { key: "throttle", label: "Throttle", singleColor: true },
    { key: "t1_t2", label: "T1 / T2", singleColor: false },
    { key: "t3_t4", label: "T3 / T4", singleColor: false },
    { key: "t5_t6", label: "T5 / T6", singleColor: false },
  ];

  const BEHAVIORS = [
    { value: "command_once", label: "command_once" },
    { value: "command_hold", label: "command_hold" },
    { value: "set_dataref", label: "set_dataref" },
    { value: "adjust_dataref", label: "adjust_dataref" },
    { value: "adjust_dataref_with_wrap", label: "adjust_dataref_with_wrap" },
  ];

  const RULE_OPS = ["==", "!=", ">", ">=", "<", "<="];
  const DONATE_URL = "https://buymeacoffee.com/kyledross";
  const MOUSE_CLICK_BUTTON_ID = 15;
  const SCROLL_DN_BUTTON_ID = 16;
  const SCROLL_UP_BUTTON_ID = 17;
  const SCROLL_PRESS_BUTTON_ID = 18;

  let buttonsMeta = FALLBACK_BUTTONS;
  let ledsMeta = FALLBACK_LEDS;
  let savedAircraft = [];
  let draftConfig = {
    schema_version: 1,
    aircraft_relative_path: "",
    aircraft_name: "",
    mfd: { brightness: 100 },
    leds: {
      brightness: 100,
      modes: {
        "1": { states: {}, rules: {} },
        "2": { states: {}, rules: {} },
        "3": { states: {}, rules: {} },
      },
    },
    modes: {
      "1": { description: "", enter_command: "", leave_command: "" },
      "2": { description: "", enter_command: "", leave_command: "" },
      "3": { description: "", enter_command: "", leave_command: "" },
    },
    mappings: [],
  };
  let draftGlobal = {
    schema_version: 1,
    button_info: { enabled: true, latched: false },
    clock: {
      source: "system",
      clock1_24h: true,
      clock2_mode: "fixed",
      clock2_offset_minutes: 0,
      clock2_24h: true,
      clock3_mode: "fixed",
      clock3_offset_minutes: 0,
      clock3_24h: true,
      date_format: "MMDDYY",
    },
    mouse: {
      enabled: true,
      speed: 20,
      deadzone: 1,
      rotation_degrees: 0,
      invert_x: false,
      invert_y: false,
      invert_scroll: false,
      scroll_click_right_click: true,
    },
  };
  let mouseStatus = { available: false, error: "" };
  let isAircraftDirty = false;
  let isGlobalDirty = false;
  let initialStateLoaded = false;
  let initialStateInFlight = false;
  let isWindowVisible = true;
  let highlightedIndex = -1;
  let currentMode = 1;
  let isControllerConnected = false;
  let activeTab = "buttons";
  const expandedLeds = new Set();
  let activeIdentifyLed = null;
  let liveValues = {};
  let livePollTimer = null;
  let livePollInFlight = false;
  let previewTimer = null;
  let acTimer = null;
  let acActiveInput = null;
  let acActiveIndex = -1;
  let acPointerInPopup = false;
  let acItems = [];
  let acOnPick = null;
  let legalTextLoaded = false;
  let legalTextLoading = false;
  let confirmModalResolve = null;
  let moveModeModalResolve = null;

  function isConfirmDialogOpen() {
    return confirmModalResolve !== null;
  }

  function closeConfirmDialog(result) {
    const modal = document.getElementById("confirm-modal");
    if (modal) {
      modal.classList.add("hidden");
    }
    const resolver = confirmModalResolve;
    confirmModalResolve = null;
    if (resolver) {
      resolver(Boolean(result));
    }
  }

  function showConfirmDialog({ title, message }) {
    if (confirmModalResolve) {
      closeConfirmDialog(false);
    }
    const modal = document.getElementById("confirm-modal");
    const titleEl = document.getElementById("confirm-modal-title");
    const msgEl = document.getElementById("confirm-modal-message");
    const noBtn = document.getElementById("confirm-modal-no");
    if (!modal || !titleEl || !msgEl) {
      return Promise.resolve(false);
    }
    titleEl.textContent = title || "Confirm";
    msgEl.textContent = message || "";
    modal.classList.remove("hidden");
    if (noBtn) {
      setTimeout(() => noBtn.focus(), 0);
    }
    return new Promise((resolve) => {
      confirmModalResolve = resolve;
    });
  }

  function isMoveModeDialogOpen() {
    return moveModeModalResolve !== null;
  }

  function closeMoveModeDialog(targetMode) {
    const modal = document.getElementById("move-mode-modal");
    if (modal) {
      modal.classList.add("hidden");
    }
    const resolver = moveModeModalResolve;
    moveModeModalResolve = null;
    if (resolver) {
      resolver(typeof targetMode === "number" ? targetMode : null);
    }
  }

  function showMoveModeDialog(row) {
    if (moveModeModalResolve) {
      closeMoveModeDialog(null);
    }
    const modal = document.getElementById("move-mode-modal");
    const msgEl = document.getElementById("move-mode-modal-message");
    const opt1Btn = document.getElementById("move-mode-modal-opt1");
    const opt2Btn = document.getElementById("move-mode-modal-opt2");
    const cancelBtn = document.getElementById("move-mode-modal-cancel");
    if (!modal || !msgEl || !opt1Btn || !opt2Btn) {
      return Promise.resolve(null);
    }

    const sourceMode = Number(row.mode) || currentMode || 1;
    const otherModes = [1, 2, 3].filter((m) => m !== sourceMode);
    const btnMeta = buttonsMeta.find((b) => b.id === row.button);
    const btnLabel = btnMeta ? (btnMeta.id + ": " + btnMeta.name) : ("Button " + row.button);
    const shiftLabel = row.shifted ? " (Shifted)" : "";

    msgEl.textContent =
      "You are moving the button mapping for " + btnLabel + shiftLabel +
      " from Mode " + sourceMode + " to another mode on the joystick. Choose a destination mode:";

    opt1Btn.textContent = "Mode " + otherModes[0];
    opt1Btn.dataset.targetMode = String(otherModes[0]);
    opt2Btn.textContent = "Mode " + otherModes[1];
    opt2Btn.dataset.targetMode = String(otherModes[1]);

    modal.classList.remove("hidden");
    if (cancelBtn) {
      setTimeout(() => cancelBtn.focus(), 0);
    }
    return new Promise((resolve) => {
      moveModeModalResolve = resolve;
    });
  }

  const hasBridge = () => Boolean(window.xplane && typeof window.xplane.getInitialState === "function");

  function setStatusText(text, isError) {
    const el = document.getElementById("bridge-status");
    if (el) {
      el.textContent = text;
      el.classList.toggle("status-error", Boolean(isError));
    }
  }

  function setValidationBanner(message) {
    const el = document.getElementById("validation-banner");
    if (!el) {
      return;
    }
    const text = message || "";
    el.textContent = text;
    el.classList.toggle("hidden", text === "");
  }

  function updateOfflineModeControl() {
    const badge = document.getElementById("mode-badge");
    const select = document.getElementById("offline-mode-select");
    if (badge) {
      badge.classList.toggle("hidden", !isControllerConnected);
      badge.textContent = "Mode " + currentMode;
    }
    if (select) {
      select.classList.toggle("hidden", isControllerConnected);
      select.value = String(currentMode);
    }
  }

  function onModeChanged() {
    hideAutocomplete();
    renderMappingsTable();
    renderModes();
    renderLeds();
    if (activeTab === "leds") {
      pollLiveDataRefs();
      scheduleHardwarePreview();
      if (activeIdentifyLed) {
        setActiveIdentifyLed(activeIdentifyLed, true);
      }
    }
  }

  function markDirty(dirty, scope) {
    if (!dirty) {
      isAircraftDirty = false;
      isGlobalDirty = false;
    } else if (scope === "global") {
      isGlobalDirty = true;
    } else {
      isAircraftDirty = true;
    }
    const anyDirty = isAircraftDirty || isGlobalDirty;
    const canSave = anyDirty && (!hasBridge() || initialStateLoaded);
    document.getElementById("btn-save").disabled = !canSave;
    document.getElementById("btn-discard").disabled = !anyDirty;
    document.getElementById("dirty-badge").classList.toggle("hidden", !anyDirty);
    setValidationBanner("");
  }

  function isCommandBehavior(type) {
    return type === "command_once" || type === "command_hold";
  }

  function isAdjustBehavior(type) {
    return type === "adjust_dataref" || type === "adjust_dataref_with_wrap";
  }

  function applyStatus(status) {
    if (!status) {
      return;
    }
    const connBadge = document.getElementById("connection-badge");
    const modeBadge = document.getElementById("mode-badge");
    const shiftBadge = document.getElementById("shift-badge");
    const acfBadge = document.getElementById("aircraft-name");

    if (acfBadge && typeof status.aircraftName === "string") {
      acfBadge.textContent = "Aircraft: " + (status.aircraftName || "None");
      acfBadge.title = status.aircraftRelativePath || "";
    }
    if (connBadge && typeof status.connected === "boolean") {
      isControllerConnected = status.connected;
      updateOfflineModeControl();
      if (status.connected) {
        connBadge.textContent = "Controller: Connected";
        connBadge.className = "badge connected";
        connBadge.title = "";
      } else if (typeof status.connectionError === "string" && status.connectionError) {
        connBadge.textContent = "Controller: Permission Error";
        connBadge.className = "badge disconnected";
        connBadge.title = status.connectionError;
      } else {
        connBadge.textContent = "Controller: Disconnected";
        connBadge.className = "badge disconnected";
        connBadge.title = "";
      }
    }
    if (modeBadge && typeof status.mode === "number" && (isControllerConnected || status.type === "button")) {
      const modeChanged = status.mode !== currentMode;
      currentMode = status.mode;
      modeBadge.textContent = "Mode " + currentMode;
      updateOfflineModeControl();
      if (modeChanged) {
        onModeChanged();
      } else if (activeTab === "leds") {
        refreshLiveLedIndicators();
      }
    }
    if (shiftBadge && typeof status.shifted === "boolean") {
      shiftBadge.textContent = status.shifted ? "Shift: On" : "Shift: Off";
      shiftBadge.className = status.shifted ? "pill" : "pill muted";
    }
    if (status.mouseStatus && typeof status.mouseStatus === "object") {
      mouseStatus = {
        available: Boolean(status.mouseStatus.available),
        error: typeof status.mouseStatus.error === "string" ? status.mouseStatus.error : "",
      };
      renderMouseStatus();
    }
  }

  function ensureMouseObject() {
    if (!draftGlobal.mouse || typeof draftGlobal.mouse !== "object") {
      draftGlobal.mouse = {
        enabled: true,
        speed: 20,
        deadzone: 1,
        rotation_degrees: 0,
        invert_x: false,
        invert_y: false,
        invert_scroll: false,
        scroll_click_right_click: true,
      };
    }
    return draftGlobal.mouse;
  }

  function isReservedByMouse(btnId) {
    const mouseCfg = ensureMouseObject();
    const mouseEmulationEnabled = mouseCfg.enabled !== false;
    if (!mouseEmulationEnabled) {
      return false;
    }
    if (btnId === MOUSE_CLICK_BUTTON_ID || btnId === SCROLL_DN_BUTTON_ID || btnId === SCROLL_UP_BUTTON_ID) {
      return true;
    }
    const scrollRightClickEnabled = mouseCfg.scroll_click_right_click !== false;
    return scrollRightClickEnabled && btnId === SCROLL_PRESS_BUTTON_ID;
  }

  function isMappableButton(btn) {
    return Boolean(btn) && !btn.modifier && !btn.firmwareReserved && !isReservedByMouse(btn.id);
  }

  function renderMouseStatus() {
    const errBanner = document.getElementById("mouse-error-banner");
    const statusHint = document.getElementById("mouse-status-hint");
    const enabled = ensureMouseObject().enabled !== false;

    if (errBanner) {
      const showErr = enabled && Boolean(mouseStatus.error);
      errBanner.textContent = showErr ? mouseStatus.error : "";
      errBanner.classList.toggle("hidden", !showErr);
    }
    if (statusHint) {
      if (!enabled) {
        statusHint.textContent = "Virtual mouse status: Disabled";
      } else if (!hasBridge()) {
        statusHint.textContent = "Virtual mouse status: Standalone preview mode";
      } else if (mouseStatus.available) {
        statusHint.textContent = "Virtual mouse status: Active (/dev/uinput)";
      } else if (mouseStatus.error) {
        statusHint.textContent = "Virtual mouse status: Unavailable (see error above)";
      } else {
        statusHint.textContent = "Virtual mouse status: Ready";
      }
    }
  }

  function populateOffsetSelect(selectEl) {
    selectEl.innerHTML = "";
    const simLocalOpt = document.createElement("option");
    simLocalOpt.value = "simulator_local";
    simLocalOpt.textContent = "Local Time (Simulator)";
    selectEl.appendChild(simLocalOpt);

    for (let min = -720; min <= 840; min += 30) {
      const sign = min >= 0 ? "+" : "-";
      const absMin = Math.abs(min);
      const hh = String(Math.floor(absMin / 60)).padStart(2, "0");
      const mm = String(absMin % 60).padStart(2, "0");
      const opt = document.createElement("option");
      opt.value = String(min);
      opt.textContent = min === 0 ? "GMT 0:00 (Zulu)" : "GMT " + sign + hh + ":" + mm;
      selectEl.appendChild(opt);
    }
  }

  function renderCopyFromOptions() {
    const select = document.getElementById("copy-source");
    const copyBtn = document.getElementById("btn-copy-from");
    const prevValue = select.value;
    select.innerHTML = "";

    const others = savedAircraft.filter(
      (a) => a.aircraftRelativePath && a.aircraftRelativePath !== draftConfig.aircraft_relative_path
    );
    if (others.length === 0) {
      const opt = document.createElement("option");
      opt.value = "";
      opt.textContent = "No other saved aircraft";
      select.appendChild(opt);
      select.disabled = true;
      copyBtn.disabled = true;
      return;
    }

    select.disabled = false;
    copyBtn.disabled = false;
    others.forEach((a) => {
      const opt = document.createElement("option");
      opt.value = a.aircraftRelativePath;
      opt.textContent = a.aircraftName + " (" + a.filename + ")";
      opt.title = a.aircraftRelativePath;
      select.appendChild(opt);
    });
    if (prevValue && others.some((a) => a.aircraftRelativePath === prevValue)) {
      select.value = prevValue;
    }
  }

  function renderMfdAndGlobal() {
    const mfdBri = (draftConfig.mfd && typeof draftConfig.mfd.brightness === "number")
      ? draftConfig.mfd.brightness : 100;
    document.getElementById("mfd-brightness").value = String(mfdBri);
    document.getElementById("mfd-brightness-val").textContent = String(mfdBri);

    const buttonInfo = draftGlobal.button_info || {};
    document.getElementById("button-info-enabled").checked = buttonInfo.enabled !== false;
    document.getElementById("button-info-latched").checked = Boolean(buttonInfo.latched);

    const clk = draftGlobal.clock || {};
    document.getElementById("clock-source").value = clk.source || "system";
    document.getElementById("date-format").value = clk.date_format || "MMDDYY";
    document.getElementById("clock1-24h").checked = clk.clock1_24h !== false;
    document.getElementById("clock2-offset").value =
      clk.clock2_mode === "simulator_local"
        ? "simulator_local"
        : String(clk.clock2_offset_minutes || 0);
    document.getElementById("clock2-24h").checked = clk.clock2_24h !== false;
    document.getElementById("clock3-offset").value =
      clk.clock3_mode === "simulator_local"
        ? "simulator_local"
        : String(clk.clock3_offset_minutes || 0);
    document.getElementById("clock3-24h").checked = clk.clock3_24h !== false;

    const mouse = ensureMouseObject();
    const mouseEnabled = mouse.enabled !== false;
    const speed = typeof mouse.speed === "number" ? mouse.speed : 20;
    const deadzone = typeof mouse.deadzone === "number" ? mouse.deadzone : 1;
    const rotation = [0, 90, 180, 270].includes(Number(mouse.rotation_degrees))
      ? Number(mouse.rotation_degrees) : 0;

    document.getElementById("mouse-enabled").checked = mouseEnabled;
    document.getElementById("mouse-speed").value = String(speed);
    document.getElementById("mouse-speed-val").textContent = String(speed);
    document.getElementById("mouse-deadzone").value = String(deadzone);
    document.getElementById("mouse-deadzone-val").textContent = String(deadzone);
    document.getElementById("mouse-rotation").value = String(rotation);
    document.getElementById("mouse-invert-x").checked = Boolean(mouse.invert_x);
    document.getElementById("mouse-invert-y").checked = Boolean(mouse.invert_y);
    document.getElementById("mouse-invert-scroll").checked = Boolean(mouse.invert_scroll);
    document.getElementById("mouse-scroll-right-click").checked = mouse.scroll_click_right_click !== false;

    document.getElementById("mouse-speed").disabled = !mouseEnabled;
    document.getElementById("mouse-deadzone").disabled = !mouseEnabled;
    document.getElementById("mouse-rotation").disabled = !mouseEnabled;
    document.getElementById("mouse-invert-x").disabled = !mouseEnabled;
    document.getElementById("mouse-invert-y").disabled = !mouseEnabled;
    document.getElementById("mouse-invert-scroll").disabled = !mouseEnabled;
    document.getElementById("mouse-scroll-right-click").disabled = !mouseEnabled;
    renderMouseStatus();
  }

  function ensureLedsObject() {
    if (!draftConfig.leds || typeof draftConfig.leds !== "object") {
      draftConfig.leds = { brightness: 100, modes: {} };
    }
    if (!draftConfig.leds.modes || typeof draftConfig.leds.modes !== "object") {
      const legacyStates = (draftConfig.leds.states && typeof draftConfig.leds.states === "object")
        ? draftConfig.leds.states : {};
      const legacyRules = (draftConfig.leds.rules && typeof draftConfig.leds.rules === "object")
        ? draftConfig.leds.rules : {};
      draftConfig.leds.modes = {
        "1": { states: { ...legacyStates }, state_blinks: {}, rules: {} },
        "2": { states: { ...legacyStates }, state_blinks: {}, rules: {} },
        "3": { states: { ...legacyStates }, state_blinks: {}, rules: {} },
      };
      Object.keys(legacyRules).forEach((ledKey) => {
        const list = Array.isArray(legacyRules[ledKey]) ? legacyRules[ledKey] : [];
        list.forEach((r) => {
          if (!r || typeof r !== "object") return;
          const m = (r.mode === 1 || r.mode === 2 || r.mode === 3) ? String(r.mode) : "1";
          if (!Array.isArray(draftConfig.leds.modes[m].rules[ledKey])) {
            draftConfig.leds.modes[m].rules[ledKey] = [];
          }
          const { mode: _ignored, ...rest } = r;
          draftConfig.leds.modes[m].rules[ledKey].push(rest);
        });
      });
      delete draftConfig.leds.states;
      delete draftConfig.leds.rules;
    }
    ["1", "2", "3"].forEach((m) => {
      if (!draftConfig.leds.modes[m] || typeof draftConfig.leds.modes[m] !== "object") {
        draftConfig.leds.modes[m] = { states: {}, state_blinks: {}, rules: {} };
      }
      if (!draftConfig.leds.modes[m].states || typeof draftConfig.leds.modes[m].states !== "object") {
        draftConfig.leds.modes[m].states = {};
      }
      if (!draftConfig.leds.modes[m].state_blinks || typeof draftConfig.leds.modes[m].state_blinks !== "object") {
        draftConfig.leds.modes[m].state_blinks = {};
      }
      if (!draftConfig.leds.modes[m].rules || typeof draftConfig.leds.modes[m].rules !== "object") {
        draftConfig.leds.modes[m].rules = {};
      }
    });
    return draftConfig.leds;
  }

  function getModeLeds(mode) {
    const ledsObj = ensureLedsObject();
    const key = String(mode === 1 || mode === 2 || mode === 3 ? mode : (currentMode || 1));
    return ledsObj.modes[key];
  }

  function ensureModesObject() {
    if (!draftConfig.modes || typeof draftConfig.modes !== "object") {
      draftConfig.modes = {};
    }
    ["1", "2", "3"].forEach((m) => {
      if (!draftConfig.modes[m] || typeof draftConfig.modes[m] !== "object") {
        draftConfig.modes[m] = { description: "", enter_command: "", leave_command: "" };
      }
      if (typeof draftConfig.modes[m].description !== "string") {
        draftConfig.modes[m].description = "";
      }
      if (typeof draftConfig.modes[m].enter_command !== "string") {
        draftConfig.modes[m].enter_command = "";
      }
      if (typeof draftConfig.modes[m].leave_command !== "string") {
        draftConfig.modes[m].leave_command = "";
      }
    });
    return draftConfig.modes;
  }

  function getModeActions(mode) {
    const modesObj = ensureModesObject();
    const key = String(mode === 1 || mode === 2 || mode === 3 ? mode : (currentMode || 1));
    return modesObj[key];
  }

  function renderModes() {
    const heading = document.getElementById("modes-mode-heading");
    if (heading) {
      heading.textContent = "Mode Settings — Mode " + currentMode;
    }
    const modeActions = getModeActions(currentMode);
    const descEl = document.getElementById("mode-description");
    if (descEl) {
      descEl.value = modeActions.description || "";
    }
    const enterEl = document.getElementById("mode-enter-command");
    if (enterEl) {
      enterEl.value = modeActions.enter_command || "";
    }
    const leaveEl = document.getElementById("mode-leave-command");
    if (leaveEl) {
      leaveEl.value = modeActions.leave_command || "";
    }
  }

  function ledColorOptions(singleColor) {
    return singleColor
      ? [["off", "Off"], ["on", "On"]]
      : [["off", "Off"], ["red", "Red"], ["amber", "Amber"], ["green", "Green"]];
  }

  function formatLiveValue(rawPath) {
    const key = (rawPath || "").trim();
    if (!key) {
      return { text: "—", cls: "live-val" };
    }
    const entry = liveValues[key];
    if (!entry) {
      return { text: "—", cls: "live-val" };
    }
    if (!entry.found) {
      return { text: "Not found", cls: "live-val missing" };
    }
    if (entry.unsupported) {
      return { text: "Non-numeric", cls: "live-val missing" };
    }
    const num = Number(entry.value);
    if (!Number.isFinite(num)) {
      return { text: "—", cls: "live-val" };
    }
    const formatted = entry.isInteger ? String(Math.round(num)) : String(Number(num.toFixed(4)));
    return { text: formatted, cls: "live-val found" };
  }

  function ruleMatchesValue(rule, actual) {
    const target = Number(rule.value);
    if (!Number.isFinite(target)) return false;
    const eps = 1e-5;
    switch (rule.op) {
      case "==": return Math.abs(actual - target) <= eps;
      case "!=": return Math.abs(actual - target) > eps;
      case ">":  return actual > target + eps;
      case ">=": return actual >= target - eps;
      case "<":  return actual < target - eps;
      case "<=": return actual <= target + eps;
      default:   return false;
    }
  }

  function refreshLiveLedIndicators() {
    const modeLeds = getModeLeds(currentMode);
    const states = modeLeds.states;
    const rulesMap = modeLeds.rules;

    document.querySelectorAll(".live-val[data-dataref]").forEach((el) => {
      const path = el.getAttribute("data-dataref") || "";
      const info = formatLiveValue(path);
      el.textContent = info.text;
      el.className = info.cls;
      el.title = info.text;
    });

    ledsMeta.forEach((led) => {
      const defaultColor = states[led.key] || (led.singleColor ? "on" : "green");
      const defaultBlink = Boolean(modeLeds.state_blinks && modeLeds.state_blinks[led.key]) && defaultColor !== "off";
      const rules = Array.isArray(rulesMap[led.key]) ? rulesMap[led.key] : [];
      let effectiveColor = defaultColor;
      let effectiveBlink = defaultBlink;
      let matchedIdx = -1;

      for (let i = 0; i < rules.length; i++) {
        const rule = rules[i];
        const path = (rule.dataref || "").trim();
        if (!path) continue;
        const entry = liveValues[path];
        if (!entry || !entry.found || entry.unsupported || typeof entry.value !== "number") {
          continue;
        }
        if (ruleMatchesValue(rule, entry.value)) {
          effectiveColor = rule.color || (led.singleColor ? "on" : "green");
          effectiveBlink = Boolean(rule.blink) && effectiveColor !== "off";
          matchedIdx = i;
          break;
        }
      }

      const dot = document.querySelector('.led-dot[data-led="' + led.key + '"]');
      if (dot) {
        dot.className = "led-dot " + effectiveColor + (effectiveBlink ? " blinking" : "");
      }

      document.querySelectorAll('.rule-row[data-led="' + led.key + '"]').forEach((tr) => {
        const idx = Number(tr.getAttribute("data-rule-idx"));
        tr.classList.toggle("matched", idx === matchedIdx);
      });
    });
  }

  async function pollLiveDataRefs() {
    if (!isWindowVisible || activeTab !== "leds" || !hasBridge() || typeof window.xplane.readDataRefs !== "function") {
      return;
    }
    if (livePollInFlight) {
      return;
    }

    const rulesMap = getModeLeds(currentMode).rules;
    const unique = [];
    const seen = new Set();
    ledsMeta.forEach((led) => {
      const list = Array.isArray(rulesMap[led.key]) ? rulesMap[led.key] : [];
      list.forEach((r) => {
        const dr = (r.dataref || "").trim();
        if (dr && !seen.has(dr)) {
          seen.add(dr);
          unique.push(dr);
        }
      });
    });

    if (unique.length === 0) {
      liveValues = {};
      refreshLiveLedIndicators();
      return;
    }

    livePollInFlight = true;
    try {
      const res = await window.xplane.readDataRefs({ datarefs: unique });
      if (res && res.values && typeof res.values === "object") {
        liveValues = res.values;
        refreshLiveLedIndicators();
      }
    } catch (_) {
    } finally {
      livePollInFlight = false;
    }
  }

  function updateLivePollSchedule() {
    if (isWindowVisible && activeTab === "leds" && hasBridge() && typeof window.xplane.readDataRefs === "function") {
      pollLiveDataRefs();
      if (!livePollTimer) {
        livePollTimer = setInterval(pollLiveDataRefs, 500);
      }
    } else if (livePollTimer) {
      clearInterval(livePollTimer);
      livePollTimer = null;
    }
  }

  function setActiveIdentifyLed(ledKey, forceResync) {
    const next = (activeTab === "leds" && ledKey) ? ledKey : null;
    document.querySelectorAll(".led-card[data-led]").forEach((cardEl) => {
      cardEl.classList.toggle("identifying", cardEl.getAttribute("data-led") === next);
    });

    if (!forceResync && next === activeIdentifyLed) {
      return;
    }
    activeIdentifyLed = next;

    if (!hasBridge() || typeof window.xplane.identifyLed !== "function") {
      return;
    }
    if (!next) {
      window.xplane.identifyLed({ led: null }).catch(() => {});
      return;
    }

    const ledsObj = ensureLedsObject();
    const modeLeds = getModeLeds(currentMode);
    const meta = ledsMeta.find((l) => l.key === next);
    const fallbackColor = (meta && meta.singleColor) ? "on" : "green";
    const color = modeLeds.states[next] || fallbackColor;
    const ledBrightness = typeof ledsObj.brightness === "number" ? ledsObj.brightness : 100;
    window.xplane.identifyLed({
      led: next,
      mode: currentMode,
      color,
      ledBrightness,
    }).catch(() => {});
  }

  function renderLeds() {
    const ledsObj = ensureLedsObject();
    const modeLeds = getModeLeds(currentMode);
    const ledBri = typeof ledsObj.brightness === "number" ? ledsObj.brightness : 100;
    document.getElementById("led-brightness").value = String(ledBri);
    document.getElementById("led-brightness-val").textContent = String(ledBri);

    const heading = document.getElementById("led-mode-heading");
    if (heading) {
      heading.textContent = "LED Settings — Mode " + currentMode;
    }

    const states = modeLeds.states;
    const rulesMap = modeLeds.rules;
    const grid = document.getElementById("led-grid");
    grid.innerHTML = "";

    ledsMeta.forEach((led) => {
      const rules = Array.isArray(rulesMap[led.key]) ? rulesMap[led.key] : [];
      const isExpanded = expandedLeds.has(led.key);

      const card = document.createElement("div");
      card.className = "led-card" +
        (isExpanded ? " expanded" : "") +
        (led.key === activeIdentifyLed ? " identifying" : "");
      card.setAttribute("data-led", led.key);

      const header = document.createElement("div");
      header.className = "led-card-header";

      const left = document.createElement("div");
      left.className = "led-label-group";

      const currentVal = states[led.key] || (led.singleColor ? "on" : "green");
      const currentBlink = Boolean(modeLeds.state_blinks[led.key]);
      const dot = document.createElement("span");
      dot.className = "led-dot " + currentVal + (currentBlink && currentVal !== "off" ? " blinking" : "");
      dot.setAttribute("data-led", led.key);

      const label = document.createElement("span");
      label.textContent = led.label;
      left.appendChild(dot);
      left.appendChild(label);

      const controls = document.createElement("div");
      controls.className = "led-controls";

      const sel = document.createElement("select");
      sel.title = "Default color when no rule matches";
      const options = ledColorOptions(led.singleColor);
      options.forEach(([val, text]) => {
        const opt = document.createElement("option");
        opt.value = val;
        opt.textContent = text;
        sel.appendChild(opt);
      });
      sel.value = currentVal;

      sel.addEventListener("change", () => {
        getModeLeds(currentMode).states[led.key] = sel.value;
        markDirty(true);
        scheduleHardwarePreview();
        refreshLiveLedIndicators();
        setActiveIdentifyLed(led.key, true);
      });

      const blinkLabel = document.createElement("label");
      blinkLabel.className = "led-default-blink";
      blinkLabel.title = "Blink default LED color when no rule matches";
      const blinkChk = document.createElement("input");
      blinkChk.type = "checkbox";
      blinkChk.checked = currentBlink;
      blinkChk.addEventListener("change", () => {
        getModeLeds(currentMode).state_blinks[led.key] = blinkChk.checked;
        markDirty(true);
        scheduleHardwarePreview();
        refreshLiveLedIndicators();
        setActiveIdentifyLed(led.key, true);
      });
      const blinkText = document.createElement("span");
      blinkText.textContent = "Blink";
      blinkLabel.appendChild(blinkChk);
      blinkLabel.appendChild(blinkText);

      const rulesBtn = document.createElement("button");
      rulesBtn.type = "button";
      rulesBtn.className = "btn secondary btn-rules-toggle" + (rules.length > 0 ? " has-rules" : "");
      if (isExpanded) {
        rulesBtn.textContent = rules.length > 0 ? ("Hide (" + rules.length + ") ▴") : "Hide ▴";
      } else {
        rulesBtn.textContent = rules.length > 0
          ? (rules.length + (rules.length === 1 ? " Rule ▾" : " Rules ▾"))
          : "+ Rules";
      }
      rulesBtn.addEventListener("click", () => {
        if (expandedLeds.has(led.key)) {
          expandedLeds.delete(led.key);
          if (activeIdentifyLed === led.key) {
            const remaining = Array.from(expandedLeds);
            setActiveIdentifyLed(remaining.length > 0 ? remaining[remaining.length - 1] : null);
          }
        } else {
          expandedLeds.add(led.key);
          if (rules.length === 0) {
            rulesMap[led.key] = [{
              dataref: "",
              op: "==",
              value: 1,
              color: led.singleColor ? "on" : "green",
              blink: false,
            }];
            markDirty(true);
          }
          setActiveIdentifyLed(led.key);
        }
        renderLeds();
        pollLiveDataRefs();
      });

      card.addEventListener("focusin", () => {
        setActiveIdentifyLed(led.key);
      });
      card.addEventListener("mousedown", (e) => {
        if (e.target !== rulesBtn) {
          setActiveIdentifyLed(led.key);
        }
      });

      controls.appendChild(sel);
      controls.appendChild(blinkLabel);
      controls.appendChild(rulesBtn);
      header.appendChild(left);
      header.appendChild(controls);
      card.appendChild(header);

      if (isExpanded) {
        const panel = document.createElement("div");
        panel.className = "led-rules-panel";

        if (rules.length > 0) {
          const table = document.createElement("table");
          table.className = "led-rules-table";

          const thead = document.createElement("thead");
          thead.innerHTML =
            "<tr>" +
            "<th class='col-rule-dr'>DataRef</th>" +
            "<th class='col-rule-live'>Live Value</th>" +
            "<th class='col-rule-op'>Op</th>" +
            "<th class='col-rule-val'>Value</th>" +
            "<th class='col-rule-color'>Color</th>" +
            "<th class='col-rule-blink'>Blink</th>" +
            "<th class='col-rule-actions'></th>" +
            "</tr>";
          table.appendChild(thead);

          const tbody = document.createElement("tbody");
          rules.forEach((rule, idx) => {
            const tr = document.createElement("tr");
            tr.className = "rule-row";
            tr.setAttribute("data-led", led.key);
            tr.setAttribute("data-rule-idx", String(idx));

            // DataRef + Live Value span
            const tdDr = document.createElement("td");
            const inpDr = document.createElement("input");
            inpDr.type = "text";
            inpDr.placeholder = "sim/dataref/path (or [N])";
            inpDr.value = rule.dataref || "";

            const tdLive = document.createElement("td");
            const liveSpan = document.createElement("span");
            liveSpan.className = "live-val";
            liveSpan.setAttribute("data-dataref", (rule.dataref || "").trim());
            tdLive.appendChild(liveSpan);

            inpDr.addEventListener("input", () => {
              rule.dataref = inpDr.value;
              liveSpan.setAttribute("data-dataref", inpDr.value.trim());
              markDirty(true);
              triggerDataRefAutocomplete(inpDr, false, (picked) => {
                rule.dataref = picked.path;
                inpDr.value = picked.path;
                liveSpan.setAttribute("data-dataref", picked.path.trim());
                markDirty(true);
                pollLiveDataRefs();
              });
              pollLiveDataRefs();
            });

            attachAutocompleteHandlers(
              inpDr,
              () => triggerDataRefAutocomplete(inpDr, false, (picked) => {
                rule.dataref = picked.path;
                inpDr.value = picked.path;
                liveSpan.setAttribute("data-dataref", picked.path.trim());
                markDirty(true);
                pollLiveDataRefs();
              })
            );

            tdDr.appendChild(inpDr);
            tr.appendChild(tdDr);
            tr.appendChild(tdLive);

            // Op
            const tdOp = document.createElement("td");
            const selOp = document.createElement("select");
            RULE_OPS.forEach((op) => {
              const opt = document.createElement("option");
              opt.value = op;
              opt.textContent = op;
              selOp.appendChild(opt);
            });
            selOp.value = RULE_OPS.includes(rule.op) ? rule.op : "==";
            selOp.addEventListener("change", () => {
              rule.op = selOp.value;
              markDirty(true);
              refreshLiveLedIndicators();
            });
            tdOp.appendChild(selOp);
            tr.appendChild(tdOp);

            // Value
            const tdVal = document.createElement("td");
            const inpVal = document.createElement("input");
            inpVal.type = "number";
            inpVal.step = "any";
            inpVal.value = rule.value !== null && rule.value !== undefined ? String(rule.value) : "1";
            inpVal.addEventListener("input", () => {
              const parsed = parseOptionalNumber(inpVal.value);
              rule.value = parsed !== null ? parsed : 0;
              markDirty(true);
              refreshLiveLedIndicators();
            });
            tdVal.appendChild(inpVal);
            tr.appendChild(tdVal);

            // Color
            const tdColor = document.createElement("td");
            const selColor = document.createElement("select");
            options.forEach(([val, text]) => {
              const opt = document.createElement("option");
              opt.value = val;
              opt.textContent = text;
              selColor.appendChild(opt);
            });
            const fallbackRuleColor = led.singleColor ? "on" : "green";
            selColor.value = options.some(([v]) => v === rule.color) ? rule.color : fallbackRuleColor;
            selColor.addEventListener("change", () => {
              rule.color = selColor.value;
              markDirty(true);
              refreshLiveLedIndicators();
            });
            tdColor.appendChild(selColor);
            tr.appendChild(tdColor);

            // Blink
            const tdBlink = document.createElement("td");
            tdBlink.className = "col-rule-blink";
            const chkBlink = document.createElement("input");
            chkBlink.type = "checkbox";
            chkBlink.checked = Boolean(rule.blink);
            chkBlink.title = "Blink LED at ~2 Hz when this rule is active";
            chkBlink.addEventListener("change", () => {
              rule.blink = chkBlink.checked;
              markDirty(true);
              refreshLiveLedIndicators();
            });
            tdBlink.appendChild(chkBlink);
            tr.appendChild(tdBlink);

            // Actions (Up / Down / Delete)
            const tdAct = document.createElement("td");
            tdAct.className = "col-rule-actions";

            const btnUp = document.createElement("button");
            btnUp.type = "button";
            btnUp.className = "btn icon-sm";
            btnUp.textContent = "↑";
            btnUp.title = "Move rule up";
            btnUp.disabled = idx === 0;
            btnUp.addEventListener("click", () => {
              const tmp = rules[idx - 1];
              rules[idx - 1] = rules[idx];
              rules[idx] = tmp;
              markDirty(true);
              renderLeds();
            });

            const btnDown = document.createElement("button");
            btnDown.type = "button";
            btnDown.className = "btn icon-sm";
            btnDown.textContent = "↓";
            btnDown.title = "Move rule down";
            btnDown.disabled = idx === rules.length - 1;
            btnDown.addEventListener("click", () => {
              const tmp = rules[idx + 1];
              rules[idx + 1] = rules[idx];
              rules[idx] = tmp;
              markDirty(true);
              renderLeds();
            });

            const btnDel = document.createElement("button");
            btnDel.type = "button";
            btnDel.className = "btn danger-icon";
            btnDel.textContent = "X";
            btnDel.title = "Delete rule";
            btnDel.addEventListener("click", () => {
              rules.splice(idx, 1);
              if (rules.length === 0) {
                delete rulesMap[led.key];
              }
              markDirty(true);
              renderLeds();
            });

            tdAct.appendChild(btnUp);
            tdAct.appendChild(btnDown);
            tdAct.appendChild(btnDel);
            tr.appendChild(tdAct);

            tbody.appendChild(tr);
          });

          table.appendChild(tbody);
          panel.appendChild(table);
        }

        const footerRow = document.createElement("div");
        footerRow.className = "led-rules-footer";

        const btnAddRule = document.createElement("button");
        btnAddRule.type = "button";
        btnAddRule.className = "btn secondary";
        btnAddRule.textContent = "+ Add Rule";
        btnAddRule.addEventListener("click", () => {
          if (!Array.isArray(rulesMap[led.key])) {
            rulesMap[led.key] = [];
          }
          const prev = rulesMap[led.key][rulesMap[led.key].length - 1];
          rulesMap[led.key].push({
            dataref: prev ? prev.dataref : "",
            op: "==",
            value: 1,
            color: led.singleColor ? "on" : "green",
            blink: false,
          });
          markDirty(true);
          renderLeds();
          pollLiveDataRefs();
        });

        const ruleHint = document.createElement("span");
        ruleHint.className = "hint";
        ruleHint.textContent = "First matching rule wins; otherwise uses default color.";

        footerRow.appendChild(btnAddRule);
        footerRow.appendChild(ruleHint);
        panel.appendChild(footerRow);
        card.appendChild(panel);
      }

      grid.appendChild(card);
    });

    refreshLiveLedIndicators();
  }

  function scheduleHardwarePreview() {
    if (!hasBridge() || typeof window.xplane.previewHardware !== "function") {
      return;
    }
    if (previewTimer) clearTimeout(previewTimer);
    previewTimer = setTimeout(() => {
      window.xplane.previewHardware({
        mode: currentMode,
        mfdBrightness: draftConfig.mfd ? draftConfig.mfd.brightness : 100,
        ledBrightness: draftConfig.leds ? draftConfig.leds.brightness : 100,
        leds: getModeLeds(currentMode).states,
        globalSettings: draftGlobal,
      }).catch(() => {});
    }, 50);
  }

  function hideAutocomplete() {
    if (acTimer) {
      clearTimeout(acTimer);
      acTimer = null;
    }
    const popup = document.getElementById("autocomplete-popup");
    popup.classList.add("hidden");
    popup.style.maxHeight = "";
    popup.innerHTML = "";
    acActiveInput = null;
    acActiveIndex = -1;
    acPointerInPopup = false;
    acItems = [];
    acOnPick = null;
  }

  function updateAutocompleteHighlight(nextIndex) {
    const popup = document.getElementById("autocomplete-popup");
    if (popup.classList.contains("hidden") || acItems.length === 0) {
      return;
    }
    if (nextIndex < 0) {
      nextIndex = acItems.length - 1;
    } else if (nextIndex >= acItems.length) {
      nextIndex = 0;
    }
    acActiveIndex = nextIndex;
    const children = popup.children;
    for (let i = 0; i < children.length; i++) {
      children[i].classList.toggle("active", i === acActiveIndex);
    }
    if (children[acActiveIndex]) {
      children[acActiveIndex].scrollIntoView({ block: "nearest" });
    }
  }

  function showAutocomplete(inputEl, items, onPick) {
    const popup = document.getElementById("autocomplete-popup");
    if (!items || items.length === 0) {
      hideAutocomplete();
      return;
    }

    popup.innerHTML = "";
    acActiveInput = inputEl;
    acActiveIndex = -1;
    acItems = items;
    acOnPick = onPick;

    items.forEach((item) => {
      const div = document.createElement("div");
      div.className = "ac-item";

      const pathRow = document.createElement("div");
      pathRow.className = "ac-path";
      const pathSpan = document.createElement("span");
      pathSpan.textContent = item.path;
      pathRow.appendChild(pathSpan);

      if (item.type) {
        const typeSpan = document.createElement("span");
        typeSpan.className = "ac-type";
        typeSpan.textContent = item.type;
        pathRow.appendChild(typeSpan);
      }

      const descDiv = document.createElement("div");
      descDiv.className = "ac-desc";
      descDiv.textContent = item.description || "";

      div.appendChild(pathRow);
      div.appendChild(descDiv);
      div.addEventListener("mousedown", (e) => {
        e.preventDefault();
        e.stopPropagation();
        acPointerInPopup = false;
        onPick(item);
        hideAutocomplete();
      });
      popup.appendChild(div);
    });

    popup.classList.remove("hidden");

    const MAX_POPUP_HEIGHT = 250;
    const POPUP_GAP = 2;
    const EDGE_MARGIN = 8;

    const rect = inputEl.getBoundingClientRect();
    const maxAllowedWidth = Math.max(200, window.innerWidth - EDGE_MARGIN * 2);
    const popupWidth = Math.min(Math.max(rect.width, 360), maxAllowedWidth);
    const left = Math.max(EDGE_MARGIN, Math.min(rect.left, window.innerWidth - popupWidth - EDGE_MARGIN));
    popup.style.width = popupWidth + "px";
    popup.style.left = left + "px";

    const spaceBelow = Math.max(0, window.innerHeight - rect.bottom - POPUP_GAP - EDGE_MARGIN);
    const spaceAbove = Math.max(0, rect.top - POPUP_GAP - EDGE_MARGIN);
    const openAbove = spaceBelow < MAX_POPUP_HEIGHT && spaceAbove > spaceBelow;
    const availableHeight = openAbove ? spaceAbove : spaceBelow;
    const maxHeight = Math.max(40, Math.min(MAX_POPUP_HEIGHT, availableHeight));
    popup.style.maxHeight = maxHeight + "px";

    const renderedHeight = popup.offsetHeight;
    const top = openAbove
      ? Math.max(EDGE_MARGIN, rect.top - renderedHeight - POPUP_GAP)
      : Math.min(rect.bottom + POPUP_GAP, Math.max(EDGE_MARGIN, window.innerHeight - renderedHeight - EDGE_MARGIN));
    popup.style.top = top + "px";
    popup.scrollTop = 0;
  }

  function attachAutocompleteHandlers(inputEl, onTrigger) {
    inputEl.addEventListener("focus", () => {
      const popup = document.getElementById("autocomplete-popup");
      if (acActiveInput === inputEl && !popup.classList.contains("hidden")) {
        return;
      }
      onTrigger();
    });
    inputEl.addEventListener("click", () => {
      const popup = document.getElementById("autocomplete-popup");
      if (popup.classList.contains("hidden")) {
        onTrigger();
      }
    });
    inputEl.addEventListener("keydown", (e) => {
      const popup = document.getElementById("autocomplete-popup");
      if (popup.classList.contains("hidden")) {
        return;
      }
      if (e.key === "Escape") {
        e.preventDefault();
        hideAutocomplete();
      } else if (e.key === "ArrowDown") {
        e.preventDefault();
        updateAutocompleteHighlight(acActiveIndex + 1);
      } else if (e.key === "ArrowUp") {
        e.preventDefault();
        updateAutocompleteHighlight(acActiveIndex - 1);
      } else if (e.key === "Enter" && acActiveIndex >= 0 && acItems[acActiveIndex] && acOnPick) {
        e.preventDefault();
        acOnPick(acItems[acActiveIndex]);
        hideAutocomplete();
      }
    });
    inputEl.addEventListener("blur", () => {
      setTimeout(() => {
        if (!acPointerInPopup && acActiveInput === inputEl && document.activeElement !== inputEl) {
          hideAutocomplete();
        }
      }, 0);
    });
  }

  function triggerCommandAutocomplete(inputEl, onPick) {
    if (!hasBridge()) {
      return;
    }
    if (acTimer) clearTimeout(acTimer);
    acTimer = setTimeout(async () => {
      const query = inputEl.value.trim();
      try {
        const res = await window.xplane.searchCommands({ query, limit: 35 });
        if (document.activeElement === inputEl && res && Array.isArray(res.items)) {
          showAutocomplete(inputEl, res.items, onPick);
        }
      } catch (_) {}
    }, 90);
  }

  function triggerDataRefAutocomplete(inputEl, writableOnly, onPick) {
    if (!hasBridge()) {
      return;
    }
    if (acTimer) clearTimeout(acTimer);
    acTimer = setTimeout(async () => {
      const query = inputEl.value.trim();
      try {
        const res = await window.xplane.searchDataRefs({ query, limit: 35, writableOnly });
        if (document.activeElement === inputEl && res && Array.isArray(res.items)) {
          showAutocomplete(inputEl, res.items, onPick);
        }
      } catch (_) {}
    }, 90);
  }

  function triggerAutocompleteSearch(inputEl, row) {
    if (!hasBridge()) {
      return;
    }
    if (acTimer) clearTimeout(acTimer);
    acTimer = setTimeout(async () => {
      const query = inputEl.value.trim();
      try {
        let res;
        if (isCommandBehavior(row.type)) {
          res = await window.xplane.searchCommands({ query, limit: 35 });
        } else {
          res = await window.xplane.searchDataRefs({ query, limit: 35, writableOnly: true });
        }
        if (document.activeElement === inputEl && res && Array.isArray(res.items)) {
          showAutocomplete(inputEl, res.items, (picked) => {
            row.target = picked.path;
            inputEl.value = picked.path;
            markDirty(true);
          });
        }
      } catch (_) {}
    }, 90);
  }

  function duplicateKeySet() {
    const counts = new Map();
    const dupes = new Set();
    (draftConfig.mappings || []).forEach((m) => {
      const key = m.button + "|" + m.mode + "|" + (m.shifted ? "1" : "0");
      const next = (counts.get(key) || 0) + 1;
      counts.set(key, next);
      if (next > 1) dupes.add(key);
    });
    return dupes;
  }

  function parseOptionalNumber(raw) {
    const trimmed = String(raw).trim();
    if (trimmed === "") return null;
    const n = Number(trimmed);
    return Number.isFinite(n) ? n : null;
  }

  function renderMappingsTable(focusDescForIndex) {
    const tbody = document.getElementById("mapping-rows");
    tbody.innerHTML = "";

    const dupes = duplicateKeySet();
    const mappableButtons = buttonsMeta.filter(isMappableButton);
    let highlightedRowEl = null;
    let visibleCount = 0;

    (draftConfig.mappings || []).forEach((row, idx) => {
      if (Number(row.mode) !== currentMode) {
        return;
      }
      visibleCount += 1;

      const tr = document.createElement("tr");
      const rowKey = row.button + "|" + row.mode + "|" + (row.shifted ? "1" : "0");
      if (idx === highlightedIndex) tr.classList.add("highlighted");
      if (dupes.has(rowKey)) {
        tr.classList.add("duplicate-row");
        tr.title = "Duplicate (Button, Mode, Shifted) mapping — resolve duplicate rows before saving.";
      }

      // Button
      const tdBtn = document.createElement("td");
      const selBtn = document.createElement("select");
      let rowOptions = mappableButtons;
      if (!mappableButtons.some((b) => b.id === row.button)) {
        const existingMeta = buttonsMeta.find((b) => b.id === row.button);
        rowOptions = [
          ...mappableButtons,
          existingMeta || { id: row.button, name: "Button " + row.button },
        ];
      }
      rowOptions.forEach((b) => {
        const opt = document.createElement("option");
        opt.value = String(b.id);
        opt.textContent = b.id + ": " + b.name;
        selBtn.appendChild(opt);
      });
      selBtn.value = String(row.button);
      selBtn.addEventListener("change", () => {
        row.button = Number(selBtn.value);
        markDirty(true);
        renderMappingsTable();
      });
      tdBtn.appendChild(selBtn);
      tr.appendChild(tdBtn);

      // Shifted
      const tdShift = document.createElement("td");
      const selShift = document.createElement("select");
      [["false", "False"], ["true", "True"]].forEach(([v, label]) => {
        const opt = document.createElement("option");
        opt.value = v;
        opt.textContent = label;
        selShift.appendChild(opt);
      });
      selShift.value = row.shifted ? "true" : "false";
      selShift.addEventListener("change", () => {
        row.shifted = selShift.value === "true";
        markDirty(true);
        renderMappingsTable();
      });
      tdShift.appendChild(selShift);
      tr.appendChild(tdShift);

      // Description
      const tdDesc = document.createElement("td");
      const inpDesc = document.createElement("input");
      inpDesc.type = "text";
      inpDesc.placeholder = "MFD label";
      inpDesc.value = row.description || "";
      inpDesc.addEventListener("input", () => {
        row.description = inpDesc.value;
        markDirty(true);
      });
      tdDesc.appendChild(inpDesc);
      tr.appendChild(tdDesc);

      // Behavior
      const tdType = document.createElement("td");
      const selType = document.createElement("select");
      BEHAVIORS.forEach((b) => {
        const opt = document.createElement("option");
        opt.value = b.value;
        opt.textContent = b.label;
        selType.appendChild(opt);
      });
      selType.value = row.type || "command_once";
      tdType.appendChild(selType);
      tr.appendChild(tdType);

      // Target Command / DataRef
      const tdTarget = document.createElement("td");
      const inpTarget = document.createElement("input");
      inpTarget.type = "text";
      inpTarget.placeholder = isCommandBehavior(row.type)
        ? "sim/command/path" : "sim/dataref/path (or [N])";
      inpTarget.value = row.target || "";
      inpTarget.addEventListener("input", () => {
        row.target = inpTarget.value;
        markDirty(true);
        triggerAutocompleteSearch(inpTarget, row);
      });
      attachAutocompleteHandlers(inpTarget, () => triggerAutocompleteSearch(inpTarget, row));
      tdTarget.appendChild(inpTarget);
      tr.appendChild(tdTarget);

      // Value, Min, Max
      const tdVal = document.createElement("td");
      const inpVal = document.createElement("input");
      inpVal.type = "number";
      inpVal.step = "any";
      inpVal.value = row.value !== null && row.value !== undefined ? String(row.value) : "";
      inpVal.disabled = isCommandBehavior(row.type);
      inpVal.addEventListener("input", () => {
        row.value = parseOptionalNumber(inpVal.value);
        markDirty(true);
      });
      tdVal.appendChild(inpVal);
      tr.appendChild(tdVal);

      const tdMin = document.createElement("td");
      const inpMin = document.createElement("input");
      inpMin.type = "number";
      inpMin.step = "any";
      inpMin.value = row.min !== null && row.min !== undefined ? String(row.min) : "";
      inpMin.disabled = !isAdjustBehavior(row.type);
      tdMin.appendChild(inpMin);
      tr.appendChild(tdMin);

      const tdMax = document.createElement("td");
      const inpMax = document.createElement("input");
      inpMax.type = "number";
      inpMax.step = "any";
      inpMax.value = row.max !== null && row.max !== undefined ? String(row.max) : "";
      inpMax.disabled = !isAdjustBehavior(row.type);
      tdMax.appendChild(inpMax);
      tr.appendChild(tdMax);

      const syncWrapBoundState = () => {
        const isWrap = row.type === "adjust_dataref_with_wrap";
        inpMin.placeholder = isWrap ? "Required" : "";
        inpMax.placeholder = isWrap ? "Required" : "";
        const invalidWrap = isWrap && (
          row.min === null || row.min === undefined ||
          row.max === null || row.max === undefined ||
          row.min >= row.max
        );
        inpMin.classList.toggle("input-invalid", invalidWrap);
        inpMax.classList.toggle("input-invalid", invalidWrap);
      };
      syncWrapBoundState();

      inpMin.addEventListener("input", () => {
        row.min = parseOptionalNumber(inpMin.value);
        syncWrapBoundState();
        markDirty(true);
      });
      inpMax.addEventListener("input", () => {
        row.max = parseOptionalNumber(inpMax.value);
        syncWrapBoundState();
        markDirty(true);
      });

      selType.addEventListener("change", () => {
        row.type = selType.value;
        inpTarget.placeholder = isCommandBehavior(row.type)
          ? "sim/command/path" : "sim/dataref/path (or [N])";
        inpVal.disabled = isCommandBehavior(row.type);
        inpMin.disabled = !isAdjustBehavior(row.type);
        inpMax.disabled = !isAdjustBehavior(row.type);
        if (isCommandBehavior(row.type)) {
          row.value = null;
          inpVal.value = "";
        }
        if (!isAdjustBehavior(row.type)) {
          row.min = null;
          row.max = null;
          inpMin.value = "";
          inpMax.value = "";
        }
        syncWrapBoundState();
        markDirty(true);
      });

      // Move to mode
      const tdMove = document.createElement("td");
      tdMove.className = "col-move";
      const btnMove = document.createElement("button");
      btnMove.type = "button";
      btnMove.className = "btn secondary row-move-btn";
      btnMove.textContent = "Move to mode...";
      btnMove.title = "Move mapping to another mode";
      btnMove.addEventListener("click", async () => {
        hideAutocomplete();
        const targetMode = await showMoveModeDialog(row);
        if (targetMode === null || targetMode === Number(row.mode)) {
          return;
        }
        row.mode = targetMode;
        if (highlightedIndex === idx) {
          highlightedIndex = -1;
        }
        markDirty(true);
        renderMappingsTable();
        setStatusText("Moved mapping to Mode " + targetMode + " in draft. Click Save to keep or Discard to revert.");
      });
      tdMove.appendChild(btnMove);
      tr.appendChild(tdMove);

      // Delete
      const tdDel = document.createElement("td");
      const btnDel = document.createElement("button");
      btnDel.className = "btn danger-icon";
      btnDel.title = "Delete mapping";
      btnDel.textContent = "X";
      btnDel.addEventListener("click", () => {
        draftConfig.mappings.splice(idx, 1);
        if (highlightedIndex === idx) {
          highlightedIndex = -1;
        } else if (highlightedIndex > idx) {
          highlightedIndex -= 1;
        }
        markDirty(true);
        renderMappingsTable();
      });
      tdDel.appendChild(btnDel);
      tr.appendChild(tdDel);

      tbody.appendChild(tr);

      if (idx === highlightedIndex) highlightedRowEl = tr;
      if (idx === focusDescForIndex) {
        setTimeout(() => inpDesc.focus(), 0);
      }
    });

    if (visibleCount === 0) {
      const emptyTr = document.createElement("tr");
      emptyTr.className = "empty-row";
      const emptyTd = document.createElement("td");
      emptyTd.colSpan = 10;
      emptyTd.textContent = "No button mappings in Mode " + currentMode +
        " yet. Press a controller button or click \"+ Add Mapping\".";
      emptyTr.appendChild(emptyTd);
      tbody.appendChild(emptyTr);
    }

    if (highlightedRowEl) {
      highlightedRowEl.scrollIntoView({ block: "nearest", behavior: "smooth" });
    }
  }

  function ledKeyForButton(evt) {
    if (evt && typeof evt.led === "string" && evt.led) {
      return evt.led;
    }
    if (evt && typeof evt.button === "number") {
      const meta = buttonsMeta.find((b) => b.id === evt.button);
      if (meta && typeof meta.led === "string" && meta.led) {
        return meta.led;
      }
    }
    return null;
  }

  function handleLiveButtonPress(evt) {
    if (isConfirmDialogOpen()) {
      return;
    }
    if (hasBridge() && !initialStateLoaded) {
      loadInitialState();
      return;
    }
    if (activeTab === "leds") {
      if (!evt.pressed) {
        return;
      }
      const ledKey = ledKeyForButton(evt);
      if (!ledKey) {
        return;
      }
      if (ledKey !== activeIdentifyLed) {
        hideAutocomplete();
      }
      setActiveIdentifyLed(ledKey);
      const cardEl = document.querySelector('.led-card[data-led="' + ledKey + '"]');
      if (cardEl) {
        cardEl.scrollIntoView({ block: "nearest", behavior: "smooth" });
      }
      return;
    }

    if (activeTab !== "buttons") {
      return;
    }

    const banner = document.getElementById("last-event");
    if (evt.pressed && evt.firmwareReserved) {
      if (banner) {
        banner.textContent =
          "Button " + evt.button + " (" + evt.buttonName +
          ") is reserved by X52 Pro firmware for the MFD clock and stopwatch.";
      }
      return;
    }
    if (banner && evt.pressed) {
      banner.textContent =
        "Pressed Button " + evt.button + " (" + evt.buttonName + ") — Mode " +
        evt.mode + ", Shifted: " + (evt.shifted ? "True" : "False");
    }
    if (!evt.pressed || evt.modifier) {
      return;
    }

    const existingIdx = (draftConfig.mappings || []).findIndex(
      (m) => m.button === evt.button && m.mode === evt.mode && Boolean(m.shifted) === Boolean(evt.shifted)
    );

    if (existingIdx >= 0) {
      highlightedIndex = existingIdx;
      renderMappingsTable();
      return;
    }

    if (!draftConfig.mappings) draftConfig.mappings = [];
    draftConfig.mappings.push({
      button: evt.button,
      mode: evt.mode,
      shifted: Boolean(evt.shifted),
      description: "",
      type: "command_once",
      target: "",
      value: null,
      min: null,
      max: null,
    });
    highlightedIndex = draftConfig.mappings.length - 1;
    markDirty(true);
    renderMappingsTable(highlightedIndex);
  }

  async function loadLegalTextIfNeeded() {
    if (legalTextLoaded || legalTextLoading) {
      return;
    }
    const viewer = document.getElementById("about-legal-text");
    if (!viewer) {
      return;
    }
    legalTextLoading = true;
    try {
      if (window.xplane && typeof window.xplane.getLegalText === "function") {
        const res = await window.xplane.getLegalText({});
        if (res && res.ok && typeof res.text === "string") {
          viewer.value = res.text;
          legalTextLoaded = true;
        } else {
          viewer.value = (res && res.error) || "License and notice files could not be loaded.";
        }
      } else {
        const files = ["LICENSE", "LICENSES", "NOTICE"];
        const sections = [];
        for (const name of files) {
          try {
            const resp = await fetch("../" + name);
            if (!resp.ok) continue;
            const raw = (await resp.text()).replace(/\r/g, "").replace(/[ \t\n]+$/, "");
            if (raw) {
              sections.push(
                "================================================================================\n" +
                name + "\n" +
                "================================================================================\n\n" +
                raw
              );
            }
          } catch (_err) {
            // Standalone file:// origins may block fetch; handled below.
          }
        }
        if (sections.length > 0) {
          viewer.value = sections.join("\n\n\n");
          legalTextLoaded = true;
        } else {
          viewer.value = "LICENSE, LICENSES, and NOTICE are loaded automatically when running inside X-Plane.";
        }
      }
    } catch (err) {
      viewer.value = "Failed to load license and notice files: " + String(err);
    } finally {
      legalTextLoading = false;
    }
  }

  async function openExternalDonateUrl(event) {
    if (event) {
      event.preventDefault();
    }
    if (window.xplane && typeof window.xplane.openExternalUrl === "function") {
      try {
        await window.xplane.openExternalUrl({ url: DONATE_URL });
      } catch (err) {
        setStatusText("Failed to open link: " + String(err), true);
      }
      return;
    }
    window.open(DONATE_URL, "_blank", "noopener,noreferrer");
  }

  function activateTab(tabName) {
    activeTab = tabName;
    hideAutocomplete();
    if (tabName !== "leds") {
      setActiveIdentifyLed(null);
    }
    document.querySelectorAll(".tab").forEach((t) => {
      t.classList.toggle("active", t.getAttribute("data-tab") === tabName);
    });
    document.querySelectorAll(".tab-panel").forEach((p) => {
      p.classList.toggle("active", p.id === "tab-" + tabName);
    });
    if (tabName === "about") {
      loadLegalTextIfNeeded();
    }
    updateLivePollSchedule();
  }

  function renderAll(dirtyState) {
    if (dirtyState !== undefined) {
      markDirty(dirtyState);
    }
    applyStatus({
      aircraftName: draftConfig.aircraft_name,
      aircraftRelativePath: draftConfig.aircraft_relative_path,
    });
    renderCopyFromOptions();
    renderMfdAndGlobal();
    renderModes();
    renderLeds();
    renderMappingsTable();
    if (activeTab === "leds") {
      pollLiveDataRefs();
    }
  }

  function validateDraftForSave() {
    const mappings = draftConfig.mappings || [];
    const seen = new Map();
    for (let i = 0; i < mappings.length; i++) {
      const m = mappings[i];
      const key = m.button + "|" + m.mode + "|" + (m.shifted ? "1" : "0");
      if (seen.has(key)) {
        return {
          ok: false,
          rowIndex: i,
          mode: Number(m.mode),
          message: "Cannot save: duplicate mapping for Button " + m.button +
            " in Mode " + m.mode + " (Shifted: " + (m.shifted ? "True" : "False") + ").",
        };
      }
      seen.set(key, i);

      if (m.type === "adjust_dataref_with_wrap") {
        if (m.min === null || m.min === undefined || m.max === null || m.max === undefined || m.min >= m.max) {
          return {
            ok: false,
            rowIndex: i,
            mode: Number(m.mode),
            message: "Cannot save: adjust_dataref_with_wrap on Button " + m.button +
              " in Mode " + m.mode + " requires both Min and Max with Min < Max.",
          };
        }
      }
    }
    return { ok: true };
  }

  function applyInitialState(state) {
    if (!state || typeof state !== "object") {
      return;
    }
    if (Array.isArray(state.buttons)) buttonsMeta = state.buttons;
    if (Array.isArray(state.leds)) ledsMeta = state.leds;
    if (Array.isArray(state.savedAircraft)) savedAircraft = state.savedAircraft;
    if (typeof state.version === "string" && state.version) {
      const versionEl = document.getElementById("about-version");
      if (versionEl) {
        versionEl.textContent = "v" + state.version;
        versionEl.classList.remove("hidden");
      }
    }

    if (initialStateLoaded && (isAircraftDirty || isGlobalDirty)) {
      applyStatus(state);
      renderCopyFromOptions();
      renderModes();
      renderLeds();
      renderMappingsTable();
      return;
    }

    initialStateLoaded = true;
    if (state.aircraftConfig) draftConfig = state.aircraftConfig;
    if (state.globalSettings) draftGlobal = state.globalSettings;
    highlightedIndex = -1;
    applyStatus(state);
    renderAll(false);
    const stats = state.catalogStats || {};
    setStatusText(
      "Ready — " + (stats.commands || 0) + " commands, " + (stats.dataRefs || 0) + " datarefs indexed"
    );
  }

  async function loadInitialState() {
    if (!hasBridge() || initialStateInFlight) {
      return false;
    }
    initialStateInFlight = true;
    try {
      const state = await window.xplane.getInitialState({});
      if (state) {
        applyInitialState(state);
        return true;
      }
      return false;
    } catch (err) {
      updateOfflineModeControl();
      setStatusText("Bridge initialization error: " + String(err), true);
      return false;
    } finally {
      initialStateInFlight = false;
    }
  }

  window.x52OnEvent = function (evt) {
    if (!evt) return;
    if (evt.type === "initialState") {
      applyInitialState(evt);
      return;
    }
    if (!initialStateLoaded && hasBridge()) {
      loadInitialState();
    }
    if (evt.type === "status") {
      applyStatus(evt);
    } else if (evt.type === "button") {
      applyStatus(evt);
      handleLiveButtonPress(evt);
    } else if (evt.type === "aircraftChanged") {
      closeConfirmDialog(false);
      if (evt.savedAircraft) savedAircraft = evt.savedAircraft;
      if (evt.aircraftConfig) {
        draftConfig = evt.aircraftConfig;
        highlightedIndex = -1;
        setActiveIdentifyLed(null);
        renderAll(false);
        setStatusText("Switched aircraft to " + (draftConfig.aircraft_name || "None"));
      }
    } else if (evt.type === "windowVisibility") {
      isWindowVisible = Boolean(evt.visible);
      if (!isWindowVisible) {
        closeConfirmDialog(false);
        const hadUnsavedChanges = isAircraftDirty || isGlobalDirty;
        hideAutocomplete();
        activeIdentifyLed = null;
        document.querySelectorAll(".led-card.identifying").forEach((el) => {
          el.classList.remove("identifying");
        });
        if (Array.isArray(evt.savedAircraft)) savedAircraft = evt.savedAircraft;
        if (evt.aircraftConfig) draftConfig = evt.aircraftConfig;
        if (evt.globalSettings) draftGlobal = evt.globalSettings;
        highlightedIndex = -1;
        renderAll(false);
        if (hadUnsavedChanges) {
          setStatusText("Unsaved changes were discarded when the window closed.");
        }
      } else {
        if (Array.isArray(evt.savedAircraft)) savedAircraft = evt.savedAircraft;
        if (evt.aircraftConfig) draftConfig = evt.aircraftConfig;
        if (evt.globalSettings) draftGlobal = evt.globalSettings;
        highlightedIndex = -1;
        renderAll(false);
      }
      updateLivePollSchedule();
    }
  };

  function wireControls() {
    document.querySelectorAll(".tab").forEach((tab) => {
      tab.addEventListener("click", () => activateTab(tab.getAttribute("data-tab")));
    });

    const qrBtn = document.getElementById("about-qr-button");
    if (qrBtn) {
      qrBtn.addEventListener("click", openExternalDonateUrl);
    }
    const donateLink = document.getElementById("about-donate-link");
    if (donateLink) {
      donateLink.addEventListener("click", openExternalDonateUrl);
    }

    populateOffsetSelect(document.getElementById("clock2-offset"));
    populateOffsetSelect(document.getElementById("clock3-offset"));

    document.getElementById("offline-mode-select").addEventListener("change", (e) => {
      if (isControllerConnected) {
        return;
      }
      currentMode = Number(e.target.value) || 1;
      updateOfflineModeControl();
      onModeChanged();
    });

    document.getElementById("btn-add-row").addEventListener("click", () => {
      if (hasBridge() && !initialStateLoaded) {
        loadInitialState();
        return;
      }
      if (!draftConfig.mappings) draftConfig.mappings = [];
      const firstBtn = buttonsMeta.find(isMappableButton);
      draftConfig.mappings.push({
        button: firstBtn ? firstBtn.id : 0,
        mode: currentMode,
        shifted: false,
        description: "",
        type: "command_once",
        target: "",
        value: null,
        min: null,
        max: null,
      });
      highlightedIndex = draftConfig.mappings.length - 1;
      markDirty(true);
      renderMappingsTable(highlightedIndex);
    });

    const confirmModal = document.getElementById("confirm-modal");
    const confirmYes = document.getElementById("confirm-modal-yes");
    const confirmNo = document.getElementById("confirm-modal-no");
    const confirmClose = document.getElementById("confirm-modal-close");
    if (confirmYes) {
      confirmYes.addEventListener("click", () => closeConfirmDialog(true));
    }
    if (confirmNo) {
      confirmNo.addEventListener("click", () => closeConfirmDialog(false));
    }
    if (confirmClose) {
      confirmClose.addEventListener("click", () => closeConfirmDialog(false));
    }
    if (confirmModal) {
      confirmModal.addEventListener("click", (e) => {
        if (e.target === confirmModal) {
          closeConfirmDialog(false);
        }
      });
    }
    const moveModeModal = document.getElementById("move-mode-modal");
    const moveModeOpt1 = document.getElementById("move-mode-modal-opt1");
    const moveModeOpt2 = document.getElementById("move-mode-modal-opt2");
    const moveModeCancel = document.getElementById("move-mode-modal-cancel");
    const moveModeClose = document.getElementById("move-mode-modal-close");
    [moveModeOpt1, moveModeOpt2].forEach((btn) => {
      if (btn) {
        btn.addEventListener("click", () => {
          const targetMode = Number(btn.dataset.targetMode);
          closeMoveModeDialog(Number.isFinite(targetMode) ? targetMode : null);
        });
      }
    });
    if (moveModeCancel) {
      moveModeCancel.addEventListener("click", () => closeMoveModeDialog(null));
    }
    if (moveModeClose) {
      moveModeClose.addEventListener("click", () => closeMoveModeDialog(null));
    }
    if (moveModeModal) {
      moveModeModal.addEventListener("click", (e) => {
        if (e.target === moveModeModal) {
          closeMoveModeDialog(null);
        }
      });
    }
    document.addEventListener("keydown", (e) => {
      if (e.key === "Escape" && isConfirmDialogOpen()) {
        e.preventDefault();
        closeConfirmDialog(false);
      } else if (e.key === "Escape" && isMoveModeDialogOpen()) {
        e.preventDefault();
        closeMoveModeDialog(null);
      }
    });

    document.getElementById("btn-copy-from").addEventListener("click", async () => {
      const copySelect = document.getElementById("copy-source");
      const srcPath = copySelect.value;
      const includeLighting = document.getElementById("copy-include-lighting").checked;
      if (!srcPath || !hasBridge()) return;
      hideAutocomplete();

      const selectedOption = copySelect.options[copySelect.selectedIndex];
      const sourceLabel = selectedOption ? selectedOption.textContent : srcPath;
      const scopeText = includeLighting
        ? "button mappings, mode commands, and MFD/LED settings"
        : "button mappings and mode commands";
      const confirmed = await showConfirmDialog({
        title: "Overwrite Configuration?",
        message: "Copying from \"" + sourceLabel + "\" will overwrite your current " +
          scopeText + " for this aircraft. Are you sure you want to continue?",
      });
      if (!confirmed) {
        return;
      }

      try {
        const res = await window.xplane.copyFromAircraft({
          sourceRelativePath: srcPath,
          includeLighting,
        });
        if (res && res.ok && res.aircraftConfig) {
          if (includeLighting) {
            draftConfig = res.aircraftConfig;
          } else {
            draftConfig = {
              ...res.aircraftConfig,
              mfd: draftConfig.mfd,
              leds: draftConfig.leds,
            };
          }
          highlightedIndex = -1;
          renderAll(true);
          if (includeLighting) scheduleHardwarePreview();
          setStatusText("Copied mappings into draft. Click Save to keep or Discard to revert.");
        } else {
          setStatusText("Copy failed: " + ((res && res.error) || "unknown error"), true);
        }
      } catch (err) {
        setStatusText("Copy error: " + String(err), true);
      }
    });

    const modeDescEl = document.getElementById("mode-description");
    if (modeDescEl) {
      modeDescEl.addEventListener("input", () => {
        getModeActions(currentMode).description = modeDescEl.value;
        markDirty(true);
      });
    }

    const wireModeCommandInput = (elId, fieldKey) => {
      const el = document.getElementById(elId);
      if (!el) return;
      el.addEventListener("input", () => {
        getModeActions(currentMode)[fieldKey] = el.value;
        markDirty(true);
        triggerCommandAutocomplete(el, (picked) => {
          getModeActions(currentMode)[fieldKey] = picked.path;
          el.value = picked.path;
          markDirty(true);
        });
      });
      attachAutocompleteHandlers(el, () => triggerCommandAutocomplete(el, (picked) => {
        getModeActions(currentMode)[fieldKey] = picked.path;
        el.value = picked.path;
        markDirty(true);
      }));
    };
    wireModeCommandInput("mode-enter-command", "enter_command");
    wireModeCommandInput("mode-leave-command", "leave_command");

    const mfdSlider = document.getElementById("mfd-brightness");
    mfdSlider.addEventListener("input", () => {
      const val = Number(mfdSlider.value);
      document.getElementById("mfd-brightness-val").textContent = String(val);
      if (!draftConfig.mfd) draftConfig.mfd = {};
      draftConfig.mfd.brightness = val;
      markDirty(true);
      scheduleHardwarePreview();
    });

    const ledSlider = document.getElementById("led-brightness");
    ledSlider.addEventListener("input", () => {
      const val = Number(ledSlider.value);
      document.getElementById("led-brightness-val").textContent = String(val);
      ensureLedsObject().brightness = val;
      setActiveIdentifyLed(null);
      markDirty(true);
      scheduleHardwarePreview();
    });

    const bindGlobalChange = (elId, updater) => {
      document.getElementById(elId).addEventListener("change", (e) => {
        updater(e.target);
        markDirty(true, "global");
        scheduleHardwarePreview();
      });
    };

    bindGlobalChange("button-info-enabled", (el) => {
      if (!draftGlobal.button_info) draftGlobal.button_info = {};
      draftGlobal.button_info.enabled = el.checked;
    });
    bindGlobalChange("button-info-latched", (el) => {
      if (!draftGlobal.button_info) draftGlobal.button_info = {};
      draftGlobal.button_info.latched = el.checked;
    });
    bindGlobalChange("clock-source", (el) => { draftGlobal.clock.source = el.value; });
    bindGlobalChange("date-format", (el) => { draftGlobal.clock.date_format = el.value; });
    bindGlobalChange("clock1-24h", (el) => { draftGlobal.clock.clock1_24h = el.checked; });
    bindGlobalChange("clock2-offset", (el) => {
      if (!draftGlobal.clock) draftGlobal.clock = {};
      if (el.value === "simulator_local") {
        draftGlobal.clock.clock2_mode = "simulator_local";
      } else {
        draftGlobal.clock.clock2_mode = "fixed";
        draftGlobal.clock.clock2_offset_minutes = Number(el.value);
      }
    });
    bindGlobalChange("clock2-24h", (el) => { draftGlobal.clock.clock2_24h = el.checked; });
    bindGlobalChange("clock3-offset", (el) => {
      if (!draftGlobal.clock) draftGlobal.clock = {};
      if (el.value === "simulator_local") {
        draftGlobal.clock.clock3_mode = "simulator_local";
      } else {
        draftGlobal.clock.clock3_mode = "fixed";
        draftGlobal.clock.clock3_offset_minutes = Number(el.value);
      }
    });
    bindGlobalChange("clock3-24h", (el) => { draftGlobal.clock.clock3_24h = el.checked; });

    document.getElementById("mouse-enabled").addEventListener("change", (e) => {
      ensureMouseObject().enabled = e.target.checked;
      renderMfdAndGlobal();
      renderMappingsTable();
      markDirty(true, "global");
      scheduleHardwarePreview();
    });

    const mouseSpeedSlider = document.getElementById("mouse-speed");
    mouseSpeedSlider.addEventListener("input", () => {
      const val = Number(mouseSpeedSlider.value);
      document.getElementById("mouse-speed-val").textContent = String(val);
      ensureMouseObject().speed = val;
      markDirty(true, "global");
      scheduleHardwarePreview();
    });

    const mouseDeadzoneSlider = document.getElementById("mouse-deadzone");
    mouseDeadzoneSlider.addEventListener("input", () => {
      const val = Number(mouseDeadzoneSlider.value);
      document.getElementById("mouse-deadzone-val").textContent = String(val);
      ensureMouseObject().deadzone = val;
      markDirty(true, "global");
      scheduleHardwarePreview();
    });

    bindGlobalChange("mouse-rotation", (el) => { ensureMouseObject().rotation_degrees = Number(el.value) || 0; });
    bindGlobalChange("mouse-invert-x", (el) => { ensureMouseObject().invert_x = el.checked; });
    bindGlobalChange("mouse-invert-y", (el) => { ensureMouseObject().invert_y = el.checked; });
    bindGlobalChange("mouse-invert-scroll", (el) => { ensureMouseObject().invert_scroll = el.checked; });

    document.getElementById("mouse-scroll-right-click").addEventListener("change", (e) => {
      ensureMouseObject().scroll_click_right_click = e.target.checked;
      renderMappingsTable();
      markDirty(true, "global");
      scheduleHardwarePreview();
    });

    document.getElementById("tab-leds").addEventListener("mousedown", (e) => {
      if (!e.target.closest(".led-card") && expandedLeds.size === 0) {
        setActiveIdentifyLed(null);
      }
    });

    document.getElementById("btn-save").addEventListener("click", async () => {
      if (hasBridge() && !initialStateLoaded) {
        setStatusText("Cannot save before initial configuration has loaded.", true);
        return;
      }
      if (isAircraftDirty) {
        const validation = validateDraftForSave();
        if (!validation.ok) {
          activateTab("buttons");
          highlightedIndex = validation.rowIndex;
          let msg = validation.message;
          if (typeof validation.mode === "number" && validation.mode !== currentMode) {
            if (!isControllerConnected) {
              currentMode = validation.mode;
              updateOfflineModeControl();
              renderModes();
              renderLeds();
            } else {
              msg += " Switch the controller to Mode " + validation.mode + " to fix it.";
            }
          }
          renderMappingsTable();
          setValidationBanner(msg);
          setStatusText(msg, true);
          return;
        }
      }
      setValidationBanner("");
      if (!hasBridge()) {
        markDirty(false);
        setStatusText("Saved (preview mode)");
        return;
      }
      const savePayload = {};
      if (isAircraftDirty) {
        savePayload.aircraftConfig = draftConfig;
      }
      if (isGlobalDirty) {
        savePayload.globalSettings = draftGlobal;
      }
      try {
        const res = await window.xplane.saveConfig(savePayload);
        if (res && res.ok) {
          if (res.aircraftConfig) draftConfig = res.aircraftConfig;
          if (res.globalSettings) draftGlobal = res.globalSettings;
          if (res.savedAircraft) savedAircraft = res.savedAircraft;
          setActiveIdentifyLed(null);
          renderAll(false);
          setStatusText("Configuration saved.");
        } else {
          setStatusText("Save failed: " + ((res && res.error) || "unknown error"), true);
        }
      } catch (err) {
        setStatusText("Save error: " + String(err), true);
      }
    });

    document.getElementById("btn-discard").addEventListener("click", async () => {
      if (!hasBridge()) {
        markDirty(false);
        return;
      }
      try {
        const res = await window.xplane.discardConfig({});
        if (res && res.ok) {
          if (res.aircraftConfig) draftConfig = res.aircraftConfig;
          if (res.globalSettings) draftGlobal = res.globalSettings;
          highlightedIndex = -1;
          setActiveIdentifyLed(null);
          renderAll(false);
          setStatusText("Changes discarded and hardware reverted.");
        }
      } catch (err) {
        setStatusText("Discard error: " + String(err));
      }
    });

    const acPopup = document.getElementById("autocomplete-popup");
    acPopup.addEventListener("mousedown", () => {
      if (!acPopup.classList.contains("hidden")) {
        acPointerInPopup = true;
      }
    });

    window.addEventListener("mouseup", () => {
      if (!acPointerInPopup) {
        return;
      }
      acPointerInPopup = false;
      if (!acPopup.classList.contains("hidden") && acActiveInput && acActiveInput.isConnected) {
        acActiveInput.focus();
      }
    });

    document.addEventListener("mousedown", (e) => {
      if (acPopup.classList.contains("hidden")) {
        return;
      }
      if (!acPopup.contains(e.target) && e.target !== acActiveInput) {
        hideAutocomplete();
      }
    });

    window.addEventListener("scroll", (e) => {
      if (e.target === acPopup || (e.target instanceof Node && acPopup.contains(e.target))) {
        return;
      }
      hideAutocomplete();
    }, true);

    window.addEventListener("resize", hideAutocomplete);
  }

  async function init() {
    wireControls();
    if (hasBridge()) {
      await loadInitialState();
      return;
    }

    updateOfflineModeControl();
    renderAll(false);
    setStatusText("Standalone preview mode (no X-Plane host bridge)");
    window.addEventListener("load", () => {
      if (!initialStateLoaded && hasBridge()) {
        loadInitialState();
      }
    }, { once: true });
  }

  init();
})();
