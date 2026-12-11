# SineFold Monitor Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build a Windows virtual ASIO driver that hosts a monitoring VST3 chain between an ASIO host and a real interface, without processing inputs.

**Architecture:** A user-mode COM DLL implements `IASIO`, loads the real ASIO driver, and passes the real driver's buffer pointers straight through to the host. The host fills outputs, then the shim runs the active named chain in place before returning to the real driver. All chains share a pinned maximum latency; the dry path is bit-exact.

**Tech Stack:** C++17, CMake 3.27+, JUCE 8.0.15, Steinberg ASIO SDK 2.3, Visual Studio 2026, Windows 10/11 x64.

**Spec:** `docs/superpowers/specs/2026-12-09-monitor-shim-design.md`

## Global Constraints

- Windows 10/11 x64 only. No 32-bit build in v1.
- Product and driver name: `SineFold Monitor`. DLL: `SineFoldMonitorAsio.dll`. The product name must not contain the ASIO trademark.
- ASIO driver is a user-mode COM in-proc server registered under `HKLM\SOFTWARE\ASIO`.
- Inputs are bit-exact; outputs only are processed.
- No allocation, file I/O, locks or logging on the audio thread.
- Dry path leaves buffers untouched.
- No kernel driver, no reboot.
- Licensing: GPLv3 ASIO SDK and AGPLv3 JUCE; do not distribute binaries until the licensing route is chosen.
- Do not commit unless the user asks.

## Review Focus

1. **`controlPanel()` from the host's UI thread.** A reasonable person expects the panel and plugin editors to open and stay responsive in Dorico, Bitwig and Eclectic. v1 creates the panel on the calling thread; all three targets call it from their GUI thread and pump messages. Manual verification is required, with a helper-process fallback if a host does not pump.
2. **Missing or wrong real driver.** A reasonable person expects the host to still show the device and explain the problem. `init` must succeed degraded with zero channels, not fail and hide the control panel.
3. **Sample-rate change under a running stream.** A reasonable person expects dry audio at the new rate, not silence or a crash. The chain is gated dry and never prepared on the audio thread.
4. **Chain switch.** A reasonable person expects no click and no timing jump. Every chain is prepared, the target chain is faded in, and reported/actual latency is pinned to the maximum.
5. **Sample format.** A reasonable person expects the dry path to stay bit-exact and the chain to work on Int32 or Float64 interfaces. Unsupported formats bypass the chain rather than emit garbage.

---

## Phase 0 - Project skeleton

### Task 1: Scaffold, submodules, test runner

**Files:**
- Create: `CMakeLists.txt`, `CMakePresets.json`, `.gitignore`, `README.md`
- Create: `Source/asio/`, `Source/chain/`, `Source/config/`, `tests/`
- Test: `tests/TestMain.cpp`, `tests/TestFramework.h`

**Interfaces:**
- Produces: `sinefold_core` static library, `SineFoldMonitorAsio` shared library, `sinefold_tests` executable, CTest target `sinefold_tests`.

- [x] Add JUCE 8.0.15 and `audiosdk/asio` as submodules under `libs/`.
- [x] Add CMake presets `win-x64` and `win-x64-debug`.
- [x] Add the dependency-free test runner and `enable_testing()`.
- [x] Configure and build: `cmake --preset win-x64; cmake --build --preset win-x64`. Expected: both targets link.
- [x] Run `ctest --preset win-x64`. Expected: `sinefold_tests` passes.

### Task 2: Settings

**Files:**
- Create: `Source/config/Settings.h`, `Source/config/Settings.cpp`
- Test: `tests/ShimDriverTests.cpp::settings_round_trip_and_corrupt_recovery`

**Interfaces:**
- Produces: `sinefold::Settings { std::string realDriverName; static Settings load(std::string&); bool save(std::string&); }`; file at `%APPDATA%\SineFold\Monitor\settings.json`.

- [x] Write the failing round-trip and corrupt-file test.
- [x] Implement load/save with `juce::JSON`; missing or invalid files return defaults and an error.
- [x] Run the test. Expected: pass.

---

