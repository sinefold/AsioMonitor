# SineFold Monitor - source map

- `Source/asio/ShimDriver.*` - `IASIO` implementation, state forwarding,
  zero-copy buffer sharing, degraded startup, chain-bank wiring.
- `Source/asio/RealDriverHost.*` - enumerates and opens the real ASIO driver
  through the SDK's COM loader.
- `Source/asio/SampleConvert.*` - ASIO native sample formats to/from float.
- `Source/asio/Registration.*`, `Source/asio/ComEntry.cpp` - COM class factory
  and `HKLM\SOFTWARE\ASIO` registration.
- `Source/chain/OutputChain.h` - audio-thread processing boundary.
- `Source/chain/ChainBank.*` - the named chain bank: crossfade between the
  active and requested chain, pinned latency, per-chain delay, and a dry A/B
  bypass that keeps the pinned delay.
- `Source/chain/MonitorChain.*` - one named chain: the VST3 slots, then the
  native zero-latency EQ, then the optional zero-latency convolution stage.
  Latency is the VST slots' latency; both native stages add none.
- `Source/chain/VstChain.*` - VST3 hosting and in-place processing. Uses the
  GUI-enabled formats so the panel can open plugin editors. Plug-ins with
  auxiliary/sidechain input buses get a prepared multichannel buffer with the
  extra inputs silent, as JUCE requires.
- `Source/dsp/Eq.*` - the native per-chain EQ: RBJ/AutoEq-compatible peaking
  and shelving biquads, magnitude response, peak/overshoot calculation and
  preamp normalisation. `EqProcessor` is audio-thread safe, parameter-only
  (settings are atomics picked up at a block boundary) and zero latency.
- `Source/dsp/Convolution.*` - the optional native convolution stage after the
  EQ: WAV/AIFF/FLAC impulse-response loading, resampling, magnitude-response
  analysis, peak/normalisation calculation and a zero-latency
  `juce::dsp::Convolution` wrapper. Impulse-response changes are built on the
  message thread and handed to the audio thread through preallocated slots.
- `Source/config/Settings.*` - JSON settings under
  `%APPDATA%\SineFold\Monitor`, including the chain list, per-chain EQ and
  convolution settings, legacy profile migration, single-chain import/export
  files and standalone `sinefold-eq` profile files.
- `Source/config/ChainModel.*` - slot reorder and bypass edits plus chain
  add/remove/rename helpers shared by the panel and tests.
- `Source/ui/ControlPanel.*` - in-process control panel; opens on the host's
  ASIO control-panel thread. Owns the tray icon. The panel uses a card layout:
  device picker, monitoring controls, chain bank, native EQ, convolution and
  the plug-in chain, with a live status strip at the bottom. The chain list
  shows slot names, opens editors on double-click, renames on right-click and
  reorders by dragging; the chain selector adds, removes and renames chains and
  imports or exports chains and the complete configuration.
- `Source/ui/EqPanel.*` - the EQ card above the chain list: log-frequency graph
  with above-0 dB shading and overshoot readout, preamp, Normalise button,
  ten band editors (type, frequency, gain, Q) and Import/Export for standalone
  EQ profiles. Edits are pushed to the live `EqProcessor` immediately.
- `Source/ui/ConvolutionPanel.*` - the convolution card below the EQ: response
  graph with above-0 dB shading and peak readout, impulse-response file name,
  Load IR, Clear and Normalise buttons. Edits are pushed to the live
  `ConvolutionProcessor` immediately.
- `Source/ui/PluginBrowser.*` - "Add plug-in" window: incremental scan of the
  VST3 default locations with search, cached in `known-plugins.xml` next to the
  settings file. Querying a plugin loads it in the host process.
- `Source/ui/SineFoldLookAndFeel.*` - shared flat dark theme and palette for the
  control panel and plug-in browser. Buttons, combo boxes, sliders, switches,
  scrollbars and tooltips are drawn without gradients or bevels.
- `Source/ui/TrayIcon.*` - taskbar icon listing every chain, plus "Open control
  panel".
- `tests/` - headless suite and `sinefold_hosttest` hardware smoke test.
- `tools/install.ps1`, `tools/uninstall.ps1` - development install.

## Invariants

- Inputs are never modified.
- Output channels other than 1-2 are never modified.
- An inactive/empty chain is bit-exact, including a chain whose native EQ is
  neutral (all band gains 0 dB and preamp 0 dB) and whose convolution has no
  impulse response.
- No allocation, locks, file I/O or logging on the audio thread.
- The native EQ is zero latency, always processes after the VST slots, and has
  no bypass. EQ and preamp edits apply immediately, even under a running
  stream; slot order and bypass still wait for a reconnect.
- The convolution stage is zero latency, follows the EQ and has no bypass of
  its own; an empty impulse-response path skips it. Loading, clearing and
  normalising are prepared on the message thread and apply at a block
  boundary, even under a running stream.
- Reported latency is the pinned maximum of every chain's VST latency; neither
  the EQ nor the convolution contributes latency.
- The device picker lists real ASIO drivers only; the shim never offers itself as
  its own hardware source.
- Chain order and bypass are persisted. Add, remove, reorder and bypass changes
  apply on the next device reconnect; when the host has no buffers open the panel
  also rebuilds the chain bank right away after structural edits, so pinned
  latency cannot change under a running stream.
- Plugin state is captured into the settings before a rebuild, when an editor
  window closes, and when slots are added or reordered, so a rebuild keeps the
  current sound. Capture is skipped while an edit waits for a reconnect, because
  the slot indices would not line up.
- Editor windows are hidden on close, not destroyed; the panel re-shows the same
  window instead of asking the plugin for a second editor. Windows are dropped
  whenever a chain rebuild creates new plugin instances.
- The tray icon lives in the host process and is created when the driver
  initialises, so opening the panel is not required. Its menu lists the current
  chains.
- The chain A/B bypass is transient: it delays the dry signal by the pinned
  latency and resets when the driver is reloaded.
- Sample-rate change under a running stream gates the chain dry until the
  next `createBuffers`.
