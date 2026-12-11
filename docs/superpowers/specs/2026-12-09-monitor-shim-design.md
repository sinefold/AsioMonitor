# SineFold Monitor - Design

**Date:** 2026-12-09
**Status:** Implemented through Phase 3.5 (full panel, tray, named chains, the
native zero-latency per-chain EQ and the optional per-chain convolution
stage); Phase 4 hardening pending
**Project:** `H:\Projects\SineFoldMonitor`

## Current status

- Phase 0/1 complete: pass-through ASIO shim, zero-copy buffers, registration,
  install scripts, degraded startup.
- Phase 2 complete: VST3 chain, named chains, pinned latency,
  fail-open, sample-rate dry gate.
- Phase 3 complete: in-process control panel on the host's control-panel thread,
  device/chain/status controls, plugin editors, save chain state,
  output trim, drag reorder, per-slot bypass, chain add/remove/rename,
  configuration and chain import/export, tray switching, a native
  zero-latency EQ per chain with an Oratory1990-compatible ten-band editor,
  and an optional zero-latency convolution stage after the EQ.
- Headless suite: 72 cases, 562 checks, 0 failures.
- Hardware smoke test against MOTU M Series: 6 in / 2 out, 48 kHz, 256-frame
  buffer, 100+ callbacks, reported latency 305 in / 342 out samples with a
  test chain loaded.
- Installed and registered on this machine. `sinefold_hosttest --registered`
  loads the driver through `HKLM\SOFTWARE\ASIO` and runs the MOTU stream.
- Not yet done: manual Dorico/Bitwig/Eclectic matrix, tray, install
  testing on a clean machine, crash matrix.

## Intent

The user cannot listen to their monitors or headphones without corrective EQ. Today that correction lives in REAPER's Monitoring FX, which covers REAPER but not standalone ASIO applications. Equalizer APO covers Windows Audio but not ASIO. As a result, ASIO applications such as Dorico, Bitwig and Eclectic are skipped rather than used uncorrected.

SineFold Monitor is a virtual ASIO driver that sits between an ASIO host application and the real ASIO driver (initially a MOTU M2). It hosts a VST3 chain on the output path, so every ASIO application that selects the virtual driver gets the correction without per-application routing. The correction is monitoring-only: inputs pass through untouched, so nothing is printed into recordings or renders.

The first user is the author. The design should not prevent later distribution, but distribution is not a v1 goal.

## Goals

- Register as a normal ASIO driver visible to 64-bit ASIO hosts on Windows 10/11.
- Load and drive a selected real ASIO driver (MOTU M2 first).
- Host a VST3 effect chain on the output path, in-process, with editors available from the control panel.
- Provide a native, zero-latency EQ on every chain that accepts the parameters
  of an Oratory1990 corrective profile (peaking and shelving bands with
  frequency, gain and Q), so correction does not require a VST.
- Provide an optional, zero-latency convolution stage after the EQ that loads
  WAV/AIFF/FLAC impulse responses, graphs their magnitude response, reports the
  peak and can normalise it.
- Provide any number of independently configured named chains (for example one
  per headphone model).
- Switch chains manually, without a click, from the control panel or the tray
  icon.
- Preserve input signals bit-exactly.
- Add no buffering of its own; added latency is only the chain's own latency.
- Fail open: a chain problem produces dry audio, never silence.
- Persist device, chain and profile settings across restarts.
- Work in Dorico, Bitwig and Eclectic with the driver selected as their ASIO device.

## Non-goals

- Windows Audio / WDM / WASAPI coverage. Equalizer APO remains the solution for non-ASIO applications.
- ASIO multi-client operation. The real driver is single-client; v1 inherits that.
- Input processing, amp sims, vocal chains, or printing effects into recordings.
- Plugin sandboxing or out-of-process audio hosting in v1.
- 32-bit builds in v1.
- macOS or Linux.
- MIDI, timecode or clock generation. These are forwarded from the real driver.
- A general-purpose plugin host, patchbay, mixer, or routing matrix.
- Distribution-ready licensing, code signing, or auto-update in v1.

## Anti-goals

These are failures even if the software technically works:

- Added latency that makes playing an instrument unpleasant.
- A plugin crash that takes the DAW down with it.
- Correction accidentally recorded into a take.
- Silence when the chain fails to load.
- Requiring per-application routing beyond selecting the driver.
- Breaking after a sample-rate or buffer-size change.
- A control panel that blocks or glitches the audio thread.

## Constraints

- Windows 10/11 x64 only for v1.
- C++17, CMake 3.27+, Visual Studio 2022/2026 generator.
- JUCE 8.0.15 for VST3 hosting and the control panel, pinned as `libs/JUCE`.
- Steinberg ASIO SDK 2.3 for `IASIO` and driver loading, pinned as `libs/asiosdk`.
- The virtual driver is a user-mode COM DLL. It is not a kernel driver and requires no driver signing.
- Installation writes `HKLM\SOFTWARE\ASIO` and COM registration, so it needs administrator rights once.
- The product name must not contain "ASIO" (Steinberg trademark rule). Internal target names may.
- Licensing: the ASIO SDK is used under GPLv3 for this personal project. JUCE is used under its AGPLv3 option while the project is not distributed. Do not distribute binaries until the JUCE/ASIO licensing route is chosen. This is a constraint on distribution, not on development.

## Architecture

```
ASIO host (Dorico / Bitwig / Eclectic)
        |
        |  IASIO calls
        v
SineFoldMonitorAsio.dll          (in the host process)
  +-- AsioDriver        implements IASIO, forwards the real buffer pointers
  +-- RealDriverHost    loads the MOTU ASIO DLL, owns the real IASIO*
  +-- Router            bridges the real callback to the host callback
  +-- ChainBank         named chains, active-chain crossfade and switching
  +-- MonitorChain      VST3 slots, native EQ, then optional convolution
  +-- Settings          JSON configuration
  +-- ControlPanel      HWND opened through controlPanel()
        |
        |  IASIO calls
        v
MOTU ASIO DLL -> M2 -> monitors / headphones
```

### Why in-process

The driver DLL runs inside the ASIO host's process. That makes it possible to run the real driver's callback and the VST chain synchronously, with no ring buffers and no added buffering. It also makes the control panel and plugin editors ordinary windows in the host process.

The cost is crash isolation: a plugin that crashes the process takes the DAW with it. That is accepted for v1. If it becomes unacceptable, the chain moves to a separate engine process and the driver becomes a shared-memory bridge; that is a later architecture, not a v1 requirement.

### Driver lifecycle

1. The host loads `SineFoldMonitorAsio.dll` and obtains `IASIO` through the SDK loader.
2. `init(SystemHandle)` loads the configured real ASIO driver by name, calls its `init`, and stores the real `IASIO*`.
3. Channel counts, sample rate, buffer size, clock sources and channel info are read from the real driver and reported unchanged.
4. `createBuffers(bufferSize, callbacks)` calls the real driver's `createBuffers` with the host's channel list and the same buffer size, then copies the real driver's buffer pointers into the host's `ASIOBufferInfo` array. There are no separate host buffers.
5. `start()` starts the real driver. The real driver calls the shim's `bufferSwitch`/`bufferSwitchTimeInfo` from its audio thread.
6. On each real callback:
   - Call the host's `bufferSwitch` (or `bufferSwitchTimeInfo`) with the same double-buffer index and time info. The host reads and writes the real driver's buffers directly.
   - Run the active chain's VST3 slots on output channels 1-2, in place.
   - Return to the real driver, which sends the buffers to hardware.
7. `stop()`, `disposeBuffers()`, `release()` and the real driver's release are forwarded in order.

Because the host callback happens inside the real callback and shares the hardware buffers, the host's timing stays tied to the hardware clock and the shim adds no buffering of its own.

### Degraded startup

`init` returns `ASIOTrue` even when the configured real driver cannot be opened. The shim reports zero channels, sane default buffer/sample-rate values, and a descriptive error. This keeps the host's ASIO control-panel button available so the user can see what is wrong and choose a driver. `createBuffers` still fails until a real driver is present. The alternative - failing `init` - hides the only UI that could explain the problem.

### Audio details