## Phase 1 - Pass-through driver

### Task 3: Real-driver backend and enumeration

**Files:**
- Create: `Source/asio/AsioBackend.h`, `Source/asio/RealDriverHost.h`, `Source/asio/RealDriverHost.cpp`
- Test: `tests/FakeAsioDriver.h`, `tests/FakeAsioDriver.cpp`

**Interfaces:**
- Produces: `AsioBackend { listDrivers(); open(name, error); driver(); close(); }`; `makeRealAsioBackend()`.
- Uses: ASIO SDK `AsioDriverList` and COM loader.

- [x] Implement enumeration and open-by-display-name.
- [x] Return a useful error listing available drivers.
- [x] Test with `FakeBackend`.

### Task 4: IASIO implementation and state forwarding

**Files:**
- Create: `Source/asio/ShimDriver.h`, `Source/asio/ShimDriver.cpp`, `Source/asio/DriverIds.h`
- Test: `tests/ShimDriverTests.cpp::shim_forwards_state_and_latency`

**Interfaces:**
- Produces: `sinefold::ShimDriver : IASIO` with `init`, all `IASIO` methods, `setChain(std::unique_ptr<OutputChain>)`, `lastError()`.
- Forwarding: channels, buffer size, sample rate, clock sources, sample position, channel info, control panel, future.
- Degraded init: returns `ASIOTrue` with `real_ == nullptr`, zero channels, default buffer/rate, non-empty error.

- [x] Write failing tests for channels, sample rate, buffer size, latency, control panel and `future`.
- [x] Implement state forwarding and degraded startup.
- [x] Run tests. Expected: pass.

### Task 5: Zero-copy buffer bridge and sample conversion

**Files:**
- Create: `Source/chain/OutputChain.h`, `Source/asio/SampleConvert.h`, `Source/asio/SampleConvert.cpp`
- Modify: `Source/asio/ShimDriver.cpp`
- Test: `tests/ShimDriverTests.cpp::shim_passes_audio_and_processes_outputs`, `inactive_chain_leaves_output_untouched`, `shim_converts_integer_output_buffers`, `sample_conversion_round_trips`

**Interfaces:**
- Produces: `OutputChain { prepare(sampleRate, maxBlock); process(left, right, n); latencySamples(); isActive(); }`; `SampleFormat` conversion for Int16/Int24/Int32/Float32/Float64.
- `createBuffers` passes the host's channel list to the real driver and copies the real buffer pointers into the host's array.
- `processOutput` runs after the host callback, in place, and only when the chain is prepared and active.

- [x] Write failing tests for pass-through, input immutability, Int32 conversion and inactive-chain bypass.
- [x] Implement buffer pointer sharing and conversion.
- [x] Run tests. Expected: all pass.

### Task 6: COM entry, registration, install scripts

**Files:**
- Create: `Source/asio/ComEntry.cpp`, `Source/asio/Registration.h`, `Source/asio/Registration.cpp`, `Source/asio/SineFoldMonitorAsio.def`
- Create: `tools/install.ps1`, `tools/uninstall.ps1`
- Test: `Registration` unit test against a temporary key (Phase 4)

**Interfaces:**
- Produces: exported `DllGetClassObject`, `DllCanUnloadNow`, `DllRegisterServer`, `DllUnregisterServer`; registry keys in the spec.

- [x] Implement the COM class factory and `ShimDriver` creation.
- [x] Implement self-registration under `HKLM\SOFTWARE\ASIO\SineFold Monitor` and `HKCR\CLSID\{...}\InprocServer32`.
- [x] Install script copies to `%ProgramFiles%\SineFold\Monitor`, runs `regsvr32`, writes settings. Uninstall reverses it.
- [x] Build. Expected: DLL links and exports the four entry points.

### Task 7: Headless verification

**Files:**
- Test: `tests/ShimDriverTests.cpp`

- [x] Run `ctest --preset win-x64`. Expected: all cases pass (currently `59 cases, 470 checks`).
- [x] Confirm release output: `build/win-x64/Release/SineFoldMonitorAsio.dll`.

