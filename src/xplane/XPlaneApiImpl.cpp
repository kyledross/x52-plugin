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

#include "xplane/XPlaneApiImpl.h"

#include <XPLMDataAccess.h>
#include <XPLMUtilities.h>

#include <algorithm>
#include <vector>

namespace x52::xp {

void XPlaneApiImpl::LogInfo(const std::string& message) {
    const std::string formatted = "x52plugin [INFO]: " + message + "\n";
    XPLMDebugString(formatted.c_str());
}

void XPlaneApiImpl::LogError(const std::string& message) {
    const std::string formatted = "x52plugin [ERROR]: " + message + "\n";
    XPLMDebugString(formatted.c_str());
}

void* XPlaneApiImpl::FindCommand(const std::string& name) {
    if (name.empty()) {
        return nullptr;
    }
    return static_cast<void*>(XPLMFindCommand(name.c_str()));
}

void XPlaneApiImpl::CommandOnce(void* commandRef) {
    if (commandRef) {
        XPLMCommandOnce(static_cast<XPLMCommandRef>(commandRef));
    }
}

void XPlaneApiImpl::CommandBegin(void* commandRef) {
    if (commandRef) {
        XPLMCommandBegin(static_cast<XPLMCommandRef>(commandRef));
    }
}

void XPlaneApiImpl::CommandEnd(void* commandRef) {
    if (commandRef) {
        XPLMCommandEnd(static_cast<XPLMCommandRef>(commandRef));
    }
}

void* XPlaneApiImpl::FindDataRef(const std::string& name) {
    if (name.empty()) {
        return nullptr;
    }
    return static_cast<void*>(XPLMFindDataRef(name.c_str()));
}

int XPlaneApiImpl::GetDataRefTypes(void* dataRef) {
    if (!dataRef) {
        return static_cast<int>(DataRefType::Unknown);
    }
    return static_cast<int>(XPLMGetDataRefTypes(static_cast<XPLMDataRef>(dataRef)));
}

bool XPlaneApiImpl::CanWriteDataRef(void* dataRef) {
    if (!dataRef) {
        return false;
    }
    return XPLMCanWriteDataRef(static_cast<XPLMDataRef>(dataRef)) != 0;
}

int XPlaneApiImpl::GetDatai(void* dataRef) {
    return dataRef ? XPLMGetDatai(static_cast<XPLMDataRef>(dataRef)) : 0;
}

void XPlaneApiImpl::SetDatai(void* dataRef, int value) {
    if (dataRef) {
        XPLMSetDatai(static_cast<XPLMDataRef>(dataRef), value);
    }
}

float XPlaneApiImpl::GetDataf(void* dataRef) {
    return dataRef ? XPLMGetDataf(static_cast<XPLMDataRef>(dataRef)) : 0.0f;
}

void XPlaneApiImpl::SetDataf(void* dataRef, float value) {
    if (dataRef) {
        XPLMSetDataf(static_cast<XPLMDataRef>(dataRef), value);
    }
}

double XPlaneApiImpl::GetDatad(void* dataRef) {
    return dataRef ? XPLMGetDatad(static_cast<XPLMDataRef>(dataRef)) : 0.0;
}

void XPlaneApiImpl::SetDatad(void* dataRef, double value) {
    if (dataRef) {
        XPLMSetDatad(static_cast<XPLMDataRef>(dataRef), value);
    }
}

int XPlaneApiImpl::GetDataiArray(void* dataRef, int index) {
    if (!dataRef || index < 0) {
        return 0;
    }
    int val = 0;
    XPLMGetDatavi(static_cast<XPLMDataRef>(dataRef), &val, index, 1);
    return val;
}

void XPlaneApiImpl::SetDataiArray(void* dataRef, int value, int index) {
    if (dataRef && index >= 0) {
        XPLMSetDatavi(static_cast<XPLMDataRef>(dataRef), &value, index, 1);
    }
}

float XPlaneApiImpl::GetDatafArray(void* dataRef, int index) {
    if (!dataRef || index < 0) {
        return 0.0f;
    }
    float val = 0.0f;
    XPLMGetDatavf(static_cast<XPLMDataRef>(dataRef), &val, index, 1);
    return val;
}

void XPlaneApiImpl::SetDatafArray(void* dataRef, float value, int index) {
    if (dataRef && index >= 0) {
        XPLMSetDatavf(static_cast<XPLMDataRef>(dataRef), &value, index, 1);
    }
}

std::string XPlaneApiImpl::GetDatabString(void* dataRef, std::size_t maxLen) {
    if (!dataRef || maxLen == 0) {
        return {};
    }
    std::vector<char> buffer(maxLen, '\0');
    const int bytesRead = XPLMGetDatab(static_cast<XPLMDataRef>(dataRef),
                                       buffer.data(),
                                       0,
                                       static_cast<int>(maxLen - 1));
    if (bytesRead <= 0) {
        return {};
    }
    const auto clamped = std::min(static_cast<std::size_t>(bytesRead), maxLen - 1);
    buffer[clamped] = '\0';
    return std::string(buffer.data());
}

std::string XPlaneApiImpl::GetSystemPath() {
    char buffer[1024] = {};
    XPLMGetSystemPath(buffer);
    return std::string(buffer);
}

std::vector<catalog::CatalogEntry> XPlaneApiImpl::EnumerateLiveDataRefs() {
    auto formatType = [](XPLMDataTypeID type) -> std::string {
        if ((type & xplmType_Double) != 0) return "double";
        if ((type & xplmType_Float) != 0) return "float";
        if ((type & xplmType_Int) != 0) return "int";
        if ((type & xplmType_FloatArray) != 0) return "float[]";
        if ((type & xplmType_IntArray) != 0) return "int[]";
        if ((type & xplmType_Data) != 0) return "byte[]";
        return "unknown";
    };

    const int total = XPLMCountDataRefs();
    if (total <= 0) {
        return {};
    }

    std::vector<catalog::CatalogEntry> entries;
    entries.reserve(static_cast<std::size_t>(total));

    constexpr int kBatchSize = 512;
    std::vector<XPLMDataRef> batch(kBatchSize, nullptr);

    for (int offset = 0; offset < total; offset += kBatchSize) {
        const int count = std::min(kBatchSize, total - offset);
        XPLMGetDataRefsByIndex(offset, count, batch.data());
        for (int i = 0; i < count; ++i) {
            if (!batch[i]) {
                continue;
            }
            XPLMDataRefInfo_t info{};
            info.structSize = sizeof(XPLMDataRefInfo_t);
            XPLMGetDataRefInfo(batch[i], &info);
            if (!info.name || info.name[0] == '\0') {
                continue;
            }
            entries.push_back(catalog::CatalogEntry{
                .path = info.name,
                .type = formatType(info.type),
                .description = "Live registered dataref",
                .writable = (info.writable != 0),
            });
        }
    }

    return entries;
}

} // namespace x52::xp
