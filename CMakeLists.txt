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

cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED CMAKE_C_COMPILER)
    set(CMAKE_C_COMPILER clang)
endif()
if(NOT DEFINED CMAKE_CXX_COMPILER)
    set(CMAKE_CXX_COMPILER clang++)
endif()

project(x52plugin LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(FetchContent)
find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0)
pkg_check_modules(DBUS REQUIRED IMPORTED_TARGET dbus-1)

FetchContent_Declare(
    xpsdk
    URL https://github.com/X-Plane/xpsdk/archive/ed88aed734106466436ba9efd9a87332fbd9808e.tar.gz
    URL_HASH SHA256=a1b2f47fdf2ec6dc5f5feac8988093fda7ada58ab00b7c33cfa16cd4b6602401
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

FetchContent_Declare(
    nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

FetchContent_Declare(
    hidapi
    URL https://github.com/libusb/hidapi/archive/refs/tags/hidapi-0.15.0.tar.gz
    URL_HASH SHA256=5d84dec684c27b97b921d2f3b73218cb773cf4ea915caee317ac8fc73cef8136
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
    URL_HASH SHA256=7b42b4d6ed48810c5362c265a17faebe90dc2373c885e5216439d37927f02926
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

set(HIDAPI_BUILD_HIDTEST OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(HIDAPI_WITH_LIBUSB OFF CACHE BOOL "" FORCE)
set(HIDAPI_WITH_HIDRAW ON CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(xpsdk nlohmann_json hidapi googletest)

enable_testing()

add_library(x52_hardware STATIC
    src/hardware/X52Protocol.cpp
    src/hardware/X52Protocol.h
    src/hardware/IX52Device.h
    src/hardware/X52Device.cpp
    src/hardware/X52Device.h
    src/hardware/IVirtualMouse.h
    src/hardware/UinputVirtualMouse.cpp
    src/hardware/UinputVirtualMouse.h
)
target_include_directories(x52_hardware PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${hidapi_SOURCE_DIR}
)
target_link_libraries(x52_hardware PUBLIC
    hidapi::hidapi
    PkgConfig::LIBUSB
    Threads::Threads
)
target_compile_options(x52_hardware PRIVATE -Wall -Wextra -Wpedantic)

add_library(x52_core STATIC
    src/aircraft/AircraftConfig.cpp
    src/aircraft/AircraftConfig.h
    src/aircraft/AircraftDetector.cpp
    src/aircraft/AircraftDetector.h
    src/aircraft/ConfigRepository.cpp
    src/aircraft/ConfigRepository.h
    src/catalog/SimulatorCatalog.cpp
    src/catalog/SimulatorCatalog.h
    src/catalog/WebApiCommandFetcher.cpp
    src/catalog/WebApiCommandFetcher.h
    src/engine/ButtonInfoController.cpp
    src/engine/ButtonInfoController.h
    src/engine/DataRefUtils.h
    src/engine/LedController.cpp
    src/engine/LedController.h
    src/engine/MappingEngine.cpp
    src/engine/MappingEngine.h
    src/engine/MfdPresenter.cpp
    src/engine/MfdPresenter.h
    src/engine/MouseController.cpp
    src/engine/MouseController.h
    src/ipc/DbusMessageListener.cpp
    src/ipc/DbusMessageListener.h
    src/ui/BrowserBridge.cpp
    src/ui/BrowserBridge.h
    src/xplane/IXPlaneApi.h
)
target_include_directories(x52_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(x52_core PUBLIC
    x52_hardware
    nlohmann_json::nlohmann_json
    PkgConfig::DBUS
)
target_compile_options(x52_core PRIVATE -Wall -Wextra -Wpedantic)

add_library(x52plugin SHARED
    src/plugin_main.cpp
    src/ui/BrowserWindow.cpp
    src/ui/BrowserWindow.h
    src/xplane/XPlaneApiImpl.cpp
    src/xplane/XPlaneApiImpl.h
)
target_compile_definitions(x52plugin PRIVATE
    APL=0
    IBM=0
    LIN=1
    XPLM200=1
    XPLM210=1
    XPLM300=1
    XPLM301=1
    XPLM302=1
    XPLM303=1
    XPLM400=1
    XPLM410=1
    XPLM420=1
    XPLM430=1
    XPLM440=1
)
target_include_directories(x52plugin PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${xpsdk_SOURCE_DIR}/CHeaders/XPLM
)
target_link_libraries(x52plugin PRIVATE
    x52_core
    nlohmann_json::nlohmann_json
)
target_link_options(x52plugin PRIVATE
    -static-libgcc
    -static-libstdc++
    -Wl,--exclude-libs,ALL
    "-Wl,--version-script,${CMAKE_CURRENT_SOURCE_DIR}/resources/x52plugin.lds"
)
target_compile_options(x52plugin PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(x52plugin PROPERTIES
    PREFIX ""
    OUTPUT_NAME "x52-plugin"
    SUFFIX ".xpl"
    LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/x52plugin.lds"
)

add_executable(x52plugin_tests
    tests/X52Protocol_test.cpp
    tests/ConfigRepository_test.cpp
    tests/LedController_test.cpp
    tests/MappingEngine_test.cpp
    tests/MouseController_test.cpp
    tests/SimulatorCatalog_test.cpp
    tests/BrowserBridge_test.cpp
    tests/DbusMessageListener_test.cpp
)
target_include_directories(x52plugin_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
)
target_link_libraries(x52plugin_tests PRIVATE
    x52_core
    nlohmann_json::nlohmann_json
    GTest::gtest_main
    GTest::gmock
)
target_compile_options(x52plugin_tests PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME x52plugin_tests COMMAND x52plugin_tests)