### Task 8: Install and host matrix (manual)

**Files:**
- Modify: none
- Verify: Dorico, Bitwig, Eclectic

- [x] Run elevated: `pwsh tools/install.ps1 -RealDriverName "MOTU M Series"`.
- [x] Verify COM registration end-to-end: `sinefold_hosttest --registered` loads the driver by name and runs 100 callbacks.
- [ ] Restart the host, select `SineFold Monitor`, confirm the M2 still works.
- [ ] Play a known file in each host; confirm bit-exact dry output with a loopback capture.
- [ ] Record a take through the shim; confirm it matches the input.
- [ ] Change buffer size and sample rate from the host; confirm no crash.
- [ ] If a host refuses the device, capture its ASIO error and the driver's `lastError()` in the report.

---

## Phase 2 - Chain and named chains

### Task 9: Chain bank with pinned latency and fade

**Files:**
- Create: `Source/chain/ChainBank.h`, `Source/chain/ChainBank.cpp`
- Test: `tests/ChainBankTests.cpp`

**Interfaces:**
- Produces:
  ```cpp
  class ChainBank final : public OutputChain {
  public:
      explicit ChainBank(std::vector<std::unique_ptr<OutputChain>> chains);
      void prepare(double sampleRate, int maxBlockSize) override;
      void process(float* left, float* right, int numSamples) noexcept override;
      int latencySamples() const noexcept override; // max over all chains
      bool isActive() const noexcept override;      // any chain active
      void setActiveChain(int index) noexcept;      // audio-thread safe
      void setFadeMs(int fadeMs) noexcept;
      int numChains() const noexcept;
      OutputChain* getChain(int index) const noexcept;
  };
  ```
- Behavior: only the active chain is processed outside a fade; the active and requested chains are both processed during a fade; each chain is delayed to the pinned maximum; every chain is prepared in `prepare`; switch requests are atomic and consumed at buffer boundaries.

- [x] Write failing tests: pinned latency is the max; switching produces a monotonic crossfade; no sample exceeds the source range; both-inactive returns false.
- [x] Implement `ChainBank` with a preallocated fade ramp.
- [x] Run tests. Expected: pass.

### Task 10: VST3 chain

**Files:**
- Create: `Source/chain/VstChain.h`, `Source/chain/VstChain.cpp`, `Source/chain/PluginSlot.h`
- Modify: `CMakeLists.txt` (link `juce_audio_processors`, `juce_audio_utils`)
- Test: `tests/VstChainTests.cpp` (fake `AudioPluginInstance` or a minimal test plugin)

**Interfaces:**
- Produces:
  ```cpp
  struct PluginSlot {
      std::string path;
      std::string stateBase64;
      bool bypassed = false;
      float wetDry = 1.0f;
  };

  class VstChain final : public OutputChain {
  public:
      explicit VstChain(std::vector<PluginSlot> slots);
      void prepare(double sampleRate, int maxBlockSize) override;
      void process(float* left, float* right, int numSamples) noexcept override;
      int latencySamples() const noexcept override;
      bool isActive() const noexcept override;
      std::string lastError() const;
      void setSlots(std::vector<PluginSlot> slots); // message thread
  };
  ```
- Behavior: load VST3 via `juce::AudioPluginFormatManager`, prepare all slots, process in place, sum plugin latency, bypass unavailable slots, never allocate on the audio thread.

- [x] Write failing tests with a synthetic pass-through plugin: latency sums; bypass passes dry; a missing path leaves the chain active with the other slots.
- [x] Implement `VstChain`; verified by loading `Fullsend Curve.vst3` through `SINEFOLD_TEST_VST3`.
- [x] Run tests. Expected: pass.

### Task 11: Settings for chains

**Files:**
- Modify: `Source/config/Settings.h`, `Source/config/Settings.cpp`
- Test: `tests/ShimDriverTests.cpp::settings_round_trip_and_corrupt_recovery`

**Interfaces:**
- Produces: `Settings { realDriverName; std::vector<ChainSettings> chains; int activeChain; fadeMs; outputTrimDb; trayEnabled; }`; `ChainSettings { std::string name; std::vector<PluginSlotSettings> slots; }`.