- The chain is stereo and processes real output channels 1-2 (zero-based 0-1). Other output channels pass through untouched.
- Input channels are read by the host directly from the real driver's input buffers and are never processed.
- A dry path is bit-exact: if the chain is empty, inactive or failed open, the shim does not touch the buffers at all. Only an active chain pays the cost of format conversion and processing.
- Each chain ends with a native EQ: ten RBJ biquads in series (peaking and low/high shelf), with the same Q convention as AutoEq/JUCE, so Oratory1990-style values give the expected response. The EQ has no oversampling, no look-ahead and no latency. It is always present (there is no EQ bypass), but it is skipped when every band gain and the preamp are 0 dB, keeping an otherwise empty chain bit-exact.
- The EQ preamp is applied before the bands. The panel graphs the summed response, fills the part above 0 dB and reports the maximum overshoot; Normalise sets the preamp so that maximum lands at 0 dB.
- EQ parameters live in atomics and are picked up at a block boundary. Editing the EQ does not require a reconnect, unlike adding, removing or reordering VST slots.
- Each chain ends with an optional convolution stage after the EQ. It loads WAV/AIFF/FLAC impulse responses, keeps the first two channels, resamples them to the stream rate and uses JUCE's zero-latency uniform partitioned convolution engine. The engine adds no latency; an empty impulse-response path skips the stage. The panel graphs the impulse response magnitude, reports its peak and Normalise scales the response so the peak lands at 0 dB.
- Impulse responses are read and resampled on the message thread. New responses are prepared into preallocated slots and installed by the audio thread at a block boundary, with JUCE's short engine crossfade, so loading or normalising under a running stream never allocates, locks or reads a file on the audio thread.
- The driver never changes the host's buffer size. It forwards the host's request to the real driver. If the real driver cannot accept it, `createBuffers` fails and the host shows the error. The control panel exposes the real driver's control panel for buffer-size changes.
- Sample rate changes are forwarded. A reset request from the real driver is forwarded to the host as `kAsioResetRequest`. If the real driver changes rate under a running stream, the chain is gated dry (`chainPrepared_ = false`) and is not re-prepared on the audio thread. The host's next `createBuffers` prepares it again. This avoids allocation on the audio thread and satisfies the "breaks after a sample-rate change" anti-goal.
- `getSamplePosition` is forwarded.
- `getLatencies` reports the real driver's input latency and the real output latency plus the pinned chain latency. The pinned value is the maximum latency of all configured chains, not the active one. The active chain is delayed to that same value even when dry, so reported latency and audible timing do not move when switching or failing open. `kAsioLatenciesChanged` is sent only when the configured chains change the pinned value.
- A chain switch runs a 20 ms equal-power fade between the two chain outputs to avoid clicks. All chains are loaded at `start()` so switching does not allocate or load plugins on the audio thread.
- If the matched latency exceeds 10 ms, the control panel warns.

### Threading

- All `IASIO` audio methods run on the host's audio thread (the real driver's callback thread).
- Plugin loading, scanning, settings writes and UI run on the message thread.
- The control panel and plugin editors are created on the thread that calls `controlPanel()`. Dorico, Bitwig and Eclectic call this from their GUI thread, which pumps messages; JUCE delivers its own messages through that pump. The driver does not create a separate GUI thread in v1. If a host calls `controlPanel` from a thread that does not pump, the panel is created but may not repaint; the fallback is a small helper process later.
- Chain changes are published to the audio thread at a buffer boundary through a lock-free command queue. No allocation, file I/O, locks or logging on the audio thread.

### ASIO message policy

