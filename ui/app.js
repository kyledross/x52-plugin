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
    { id: 1, name: "Fire", modifier: false },
    { id: 2, name: "Button A", modifier: false },
    { id: 3, name: "Button B", modifier: false },
    { id: 4, name: "Button C", modifier: false },
    { id: 6, name: "Button D", modifier: false },
    { id: 7, name: "Button E", modifier: false },
    { id: 8, name: "Toggle T1 (Up)", modifier: false },
    { id: 9, name: "Toggle T2 (Down)", modifier: false },
    { id: 10, name: "Toggle T3 (Up)", modifier: false },
    { id: 11, name: "Toggle T4 (Down)", modifier: false },
    { id: 12, name: "Toggle T5 (Up)", modifier: false },
    { id: 13, name: "Toggle T6 (Down)", modifier: false },
    { id: 14, name: "Trigger Stage 2", modifier: false },
  ];

  const FALLBACK_LEDS = [
    { key: "fire", label: "Fire (Cover)", singleColor: true },
    { key: "fire_a", label: "Fire A", singleColor: false },
    { key: "fire_b", label: "Fire B", singleColor: false },
    { key: "pov_2", label: "POV 2", singleColor: false },
    { key: "fire_d", label: "Fire D", singleColor: false },
    { key: "fire_e", label: "Fire E", singleColor: false },
    { key: "clutch", label: "Clutch (i)", singleColor: false },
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

  let buttonsMeta = FALLBACK_BUTTONS;
  let ledsMeta = FALLBACK_LEDS;
  let savedAircraft = [];
  let draftConfig = {
    schema_version: 1,
    aircraft_relative_path: "",
    aircraft_name: "",
    mfd: { brightness: 100 },
    leds: { brightness: 100, states: {} },
    mappings: [],
  };
  let draftGlobal = {
    schema_version: 1,
    clutch: { enabled: true, latched: false },
    clock: {
      source: "system",
      clock1_24h: true,
      clock2_offset_minutes: 0,
      clock2_24h: true,
      clock3_offset_minutes: 0,
      clock3_24h: true,
      date_format: "MMDDYY",
    },
  };
  let isDirty = false;
  let highlightedIndex = -1;
  let previewTimer = null;
  let acTimer = null;
  let acActiveInput = null;
  let acActiveIndex = -1;
  let acPointerInPopup = false;
  let acItems = [];
  let acOnPick = null;

  const hasBridge = () => Boolean(window.xplane && typeof window.xplane.getInitialState === "function");

  function setStatusText(text) {
    const el = document.getElementById("bridge-status");
    if (el) {
      el.textContent = text;
    }
  }

  function markDirty(dirty) {
    isDirty = dirty;
    document.getElementById("btn-save").disabled = !dirty;
    document.getElementById("btn-discard").disabled = !dirty;
    document.getElementById("dirty-badge").classList.toggle("hidden", !dirty);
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
    if (connBadge) {
      connBadge.textContent = status.connected ? "Controller: Connected" : "Controller: Disconnected";
      connBadge.className = "badge " + (status.connected ? "connected" : "disconnected");
    }
    if (modeBadge && typeof status.mode === "number") {
      modeBadge.textContent = "Mode " + status.mode;
    }
    if (shiftBadge) {
      shiftBadge.textContent = status.shifted ? "Shift: On" : "Shift: Off";
      shiftBadge.className = status.shifted ? "pill" : "pill muted";
    }
  }

  function populateOffsetSelect(selectEl) {
    selectEl.innerHTML = "";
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
  }

  function renderMfdAndGlobal() {
    const mfdBri = (draftConfig.mfd && typeof draftConfig.mfd.brightness === "number")
      ? draftConfig.mfd.brightness : 100;
    document.getElementById("mfd-brightness").value = String(mfdBri);
    document.getElementById("mfd-brightness-val").textContent = String(mfdBri);

    const clutch = draftGlobal.clutch || {};
    document.getElementById("clutch-enabled").checked = clutch.enabled !== false;
    document.getElementById("clutch-latched").checked = Boolean(clutch.latched);

    const clk = draftGlobal.clock || {};
    document.getElementById("clock-source").value = clk.source || "system";
    document.getElementById("date-format").value = clk.date_format || "MMDDYY";
    document.getElementById("clock1-24h").checked = clk.clock1_24h !== false;
    document.getElementById("clock2-offset").value = String(clk.clock2_offset_minutes || 0);
    document.getElementById("clock2-24h").checked = clk.clock2_24h !== false;
    document.getElementById("clock3-offset").value = String(clk.clock3_offset_minutes || 0);
    document.getElementById("clock3-24h").checked = clk.clock3_24h !== false;
  }

  function renderLeds() {
    const ledBri = (draftConfig.leds && typeof draftConfig.leds.brightness === "number")
      ? draftConfig.leds.brightness : 100;
    document.getElementById("led-brightness").value = String(ledBri);
    document.getElementById("led-brightness-val").textContent = String(ledBri);

    const states = (draftConfig.leds && draftConfig.leds.states) || {};
    const grid = document.getElementById("led-grid");
    grid.innerHTML = "";

    ledsMeta.forEach((led) => {
      const card = document.createElement("div");
      card.className = "led-card";

      const left = document.createElement("div");
      left.className = "led-label-group";

      const currentVal = states[led.key] || (led.singleColor ? "on" : "green");
      const dot = document.createElement("span");
      dot.className = "led-dot " + currentVal;

      const label = document.createElement("span");
      label.textContent = led.label;
      left.appendChild(dot);
      left.appendChild(label);

      const sel = document.createElement("select");
      const options = led.singleColor
        ? [["off", "Off"], ["on", "On"]]
        : [["off", "Off"], ["red", "Red"], ["amber", "Amber"], ["green", "Green"]];

      options.forEach(([val, text]) => {
        const opt = document.createElement("option");
        opt.value = val;
        opt.textContent = text;
        sel.appendChild(opt);
      });
      sel.value = currentVal;

      sel.addEventListener("change", () => {
        if (!draftConfig.leds) draftConfig.leds = { brightness: 100, states: {} };
        if (!draftConfig.leds.states) draftConfig.leds.states = {};
        draftConfig.leds.states[led.key] = sel.value;
        dot.className = "led-dot " + sel.value;
        markDirty(true);
        scheduleHardwarePreview();
      });

      card.appendChild(left);
      card.appendChild(sel);
      grid.appendChild(card);
    });
  }

  function scheduleHardwarePreview() {
    if (!hasBridge() || typeof window.xplane.previewHardware !== "function") {
      return;
    }
    if (previewTimer) clearTimeout(previewTimer);
    previewTimer = setTimeout(() => {
      window.xplane.previewHardware({
        mfdBrightness: draftConfig.mfd ? draftConfig.mfd.brightness : 100,
        ledBrightness: draftConfig.leds ? draftConfig.leds.brightness : 100,
        leds: draftConfig.leds ? draftConfig.leds.states : {},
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

    const rect = inputEl.getBoundingClientRect();
    const popupWidth = Math.max(rect.width, 360);
    const left = Math.max(8, Math.min(rect.left, window.innerWidth - popupWidth - 8));
    popup.style.width = popupWidth + "px";
    popup.style.left = left + "px";

    const popupHeight = Math.min(popup.scrollHeight || 250, 250);
    const spaceBelow = window.innerHeight - rect.bottom;
    const top = (spaceBelow < 160 && rect.top > spaceBelow)
      ? Math.max(8, rect.top - popupHeight - 2)
      : (rect.bottom + 2);
    popup.style.top = top + "px";
    popup.scrollTop = 0;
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

    const filterMode = document.getElementById("filter-mode").value;
    const dupes = duplicateKeySet();
    const mappableButtons = buttonsMeta.filter((b) => !b.modifier);
    let highlightedRowEl = null;

    (draftConfig.mappings || []).forEach((row, idx) => {
      if (filterMode !== "all" && String(row.mode) !== filterMode) {
        return;
      }

      const tr = document.createElement("tr");
      const rowKey = row.button + "|" + row.mode + "|" + (row.shifted ? "1" : "0");
      if (idx === highlightedIndex) tr.classList.add("highlighted");
      if (dupes.has(rowKey)) tr.classList.add("duplicate-row");

      // Button
      const tdBtn = document.createElement("td");
      const selBtn = document.createElement("select");
      mappableButtons.forEach((b) => {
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

      // Mode
      const tdMode = document.createElement("td");
      const selMode = document.createElement("select");
      [1, 2, 3].forEach((m) => {
        const opt = document.createElement("option");
        opt.value = String(m);
        opt.textContent = "Mode " + m;
        selMode.appendChild(opt);
      });
      selMode.value = String(row.mode);
      selMode.addEventListener("change", () => {
        row.mode = Number(selMode.value);
        markDirty(true);
        renderMappingsTable();
      });
      tdMode.appendChild(selMode);
      tr.appendChild(tdMode);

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
      inpDesc.maxLength = 16;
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
      inpTarget.addEventListener("focus", () => {
        const popup = document.getElementById("autocomplete-popup");
        if (acActiveInput === inpTarget && !popup.classList.contains("hidden")) {
          return;
        }
        triggerAutocompleteSearch(inpTarget, row);
      });
      inpTarget.addEventListener("click", () => {
        const popup = document.getElementById("autocomplete-popup");
        if (popup.classList.contains("hidden")) {
          triggerAutocompleteSearch(inpTarget, row);
        }
      });
      inpTarget.addEventListener("keydown", (e) => {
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
      inpTarget.addEventListener("blur", () => {
        setTimeout(() => {
          if (!acPointerInPopup && acActiveInput === inpTarget && document.activeElement !== inpTarget) {
            hideAutocomplete();
          }
        }, 0);
      });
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
      inpMin.addEventListener("input", () => {
        row.min = parseOptionalNumber(inpMin.value);
        markDirty(true);
      });
      tdMin.appendChild(inpMin);
      tr.appendChild(tdMin);

      const tdMax = document.createElement("td");
      const inpMax = document.createElement("input");
      inpMax.type = "number";
      inpMax.step = "any";
      inpMax.value = row.max !== null && row.max !== undefined ? String(row.max) : "";
      inpMax.disabled = !isAdjustBehavior(row.type);
      inpMax.addEventListener("input", () => {
        row.max = parseOptionalNumber(inpMax.value);
        markDirty(true);
      });
      tdMax.appendChild(inpMax);
      tr.appendChild(tdMax);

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
        markDirty(true);
      });

      // Delete
      const tdDel = document.createElement("td");
      const btnDel = document.createElement("button");
      btnDel.className = "btn danger-icon";
      btnDel.title = "Delete mapping";
      btnDel.textContent = "X";
      btnDel.addEventListener("click", () => {
        draftConfig.mappings.splice(idx, 1);
        if (highlightedIndex === idx) highlightedIndex = -1;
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

    if (highlightedRowEl) {
      highlightedRowEl.scrollIntoView({ block: "nearest", behavior: "smooth" });
    }
  }

  function handleLiveButtonPress(evt) {
    const banner = document.getElementById("last-event");
    if (banner && evt.pressed) {
      banner.textContent =
        "Pressed Button " + evt.button + " (" + evt.buttonName + ") — Mode " +
        evt.mode + ", Shifted: " + (evt.shifted ? "True" : "False");
    }
    if (!evt.pressed || evt.modifier) {
      return;
    }

    // Switch to Buttons tab if user presses a physical button while on another tab.
    activateTab("buttons");

    const filterEl = document.getElementById("filter-mode");
    if (filterEl.value !== "all" && filterEl.value !== String(evt.mode)) {
      filterEl.value = "all";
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

  function activateTab(tabName) {
    document.querySelectorAll(".tab").forEach((t) => {
      t.classList.toggle("active", t.getAttribute("data-tab") === tabName);
    });
    document.querySelectorAll(".tab-panel").forEach((p) => {
      p.classList.toggle("active", p.id === "tab-" + tabName);
    });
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
    renderLeds();
    renderMappingsTable();
  }

  window.x52OnEvent = function (evt) {
    if (!evt) return;
    if (evt.type === "status") {
      applyStatus(evt);
    } else if (evt.type === "button") {
      applyStatus(evt);
      handleLiveButtonPress(evt);
    } else if (evt.type === "aircraftChanged") {
      if (evt.savedAircraft) savedAircraft = evt.savedAircraft;
      if (evt.aircraftConfig) {
        draftConfig = evt.aircraftConfig;
        highlightedIndex = -1;
        renderAll(false);
        setStatusText("Switched aircraft to " + (draftConfig.aircraft_name || "None"));
      }
    }
  };

  function wireControls() {
    document.querySelectorAll(".tab").forEach((tab) => {
      tab.addEventListener("click", () => activateTab(tab.getAttribute("data-tab")));
    });

    populateOffsetSelect(document.getElementById("clock2-offset"));
    populateOffsetSelect(document.getElementById("clock3-offset"));

    document.getElementById("filter-mode").addEventListener("change", () => renderMappingsTable());

    document.getElementById("btn-add-row").addEventListener("click", () => {
      if (!draftConfig.mappings) draftConfig.mappings = [];
      const firstBtn = buttonsMeta.find((b) => !b.modifier);
      draftConfig.mappings.push({
        button: firstBtn ? firstBtn.id : 0,
        mode: 1,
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

    document.getElementById("btn-copy-from").addEventListener("click", async () => {
      const srcPath = document.getElementById("copy-source").value;
      const includeLighting = document.getElementById("copy-include-lighting").checked;
      if (!srcPath || !hasBridge()) return;
      try {
        const res = await window.xplane.copyFromAircraft({
          sourceRelativePath: srcPath,
          includeLighting,
        });
        if (res && res.ok && res.aircraftConfig) {
          draftConfig = res.aircraftConfig;
          highlightedIndex = -1;
          renderAll(true);
          if (includeLighting) scheduleHardwarePreview();
          setStatusText("Copied mappings into draft. Click Save to keep or Discard to revert.");
        } else {
          setStatusText("Copy failed: " + ((res && res.error) || "unknown error"));
        }
      } catch (err) {
        setStatusText("Copy error: " + String(err));
      }
    });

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
      if (!draftConfig.leds) draftConfig.leds = { states: {} };
      draftConfig.leds.brightness = val;
      markDirty(true);
      scheduleHardwarePreview();
    });

    const bindGlobalChange = (elId, updater) => {
      document.getElementById(elId).addEventListener("change", (e) => {
        updater(e.target);
        markDirty(true);
        scheduleHardwarePreview();
      });
    };

    bindGlobalChange("clutch-enabled", (el) => { draftGlobal.clutch.enabled = el.checked; });
    bindGlobalChange("clutch-latched", (el) => { draftGlobal.clutch.latched = el.checked; });
    bindGlobalChange("clock-source", (el) => { draftGlobal.clock.source = el.value; });
    bindGlobalChange("date-format", (el) => { draftGlobal.clock.date_format = el.value; });
    bindGlobalChange("clock1-24h", (el) => { draftGlobal.clock.clock1_24h = el.checked; });
    bindGlobalChange("clock2-offset", (el) => { draftGlobal.clock.clock2_offset_minutes = Number(el.value); });
    bindGlobalChange("clock2-24h", (el) => { draftGlobal.clock.clock2_24h = el.checked; });
    bindGlobalChange("clock3-offset", (el) => { draftGlobal.clock.clock3_offset_minutes = Number(el.value); });
    bindGlobalChange("clock3-24h", (el) => { draftGlobal.clock.clock3_24h = el.checked; });

    document.getElementById("btn-save").addEventListener("click", async () => {
      if (!hasBridge()) {
        markDirty(false);
        setStatusText("Saved (preview mode)");
        return;
      }
      try {
        const res = await window.xplane.saveConfig({
          aircraftConfig: draftConfig,
          globalSettings: draftGlobal,
        });
        if (res && res.ok) {
          if (res.aircraftConfig) draftConfig = res.aircraftConfig;
          if (res.globalSettings) draftGlobal = res.globalSettings;
          if (res.savedAircraft) savedAircraft = res.savedAircraft;
          renderAll(false);
          setStatusText("Configuration saved.");
        } else {
          setStatusText("Save failed: " + ((res && res.error) || "unknown error"));
        }
      } catch (err) {
        setStatusText("Save error: " + String(err));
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
  }

  async function init() {
    wireControls();
    if (!hasBridge()) {
      renderAll(false);
      setStatusText("Standalone preview mode (no X-Plane host bridge)");
      return;
    }

    try {
      const state = await window.xplane.getInitialState({});
      if (state) {
        if (Array.isArray(state.buttons)) buttonsMeta = state.buttons;
        if (Array.isArray(state.leds)) ledsMeta = state.leds;
        if (Array.isArray(state.savedAircraft)) savedAircraft = state.savedAircraft;
        if (state.aircraftConfig) draftConfig = state.aircraftConfig;
        if (state.globalSettings) draftGlobal = state.globalSettings;
        applyStatus(state);
        renderAll(false);
        const stats = state.catalogStats || {};
        setStatusText(
          "Ready — " + (stats.commands || 0) + " commands, " + (stats.dataRefs || 0) + " datarefs indexed"
        );
      }
    } catch (err) {
      setStatusText("Bridge initialization error: " + String(err));
    }
  }

  init();
})();