- [x] Write failing round-trip test (three named chains, slots, state strings).
- [x] Implement serialization; migrate version 1 `profiles`; corrupt file still recovers.
- [x] Run tests. Expected: pass.

### Task 12: Wire chain into the driver

**Files:**
- Modify: `Source/asio/ShimDriver.cpp`
- Test: `tests/ShimDriverTests.cpp::driver_reports_pinned_chain_latency`

**Interfaces:**
- Uses: `ChainBank`, `VstChain`, `Settings`.
- `init` builds every chain; `createBuffers` prepares; `getLatencies` uses `ChainBank::latencySamples()`.

- [x] Write failing test using two fake chains: reported latency is the max and does not change on switch.
- [x] Wire `ChainBank` as the default chain; keep `NullChain` for degraded mode.
- [x] Run tests. Expected: pass.

---

## Phase 3 - Control panel and switching

### Task 13: Control panel on the host's control-panel thread

**Files:**
- Create: `Source/ui/ControlPanel.h`, `Source/ui/ControlPanel.cpp`
- Modify: `Source/asio/ShimDriver.cpp` (`controlPanel`, `showControlPanel`)
- Modify: `CMakeLists.txt` (link `juce_audio_processors`, `juce_gui_basics`, `juce_gui_extra`)

**Interfaces:**
- Produces: `ControlPanel(ShimDriver&)`, `show()`.
- `controlPanel()` calls `juce::MessageManager::getInstance()` and creates/shows the panel on the calling thread. All three target hosts call this from their GUI thread.

- [x] Create the panel on the calling thread and return `ASE_OK`.
- [x] Verify with `sinefold_hosttest --panel` that the panel exists and the process exits cleanly.
- [ ] Verify in Dorico, Bitwig and Eclectic; add a helper-process fallback only if a host does not pump.

### Task 14: Control panel

**Files:**
- Create: `Source/ui/ControlPanel.h`, `Source/ui/ControlPanel.cpp`
- Test: manual in all three hosts

- [x] Device row: list real drivers, save selection, open the real driver panel.
- [x] Chain list: add/remove VST3 slots, open editors, show load errors. Reorder and bypass controls remain.
- [x] Replace the file dialog with a plugin browser that lists the installed VST3s (searchable, rescan, cached).
- [x] Apply chain edits immediately when the host has no buffers open, and load plugins through the GUI-enabled VST3 format so editors open.
- [x] Re-show hidden editor windows and capture plugin state before rebuilds, on editor close, and on add/reorder.
- [x] Chain list shows plugin names, double-click opens the editor, right-click renames a slot, and drag reordering drives the list from a mouse listener (ListBox rows handle their own mouse events).
- [x] Chains: switch the active chain, fade time, latency and chain state.
- [x] Add/remove/rename chains and import/export chains and the configuration.
- [x] Status: real driver, channels, buffer, rate, latency, error text.
- [x] Save settings on change; tell the user to restart the host after changing the real driver.
- [x] Add output trim and a **Save chain state** button for plugin state.
- [x] Add bypass toggles and drag-reorder.
- [x] Add a chain-wide A/B bypass that delays the dry path by the pinned latency.

### Task 15: Tray switching and chain management

**Files:**
- Create: `Source/ui/TrayIcon.*`
- Modify: `Source/ui/ControlPanel.cpp`, `Source/config/Settings.cpp`, `Source/config/ChainModel.*`
- Test: `tests/FeatureTests.cpp`

- [x] Add a tray icon listing every chain and "Open control panel".
- [x] Persist the active chain and tray preference.
- [x] Add, remove and rename chains from the panel.
- [x] Export/import the complete configuration and individual chains.
- [x] Remove the global-shortcut feature and its persisted settings.

### Task 15b: Native per-chain EQ

**Files:**
- Create: `Source/dsp/Eq.*`, `Source/chain/MonitorChain.*`, `Source/ui/EqPanel.*`
- Modify: `Source/config/Settings.*`, `Source/asio/ShimDriver.*`,
  `Source/ui/ControlPanel.cpp`, `Source/ui/SineFoldLookAndFeel.*`,
  `CMakeLists.txt`
