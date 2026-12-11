# SineFold Monitor - virtual ASIO driver with a monitoring VST chain.
#
# The driver is a user-mode COM DLL. It loads a real ASIO driver and shares
# that driver's buffers with the host, processing the output buffers in place.
# See docs/superpowers/specs/2026-12-09-monitor-shim-design.md.

cmake_minimum_required(VERSION 3.27)
project(SineFoldMonitor VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SINEFOLD_BUILD_TESTS "Build the headless test runner" ON)
enable_testing()

if (NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE/CMakeLists.txt")
    message(FATAL_ERROR
        "JUCE not found at libs/JUCE. Run from the repo root:\n"
        "  git submodule update --init --recursive --depth 1")
endif ()

if (NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libs/asiosdk/common/asio.h")
    message(FATAL_ERROR
        "ASIO SDK not found at libs/asiosdk. Run from the repo root:\n"
        "  git submodule update --init --recursive --depth 1")
endif ()

add_subdirectory(libs/JUCE)

set(ASIO_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libs/asiosdk")

# The SDK's Windows host-side loader. It enumerates HKEY_LOCAL_MACHINE\SOFTWARE\ASIO
# and instantiates a driver through COM.
add_library(sinefold_asio_host STATIC
    "${ASIO_SDK_DIR}/host/asiodrivers.cpp"
    "${ASIO_SDK_DIR}/host/pc/asiolist.cpp")
target_include_directories(sinefold_asio_host PUBLIC
    "${ASIO_SDK_DIR}/common"
    "${ASIO_SDK_DIR}/host"
    "${ASIO_SDK_DIR}/host/pc")
target_compile_definitions(sinefold_asio_host PUBLIC
    NOMINMAX
    WIN32_LEAN_AND_MEAN)
# The SDK's Windows loader is ANSI source; force the COM headers in before it
# so interface/CLSID/CoCreateInstance are declared.
target_compile_options(sinefold_asio_host PRIVATE /FIobjbase.h /FIole2.h)
target_link_libraries(sinefold_asio_host PUBLIC ole32 uuid)

add_library(sinefold_core STATIC
    Source/asio/RealDriverHost.cpp
    Source/asio/Registration.cpp
    Source/asio/SampleConvert.cpp
    Source/asio/ShimDriver.cpp
    Source/chain/ChainBank.cpp
    Source/chain/MonitorChain.cpp
    Source/chain/VstChain.cpp
    Source/config/ChainModel.cpp
    Source/config/EmbeddedProfiles.cpp
    Source/config/Settings.cpp
    Source/dsp/Convolution.cpp
    Source/dsp/Eq.cpp
    Source/platform/DebugLog.cpp
    Source/ui/ControlPanel.cpp
    Source/ui/ConvolutionPanel.cpp
    Source/ui/EqPanel.cpp
    Source/ui/HeadphoneBrowser.cpp
    Source/ui/PluginBrowser.cpp
    Source/ui/SineFoldLookAndFeel.cpp
    Source/ui/TrayIcon.cpp)
target_include_directories(sinefold_core PUBLIC Source)
target_link_libraries(sinefold_core PUBLIC
    sinefold_asio_host
    juce::juce_core
    juce::juce_audio_basics
    juce::juce_audio_formats
    juce::juce_audio_processors
    juce::juce_audio_processors_headless
    juce::juce_dsp
    juce::juce_gui_basics
    juce::juce_gui_extra
    advapi32)
target_compile_definitions(sinefold_core PUBLIC
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_VST=0
    JUCE_PLUGINHOST_AU=0)

add_library(SineFoldMonitorAsio SHARED
    Source/asio/ComEntry.cpp
    Source/asio/SineFoldMonitorAsio.def)
target_link_libraries(SineFoldMonitorAsio PRIVATE sinefold_core advapi32)
set_target_properties(SineFoldMonitorAsio PROPERTIES
    PREFIX ""
    OUTPUT_NAME "SineFoldMonitorAsio")

if (SINEFOLD_BUILD_TESTS)
    add_executable(sinefold_tests
        tests/FakeAsioDriver.cpp
        tests/ChainBankTests.cpp
        tests/ConvolutionTests.cpp
        tests/EmbeddedProfileTests.cpp
        tests/EqTests.cpp
        tests/FeatureTests.cpp
        tests/ShimDriverTests.cpp
        tests/VstChainTests.cpp
        tests/TestMain.cpp)
    target_link_libraries(sinefold_tests PRIVATE sinefold_core)
    target_include_directories(sinefold_tests PRIVATE tests)
    # The embedded profiles are generated from these files; the tests compare
    # the compiled-in copy against them so the two cannot drift.
    target_compile_definitions(sinefold_tests PRIVATE
        SINEFOLD_PROFILES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/profiles")
    add_test(NAME sinefold_tests COMMAND sinefold_tests)

    # Hardware smoke test. Not registered with CTest because it needs the
    # real interface and an idle ASIO host.
    add_executable(sinefold_hosttest tests/AsioHostTest.cpp)
    target_link_libraries(sinefold_hosttest PRIVATE sinefold_core)
endif ()
