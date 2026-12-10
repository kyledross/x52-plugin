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

#include "engine/MfdPresenter.h"

#include <algorithm>
#include <cmath>

namespace x52::engine {

namespace {

constexpr double kScrollStartPauseSec = 1.0;
constexpr double kScrollCharsPerSec = 3.0;
constexpr double kScrollStepIntervalSec = 1.0 / kScrollCharsPerSec;
constexpr double kScrollEndPauseSec = 2.0;
constexpr double kTimeEpsilon = 1e-6;
constexpr double kActionMinDisplaySec = 4.0;

double ScrollCycleDurationSec(std::size_t textLength) {
    if (textLength <= kMfdLineChars) {
        return 0.0;
    }
    const std::size_t maxOffset = textLength - kMfdLineChars;
    const double scrollPhaseSec =
        static_cast<double>(maxOffset - 1) * kScrollStepIntervalSec;
    return kScrollStartPauseSec + scrollPhaseSec + kScrollEndPauseSec;
}

bool ClockEquals(const X52ClockConfig& a, const X52ClockConfig& b) {
    return a.clock1Hour == b.clock1Hour &&
           a.clock1Minute == b.clock1Minute &&
           a.clock1Is24h == b.clock1Is24h &&
           a.clock2OffsetMinutes == b.clock2OffsetMinutes &&
           a.clock2Is24h == b.clock2Is24h &&
           a.clock3OffsetMinutes == b.clock3OffsetMinutes &&
           a.clock3Is24h == b.clock3Is24h;
}

bool DateEquals(const X52DateConfig& a, const X52DateConfig& b) {
    return a.year2Digit == b.year2Digit &&
           a.month == b.month &&
           a.day == b.day &&
           a.format == b.format;
}

int ComputeOffsetMinutesFromSecondsDiff(double diffSec) {
    double wrapped = std::fmod(diffSec, 86400.0);
    if (wrapped > 43200.0) {
        wrapped -= 86400.0;
    } else if (wrapped <= -43200.0) {
        wrapped += 86400.0;
    }
    int minutes = static_cast<int>(std::lround(wrapped / 60.0));
    if (minutes == -720) {
        minutes = 720;
    }
    return minutes;
}

int NormalizeOffsetMinutes(int diffMinutes) {
    int wrapped = diffMinutes % 1440;
    if (wrapped > 720) {
        wrapped -= 1440;
    } else if (wrapped <= -720) {
        wrapped += 1440;
    }
    return wrapped;
}

} // namespace

MfdPresenter::MfdPresenter(IX52Device& device)
    : m_device(device) {}

std::string MfdPresenter::SanitizeFullLine(std::string_view text) {
    return SanitizeMfdText(text, std::string::npos);
}

std::string MfdPresenter::CenterLine(std::string_view text) {
    const std::string clean = SanitizeMfdText(text, kMfdLineChars);
    if (clean.size() >= kMfdLineChars) {
        return clean;
    }
    const std::size_t padLeft = (kMfdLineChars - clean.size()) / 2;
    std::string centered;
    centered.reserve(padLeft + clean.size());
    centered.append(padLeft, ' ');
    centered.append(clean);
    return centered;
}

std::string MfdPresenter::VisibleWindow(const LineScrollState& line) {
    if (line.fullText.size() <= kMfdLineChars) {
        return line.fullText;
    }
    return line.fullText.substr(line.offset, kMfdLineChars);
}

void MfdPresenter::ApplyAircraftLighting(const aircraft::AircraftConfig& config, int mode) {
    m_device.SetMfdBrightness(config.mfdBrightness);
    m_device.SetLedBrightness(config.ledBrightness);
    const auto& modeStates = config.LedMode(mode).states;
    for (std::size_t i = 0; i < kLedCount; ++i) {
        m_device.SetLedColor(static_cast<X52LedId>(i), modeStates[i]);
    }
}

void MfdPresenter::ApplyShutdownState() {
    m_aircraftActive = false;
    m_buttonInfoActive = false;
    m_action = ActiveActionState{};
    m_ifr1Message.clear();
    m_device.SetMfdBrightness(0);
    m_device.SetLedBrightness(0);
    for (std::size_t i = 0; i < kLedCount; ++i) {
        m_device.SetLedColor(static_cast<X52LedId>(i), X52LedColor::Off);
    }
    m_device.SetShiftIndicator(false);
    m_device.SetBlinkIndicator(false);
    SetLine(0, CenterLine("X52 Professional"));
    SetLine(1, CenterLine("Space/Flight"));
    SetLine(2, CenterLine("H.O.T.A.S."));
}

void MfdPresenter::ShowAction(std::string_view description,
                              std::optional<int> heldButton) {
    if (description.empty()) {
        ClearAction();
        return;
    }
    const std::size_t sanitizedLen = SanitizeFullLine(description).size();
    const double minDisplaySec =
        std::max(kActionMinDisplaySec, ScrollCycleDurationSec(sanitizedLen));
    m_action = ActiveActionState{
        std::string(description), heldButton, 0.0, minDisplaySec, true};
    if (m_aircraftActive) {
        SetLine(1, m_action.text);
    }
}

void MfdPresenter::ShowIfr1Message(std::string_view message) {
    if (message.empty()) {
        m_ifr1Message.clear();
    } else {
        m_ifr1Message = "IFR-1: ";
        m_ifr1Message.append(message);
    }
    if (m_aircraftActive && !m_buttonInfoActive) {
        SetLine(2, m_ifr1Message);
    }
}

void MfdPresenter::NotifyButtonReleased(int buttonId) {
    if (!m_action.active || !m_action.heldButton.has_value() || *m_action.heldButton != buttonId) {
        return;
    }
    m_action.heldButton.reset();
    if (m_action.elapsedSec + kTimeEpsilon >= m_action.minDisplaySec) {
        ClearAction();
    }
}

void MfdPresenter::ReleaseHeldButton() {
    if (!m_action.active || !m_action.heldButton.has_value()) {
        return;
    }
    m_action.heldButton.reset();
    if (m_action.elapsedSec + kTimeEpsilon >= m_action.minDisplaySec) {
        ClearAction();
    }
}

void MfdPresenter::ClearAction() {
    const bool wasActive = m_action.active;
    m_action = ActiveActionState{};
    if (wasActive && m_aircraftActive) {
        SetLine(1, "");
    }
}

void MfdPresenter::SetLine(uint8_t lineIndex, std::string_view text) {
    if (lineIndex >= kMfdLines) {
        return;
    }
    LineScrollState& line = m_lines[lineIndex];
    std::string sanitized = SanitizeFullLine(text);
    if (line.fullText != sanitized) {
        line.fullText = std::move(sanitized);
        line.offset = 0;
        line.cycleElapsedSec = 0.0;
    }
    m_device.SetMfdLine(lineIndex, VisibleWindow(line));
}

void MfdPresenter::Update(float elapsedSec) {
    if (!std::isfinite(elapsedSec) || elapsedSec <= 0.0f) {
        return;
    }

    if (m_aircraftActive && m_action.active) {
        m_action.elapsedSec += static_cast<double>(elapsedSec);
        if (!m_action.heldButton.has_value() &&
            m_action.elapsedSec + kTimeEpsilon >= m_action.minDisplaySec) {
            ClearAction();
        }
    }

    for (uint8_t i = 0; i < kMfdLines; ++i) {
        LineScrollState& line = m_lines[i];
        if (line.fullText.size() <= kMfdLineChars) {
            continue;
        }

        const std::size_t maxOffset = line.fullText.size() - kMfdLineChars;
        const double cycleSec = ScrollCycleDurationSec(line.fullText.size());

        line.cycleElapsedSec += static_cast<double>(elapsedSec);
        if (line.cycleElapsedSec >= cycleSec) {
            line.cycleElapsedSec = std::fmod(line.cycleElapsedSec, cycleSec);
        }
        if (line.cycleElapsedSec + kTimeEpsilon >= cycleSec) {
            line.cycleElapsedSec = 0.0;
        }

        std::size_t nextOffset = 0;
        if (line.cycleElapsedSec + kTimeEpsilon >= kScrollStartPauseSec) {
            const double afterStart =
                line.cycleElapsedSec + kTimeEpsilon - kScrollStartPauseSec;
            const auto steps = static_cast<std::size_t>(
                std::floor(afterStart / kScrollStepIntervalSec));
            nextOffset = std::min(maxOffset, std::size_t{1} + steps);
        }

        if (nextOffset != line.offset) {
            line.offset = nextOffset;
            m_device.SetMfdLine(i, VisibleWindow(line));
        }
    }
}

void MfdPresenter::UpdateDisplay(bool shifted,
                                 bool buttonInfoActive,
                                 bool aircraftActive,
                                 std::string_view modeDescription) {
    if (!aircraftActive) {
        m_aircraftActive = false;
        m_buttonInfoActive = false;
        m_action = ActiveActionState{};
        m_ifr1Message.clear();
        SetLine(0, "X52 Pro Config");
        SetLine(1, "Copyright 2026");
        SetLine(2, "Kyle D. Ross");
    } else {
        m_aircraftActive = true;
        m_buttonInfoActive = buttonInfoActive;
        SetLine(0, modeDescription);
        SetLine(1, m_action.active ? m_action.text : "");
        SetLine(2, buttonInfoActive ? "[Button Info]" : m_ifr1Message);
    }
    m_device.SetShiftIndicator(shifted);
    m_device.SetBlinkIndicator(buttonInfoActive);
}

void MfdPresenter::SyncClockAndDate(const aircraft::GlobalSettings& settings,
                                    xp::IXPlaneApi& xplane,
                                    std::time_t nowUtc,
                                    bool force) {
    std::tm utcTm{};
    gmtime_r(&nowUtc, &utcTm);

    X52ClockConfig clockCfg{};
    clockCfg.clock1Is24h = settings.clock1Is24h;
    clockCfg.clock2OffsetMinutes = settings.clock2OffsetMinutes;
    clockCfg.clock2Is24h = settings.clock2Is24h;
    clockCfg.clock3OffsetMinutes = settings.clock3OffsetMinutes;
    clockCfg.clock3Is24h = settings.clock3Is24h;

    X52DateConfig dateCfg{};
    dateCfg.format = settings.dateFormat;

    const bool needSimLocalOffset =
        settings.clock2Mode == aircraft::ClockOffsetMode::SimulatorLocal ||
        settings.clock3Mode == aircraft::ClockOffsetMode::SimulatorLocal;

    bool localReadAttempted = false;
    bool hasLocalSec = false;
    float localSec = -1.0f;
    auto readLocalSec = [&]() -> bool {
        if (!localReadAttempted) {
            localReadAttempted = true;
            if (!m_localSecRef) {
                m_localSecRef = xplane.FindDataRef("sim/time/local_time_sec");
            }
            if (m_localSecRef) {
                localSec = xplane.GetDataf(m_localSecRef);
                hasLocalSec = std::isfinite(localSec) && localSec >= 0.0f;
            }
        }
        return hasLocalSec;
    };

    bool usedSim = false;
    float zuluSec = -1.0f;
    if (settings.clockSource == aircraft::ClockSource::Simulator) {
        if (!m_zuluSecRef) {
            m_zuluSecRef = xplane.FindDataRef("sim/time/zulu_time_sec");
        }
        if (!m_localSecRef) {
            m_localSecRef = xplane.FindDataRef("sim/time/local_time_sec");
        }
        if (!m_dateDaysRef) {
            m_dateDaysRef = xplane.FindDataRef("sim/time/local_date_days");
        }

        if (m_zuluSecRef) {
            zuluSec = xplane.GetDataf(m_zuluSecRef);
            if (std::isfinite(zuluSec) && zuluSec >= 0.0f) {
                const int totalMinutes = static_cast<int>(std::floor(static_cast<double>(zuluSec) / 60.0));
                clockCfg.clock1Hour = (totalMinutes / 60) % 24;
                clockCfg.clock1Minute = totalMinutes % 60;
                usedSim = true;
            }
        }

        if (usedSim && m_dateDaysRef) {
            const int localDayOfYear = std::clamp(xplane.GetDatai(m_dateDaysRef), 0, 365);
            int zuluDayAdjust = 0;
            if (readLocalSec()) {
                const float diffSec = zuluSec - localSec;
                if (diffSec < -43200.0f) {
                    zuluDayAdjust = 1;
                } else if (diffSec > 43200.0f) {
                    zuluDayAdjust = -1;
                }
            }

            std::tm jan1{};
            jan1.tm_year = utcTm.tm_year;
            jan1.tm_mon = 0;
            jan1.tm_mday = 1 + localDayOfYear + zuluDayAdjust;
            jan1.tm_hour = 12;
            const std::time_t simTime = timegm(&jan1);
            std::tm simTm{};
            gmtime_r(&simTime, &simTm);
            dateCfg.year2Digit = (simTm.tm_year + 1900) % 100;
            dateCfg.month = simTm.tm_mon + 1;
            dateCfg.day = simTm.tm_mday;
        } else if (usedSim) {
            dateCfg.year2Digit = (utcTm.tm_year + 1900) % 100;
            dateCfg.month = utcTm.tm_mon + 1;
            dateCfg.day = utcTm.tm_mday;
        }
    }

    if (!usedSim) {
        clockCfg.clock1Hour = utcTm.tm_hour;
        clockCfg.clock1Minute = utcTm.tm_min;
        dateCfg.year2Digit = (utcTm.tm_year + 1900) % 100;
        dateCfg.month = utcTm.tm_mon + 1;
        dateCfg.day = utcTm.tm_mday;
    }

    if (needSimLocalOffset) {
        int simLocalOffsetMinutes = 0;
        if (readLocalSec()) {
            if (usedSim) {
                simLocalOffsetMinutes = ComputeOffsetMinutesFromSecondsDiff(
                    static_cast<double>(localSec) - static_cast<double>(zuluSec));
            } else {
                const int simLocalTotalMin =
                    static_cast<int>(std::floor(static_cast<double>(localSec) / 60.0)) % 1440;
                const int clock1TotalMin = clockCfg.clock1Hour * 60 + clockCfg.clock1Minute;
                simLocalOffsetMinutes = NormalizeOffsetMinutes(simLocalTotalMin - clock1TotalMin);
            }
        }
        if (settings.clock2Mode == aircraft::ClockOffsetMode::SimulatorLocal) {
            clockCfg.clock2OffsetMinutes = simLocalOffsetMinutes;
        }
        if (settings.clock3Mode == aircraft::ClockOffsetMode::SimulatorLocal) {
            clockCfg.clock3OffsetMinutes = simLocalOffsetMinutes;
        }
    }

    if (force || !m_hasLastClock || !ClockEquals(clockCfg, m_lastClock)) {
        m_device.SetClock(clockCfg);
        m_lastClock = clockCfg;
    }
    if (force || !m_hasLastClock || !DateEquals(dateCfg, m_lastDate)) {
        m_device.SetDate(dateCfg);
        m_lastDate = dateCfg;
    }
    m_hasLastClock = true;
}

} // namespace x52::engine