- Test: `tests/EqTests.cpp`

- [x] Add ten RBJ biquad bands per chain (PEAK, LOW_SHELF, HIGH_SHELF) using
  the AutoEq/JUCE Q convention, plus a preamp. Zero latency, no bypass.
- [x] Run the EQ after the VST slots in `MonitorChain`; a neutral EQ is skipped
  so an empty chain stays bit-exact.
- [x] Persist the EQ in settings and chain files, defaulting older files to the
  neutral layout.
- [x] Add the EQ card above the plug-in list: graph, above-0 dB shading and
  overshoot readout, preamp, Normalise and ten band editors.
- [x] Export/import a standalone EQ profile and ship an Oratory example
  profile; chain and configuration transfer keep embedding the EQ.
- [x] Process multi-input VST3s (auxiliary/sidechain buses) through a prepared
  buffer sized to the plug-in's channel count, so plug-ins such as ZL
  Equalizer do not silence the chain.
- [x] Apply EQ edits to the live chain immediately, with no reconnect.
- [x] Cover response accuracy, normalisation, neutral bit-exactness, live
  parameter changes, JSON round-trips and zero latency in the headless suite.

### Task 15c: Per-chain convolution stage

**Files:**
- Create: `Source/dsp/Convolution.*`, `Source/ui/ConvolutionPanel.*`
- Modify: `Source/chain/MonitorChain.*`, `Source/config/Settings.*`,
  `Source/asio/ShimDriver.*`, `Source/ui/ControlPanel.cpp`, `CMakeLists.txt`
- Test: `tests/ConvolutionTests.cpp`

- [x] Add an optional convolution stage after the EQ in `MonitorChain`, using
  JUCE's zero-latency partitioned convolution and keeping the empty path
  bit-exact.
- [x] Load WAV/AIFF/FLAC impulse responses, resample to the stream rate, analyse
  the magnitude response and compute a peak/normalisation gain.
- [x] Hand new responses to the audio thread through preallocated slots so
  loading and normalising are safe under a running stream.
- [x] Persist the impulse-response path and gain in settings and chain files,
  defaulting older files to an empty stage.
- [x] Add the convolution card below the EQ: response graph, above-0 dB shading,
  peak readout, file name, Load IR, Clear and Normalise.
- [x] Cover delta-response analysis, normalisation, resampling, inactive
  bit-exactness, gain application, missing files, monitor-chain zero latency
  and JSON round-trips in the headless suite.

---

## Phase 4 - Hardening

### Task 16: Registration and install tests

- [x] Add a test for `registerDriver`/`unregisterDriver` against a temporary `HKCU` key.
- [ ] Test install/uninstall on a clean VM.
- [ ] Confirm no reboot and no kernel signing.

### Task 17: Failure matrix

- [x] Wrong real driver name -> degraded init and useful error.
- [x] Real driver in use by another app -> clear error.
- [x] Plugin missing/corrupt -> slot bypassed, audio flows.
- [ ] Plugin crashes (manual) -> document host crash; decide whether out-of-process is needed.
- [x] Sample rate 44.1/48/96 and buffers 64/128/256/512.
- [ ] USB disconnect/reconnect.
- [ ] Long-run (8 hours) with the chain active.

### Task 18: Latency and bit-exactness verification

- [ ] Loopback measure reported vs actual latency.
- [ ] Record a take through the shim; compare with input.
- [ ] Confirm chain output is absent from the recorded take.
- [ ] Confirm dry path is bit-exact for the M2's actual sample format.

---

## Execution Notes

- Build: `cmake --preset win-x64; cmake --build --preset win-x64`.
- Test: `ctest --preset win-x64`.
- Install: elevated `pwsh tools/install.ps1 -RealDriverName "MOTU M Series"`.
- Do not commit unless the user asks.
- The driver DLL must not be replaced while a host has it loaded; close Dorico/Bitwig/Eclectic first.