Driver-to-host messages (the real driver calling the shim's `asioMessage` callback):

- `kAsioSupportsTimeInfo`, `kAsioSupportsTimeCode`, `kAsioSelectorSupported`, `kAsioEngineVersion`: answer from the host's callback, because these describe what this host/shim pair supports.
- `kAsioResetRequest`, `kAsioResyncRequest`, `kAsioLatenciesChanged`, `kAsioBufferSizeChange`, `kAsioOverload`, `kAsioMMCCommand`: forward to the host unchanged.
- Host-to-driver `ASIOFuture` calls are forwarded to the real driver, except that the shim's `outputReady()` returns `ASE_OK` without forwarding: the chain has already run by the time the host calls it, so there is nothing for the real driver to do.

### VST3 hosting

JUCE `AudioPluginFormatManager` with the GUI-enabled VST3 format (`addDefaultFormatsToManager`), so plugin editors can be opened from the control panel. Each chain is an ordered list of slots:

```
Slot { pluginPath, pluginState, bypassed, wetDry, name }
```

`name` is an optional user label for the chain list; when it is empty the panel shows the loaded plugin's name, or the bundle's file name when the plugin did not load.

The chain prepares all slots with the current sample rate and maximum buffer size from the real driver. Processing is in place, stereo, with the plugin's reported latency queried after preparation. A plug-in that exposes auxiliary or sidechain input buses (for example ZL Equalizer) is processed through a prepared buffer sized to `max(total inputs, total outputs)` channels, with the auxiliary inputs silent; JUCE requires that buffer shape, and a two-channel buffer makes such plug-ins output silence.

Plugin scanning is incremental on the panel's message thread: a cached `KnownPluginList` in `%APPDATA%\SineFold\Monitor\known-plugins.xml` is shown immediately, and a `juce::PluginDirectoryScanner` re-checks the VST3 default locations in small timer slices (a "Rescan" forces a full reload). Querying a plugin loads it in-process, so a misbehaving plugin can take the host down; files that crash during a scan are blacklisted through `dead-mans-pedal.txt`. The driver itself never scans: it loads only the paths stored in settings. A failed load marks the slot unavailable and passes audio through it. A separate control-panel executable is not required for v1; settings and the panel live in-process on the driver's UI thread.

### Settings

`%APPDATA%\SineFold\Monitor\settings.json`:

```json
{
  "version": 4,
  "realDriverName": "MOTU M Series",
  "activeChain": 0,
  "fadeMs": 20,
  "outputTrimDb": 0.0,
  "trayEnabled": true,
  "chains": [
    {
      "name": "Monitors",
      "slots": [
        { "path": "C:/.../Pro-Q 3.vst3", "state": "...", "bypassed": false, "name": "Corrective EQ" }
      ],
      "eq": {
        "preampDb": 0.0,
        "bands": [
          { "type": "peak", "frequency": 40, "gainDb": -4.6, "q": 0.6 },
          { "type": "lowShelf", "frequency": 105, "gainDb": 5.5, "q": 0.71 }
        ]
      },
      "convolution": {
        "path": "C:/Impulse Responses/harman.wav",
        "gainDb": -2.4
      }
    },
    {
      "name": "Headphones",
      "slots": [],
      "convolution": { "path": "", "gainDb": 0.0 }
    }
  ]
}
```

Settings are written atomically (temporary file + replace). Version 1 files
with `activeProfile` and `profiles` are migrated to the chain list on load.
Invalid or missing settings produce a valid default with empty chains and the
real driver unset; the control panel explains what is missing. A missing `eq`
object loads the neutral ten-band layout, and missing bands are filled from
that same default, so older files and imported chains keep working. A missing
`convolution` object loads an empty path, which keeps the stage inactive.
Chain files embed the same `eq` and `convolution` objects.

Standalone EQ profiles use `"format": "sinefold-eq"`, a `name` and the same
`eq` object. The profile reader also accepts a bare `preampDb`/`bands` object
or the `eq` member of a chain/configuration file. `profiles/` ships the
Oratory1990 preset list, one profile per preset, and the same profiles are
compiled into the driver (`Source/config/EmbeddedProfiles.cpp`) for the panel's
headphone picker; a `title` member carries the label the picker shows.

### Control panel

Opened from the host's ASIO control-panel button, on the driver-owned UI thread. It also opens in degraded mode so the user can see why the real driver is missing.

- **Device:** choose the real ASIO driver, show its sample rate/buffer/latency, open the real driver's control panel.
- **Chain:** choose the active chain; add, rename or remove chains; add slots
  from a browser that lists the installed VST3s, remove/reorder slots, open
  plugin editors (button, double-click or context menu), rename slots, bypass
  slots, show load errors. Chain edits apply at once while the host has no
  buffers open and otherwise at the next reconnect; plugin state is captured
  automatically before the rebuild, when an editor closes, and when slots are
  added or reordered. A chain-wide A/B bypass keeps the pinned delay.
- **EQ:** a card above the plug-in list shows the active chain's native EQ:
  response graph, overshoot above 0 dB, preamp, Normalise and ten band editors
  with Oratory1990 filter types. It is always active and always processes after
  the VST slots; edits apply immediately under a running stream. **Import** and
  **Export** transfer a standalone `sinefold-eq` JSON profile; chain and
  configuration transfer keep embedding the same EQ object. **Headphones** opens
  a searchable list of the Oratory1990 profiles compiled into the driver and
  loads the chosen one into the active chain.
- **Convolution:** a card below the EQ shows the active chain's convolution
  stage: the loaded impulse-response file name, a log-frequency magnitude graph
  with above-0 dB shading, the peak readout, **Load IR**, **Clear** and
  **Normalise**. It processes after the EQ, adds no latency and is skipped when
  no file is loaded. Load, clear and normalise apply immediately under a
  running stream; chain and configuration transfer keep the path and gain.
- **Switching:** fade time and output trim controls, latency and clip state.
- **Transfer:** export or import the complete configuration, or one chain as a
  standalone JSON file.
- **Status:** chain loaded/bypassed/failed, real driver connected, last error.
- **Attribution:** a centred credit line under the status strip, "Thanks to
  Oratory1990 for Headphone Profiles", opens the Oratory1990 preset list in the
  browser.

Switching is also available through a tray icon if the host allows it.

### Failure behavior

- Real driver fails to load or init: `init` succeeds in degraded mode with zero channels and a clear error. The control panel opens and explains what to fix.
- Real driver disappears or stops: forward the notification; audio cannot continue without hardware, so report the error. Do not silently switch to another device.
- A plugin fails to load or prepare: bypass that slot, keep the rest of the chain running, show the error.
- The whole chain fails: bypass the chain, pass audio through dry, show the error. Never mute the host.
- A chain is missing: fall back to an empty chain.
- Settings are corrupt: back up the file, start with an empty chain, report it.

### Driver registration and installation

Development install script `tools/install.ps1`:

- Copy `SineFoldMonitorAsio.dll` to `%ProgramFiles%\SineFold\Monitor\`.
- Register COM: `HKLM\SOFTWARE\Classes\CLSID\{GUID}\InprocServer32` = DLL path.
- Register ASIO: `HKLM\SOFTWARE\ASIO\SineFold Monitor` with `CLSID` and `Description`.
- Provide `tools/uninstall.ps1` to remove the entries and files.
- Refuse to copy while a host process has the DLL loaded, with a clear message.
- No reboot required.

The DLL exports the COM entry points the SDK's Windows loader uses (`DllGetClassObject`, `DllCanUnloadNow`, `DllRegisterServer`, `DllUnregisterServer`); the ASIO device is a registered COM in-proc server.

### Logging

A small lock-free ring buffer on the audio thread is drained by the message thread into `%LOCALAPPDATA%\SineFold\Monitor\log.txt`. Logging is capped and rotated. No logging calls that can block on the audio thread.

## Testing

### Automated, no hardware

- Fake real driver implementing `IASIO`, with controllable channels, sample rate, buffer size, callbacks and latency.
- Pass-through is bit-exact for Float32 and Int32 when the chain is inactive.
- Inputs are not modified.
- Buffer index and time info are forwarded.
- Sample-rate and buffer-size queries are forwarded.
- Reset and latency-change messages are forwarded.
- A missing real driver yields degraded init, zero channels and a useful error.
- Chain switching crossfades and does not click.
- Missing plugin leaves the slot bypassed and audio flowing.
- `getLatencies` reports real latency plus the pinned maximum chain latency.
- The native EQ matches the RBJ/AutoEq response for peak and shelf bands, is
  bit-exact when neutral, scales by the preamp, normalises to 0 dB peak, and
  accepts parameter changes while a stream is running. An EQ-only chain is
  active but reports zero latency.
- The convolution analysis resolves a delta impulse as flat and 0 dB, tracks a
  scaled delta, normalises the peak to 0 dB and resamples across rates. The
  processor is bit-exact when inactive, passes a delta IR, applies the stored
  gain, reports a missing file, and keeps zero latency in a monitor chain.
- Settings and chain files round-trip the convolution path and gain; corrupt
  settings recovery is unchanged.
- Registration functions produce the expected registry values (tested against a temporary key).

### Manual integration

- Dorico, Bitwig and Eclectic each select SineFold Monitor and play audio.
- A loopback measurement confirms the chain is applied on output and absent on input.
- A recorded take is bit-identical to the input (no correction printed).
- Buffer sizes 64/128/256/512 and sample rates 44.1/48/96 kHz.
- Pull the USB cable, close and reopen the host, change sample rate while running.
- Switch chains while audio is playing; no click, no crash.
- Verify reported latency against a loopback measurement.

## Phases

### Phase 0 - Project skeleton

CMake project, presets, JUCE and ASIO SDK submodules, test runner, docs. Exit: `cmake --preset win-x64` configures and the empty test binary runs.

### Phase 1 - Pass-through driver

`IASIO` implementation, real-driver loader, zero-copy router, registration, dev install script, degraded startup. No VSTs. Exit: the driver appears in the ASIO device list and Dorico/Bitwig/Eclectic play bit-exact audio through the M2.

**Status:** implemented and covered by the headless suite. Manual host integration is pending installation.

### Phase 2 - Chain and named chains

VST3 chain, user-named chains, fade switching, latency reporting, fail-open. Exit: a corrective EQ is audible in all three apps and a recorded take is unprocessed.

### Phase 3 - Control panel and settings

Device/chain UI, plugin editors, persistence, chain and configuration
import/export, tray switching. Exit: the user can configure the whole tool
without editing JSON.

### Phase 3.5 - Convolution stage

Optional per-chain impulse-response convolution after the EQ, with a magnitude
graph, peak readout and Normalise, plus immediate live updates. Exit: an IR
loaded from the panel is audible after the EQ with no added latency.

### Phase 4 - Hardening

Sample-rate/buffer churn, device disconnect, plugin failures, long-run stability, latency measurement, installer. Exit: a full working day without a crash or a silent failure.

## Risks and mitigations

| Risk | Mitigation |
|------|------------|
| Plugin crash takes down the DAW | Start with known-good EQ plugins; design the chain boundary so an out-of-process engine can replace it later |
| Added latency unpleasant | Prefer minimum-phase EQ and zero-latency convolution; match chain latencies; warn above 10 ms; keep no buffers of our own |
| Real driver rejects our buffer size | Forward exactly; expose the real control panel; fail with a clear error |
| Host refuses the virtual driver | Test Dorico/Bitwig/Eclectic early in Phase 1, before DSP work |
| Chain edits glitch audio | Publish changes at buffer boundaries; never load/allocate on the audio thread |
| Correction recorded | Process outputs only; integration test records a dry take |
| Licensing blocks distribution | Personal/GPL development only until JUCE and ASIO routes are chosen |
| Windows Audio still uncorrected | Document Equalizer APO as the companion for non-ASIO apps |

## Decisions made

- Product name: **SineFold Monitor**. Driver display name: **SineFold Monitor**. DLL: `SineFoldMonitorAsio.dll`.
- In-process chain hosting for v1. Out-of-process only if crash isolation or multi-client becomes a requirement.
- Output-only processing; inputs bit-exact.
- Stereo chain on output channels 1-2; other channels pass through.
- User-named chains (any number), manual switch, 20 ms fade, latency pinned to the maximum chain latency.
- Chains and the complete configuration can be exported to and imported from JSON; a chain import adds a uniquely named chain.
- A native ten-band EQ is built into every chain and runs after the VST slots.
  It uses RBJ biquad coefficients with the AutoEq/JUCE Q convention, targeted at
  Oratory1990 profiles, and is zero latency. It has no bypass; a neutral EQ is
  skipped for bit-exactness. Its parameters apply immediately at a block
  boundary, unlike structural VST changes.
- An optional convolution stage follows the EQ on every chain. It uses JUCE's
  zero-latency partitioned engine, supports mono or stereo IRs, and is skipped
  when no path is stored. IR files are loaded and analysed on the message
  thread; the audio thread only installs preallocated responses. The panel
  graphs the magnitude response, reports the peak and normalises it to 0 dB.
- Degraded init when the real driver is missing, so the control panel remains reachable.
- The panel opens on the host's ASIO control-panel thread; v1 assumes that thread pumps messages (true for Dorico, Bitwig and Eclectic).
- Dry path is bit-exact; an active chain converts through float.
- Sample-rate change under a running stream gates the chain dry until the next `createBuffers`.
- 64-bit only in v1.
- JUCE 8.0.15 and ASIO SDK 2.3 pinned as submodules.
- Personal/GPLv3 development; distribution licensing deferred.
