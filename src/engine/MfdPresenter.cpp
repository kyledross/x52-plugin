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

} // namespace

MfdPresenter::MfdPresenter(IX52Device& device)
    : m_device(device) {}

std::string MfdPresenter::FitLine(std::string_view text) {
    return SanitizeMfdText(text, kMfdLineChars);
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

void MfdPresenter::ApplyAircraftLighting(const aircraft::AircraftConfig& config) {
    m_device.SetMfdBrightness(config.mfdBrightness);
    m_device.SetLedBrightness(config.ledBrightness);
    for (std::size_t i = 0; i < kLedCount; ++i) {
        m_device.SetLedColor(static_cast<X52LedId>(i), config.leds[i]);
    }
}

void MfdPresenter::ApplyShutdownState() {
    m_device.SetMfdBrightness(0);
    m_device.SetLedBrightness(0);
    for (std::size_t i = 0; i < kLedCount; ++i) {
        m_device.SetLedColor(static_cast<X52LedId>(i), X52LedColor::Off);
    }
    m_device.SetShiftIndicator(false);
    m_device.SetBlinkIndicator(false);
    m_device.SetMfdLine(0, CenterLine("X52 Professional"));
    m_device.SetMfdLine(1, CenterLine("Space/Flight"));
    m_device.SetMfdLine(2, CenterLine("H.O.T.A.S."));
}

void MfdPresenter::UpdateDisplay(bool shifted,
                                 bool clutchActive,
                                 std::string_view aircraftName,
                                 std::string_view actionDescription) {
    if (aircraftName.empty()) {
        m_device.SetMfdLine(0, FitLine("X52 Pro Config"));
        m_device.SetMfdLine(1, FitLine("Copyright 2026"));
        m_device.SetMfdLine(2, FitLine("Kyle D. Ross"));
    } else {
        const std::string line1 = FitLine(actionDescription.empty() ? "Ready" : actionDescription);
        const std::string line2 = FitLine(aircraftName);
        const std::string line3 = clutchActive ? FitLine("[Clutch]") : "";

        m_device.SetMfdLine(0, line1);
        m_device.SetMfdLine(1, line2);
        m_device.SetMfdLine(2, line3);
    }
    m_device.SetShiftIndicator(shifted);
    m_device.SetBlinkIndicator(clutchActive);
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

    bool usedSim = false;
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

        float zuluSec = -1.0f;
        if (m_zuluSecRef) {
            zuluSec = xplane.GetDataf(m_zuluSecRef);
            if (zuluSec >= 0.0f) {
                const int totalMinutes = static_cast<int>(std::floor(zuluSec / 60.0f));
                clockCfg.clock1Hour = (totalMinutes / 60) % 24;
                clockCfg.clock1Minute = totalMinutes % 60;
                usedSim = true;
            }
        }

        if (usedSim && m_dateDaysRef) {
            const int localDayOfYear = std::clamp(xplane.GetDatai(m_dateDaysRef), 0, 365);
            int zuluDayAdjust = 0;
            if (m_localSecRef) {
                const float localSec = xplane.GetDataf(m_localSecRef);
                if (localSec >= 0.0f) {
                    const float diffSec = zuluSec - localSec;
                    if (diffSec < -43200.0f) {
                        zuluDayAdjust = 1;
                    } else if (diffSec > 43200.0f) {
                        zuluDayAdjust = -1;
                    }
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
