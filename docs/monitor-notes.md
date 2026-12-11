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
- `Source/config/EmbeddedProfiles.*` - the reference EQ profiles compiled into
  the driver, so the headphone picker works without the files on disk.
  `EmbeddedProfiles.cpp` is generated from `profiles/` by
  `tools/embed-oratory-profiles.py` and is committed, so a normal build needs no
  Python; re-run the script after changing the profiles.
- `Source/config/ChainModel.*` - slot reorder and bypass edits plus chain
  add/remove/rename helpers shared by the panel and tests.
- `Source/ui/ControlPanel.*` - in-process control panel; opens on the host's
  ASIO control-panel thread. Owns the tray icon. The panel uses a card layout:
  device picker, monitoring controls, chain bank, native EQ, convolution and
  the plug-in chain, with a live status strip at the bottom and, beneath it, a
  centred credit line linking to the Oratory1990 preset list. The chain list
  shows slot names, opens editors on double-click, renames on right-click and
  reorders by dragging; the chain selector adds, removes and renames chains and
  imports or exports chains and the complete configuration.
- `Source/ui/EqPanel.*` - the EQ card above the chain list: log-frequency graph
  with above-0 dB shading and overshoot readout, preamp, Normalise button,
  ten band editors (type, frequency, gain, Q) and Import/Export for standalone
  EQ profiles, plus a Headphones button that opens the built-in picker. Edits
  are pushed to the live `EqProcessor` immediately.
- `Source/ui/HeadphoneBrowser.*` - "Headphone presets" window: search box,
  list of the embedded profiles with their band count and preamp, and Load.
  Deliberately shaped like the plug-in browser; choosing a profile replaces the
  active chain's EQ and closes the window.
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
- `web/` - static GitHub Pages landing page (`web/index.html`), screenshots and
  the signal-flow diagram; deployed by `.github/workflows/pages.yml`.
- `tests/` - headless suite and `sinefold_hosttest` hardware smoke test.
- `tools/install.ps1`, `tools/uninstall.ps1` - development install.
- `tools/package.ps1` - local release packaging: builds and tests, stages the
  driver with `packaging/`, the licence, notices and Visual C++ redistributable,
  and writes the zip and SHA-256 under `dist/`.
- `packaging/` - end-user `install.cmd`/`uninstall.cmd` and PowerShell scripts
  plus the plain-text package README; copied into the release zip.
- `docs/releases/` - release notes for published packages.
- `tools/extract-oratory-preset.py` - turns one Oratory1990 preset PDF into a
  `sinefold-eq` profile, with `--preamp normalised` (the app's Normalise value,
  ported from `Source/dsp/Eq.cpp`) or `published` (as printed in the PDF). It
  can also crop the heading and filter table to PNG as evidence.
- `tools/fetch-oratory-presets.py` - the batch form: reads the wiki preset index
  (from Wayback, because reddit.com serves a challenge page to scripts),
  downloads every Dropbox PDF into `out/oratory-pdf` (resumable) and writes one
  profile per PDF into `profiles/`, plus a `manifest.json` of provenance.
- `tools/embed-oratory-profiles.py` - compiles `profiles/*.json` into the
  generated `Source/config/EmbeddedProfiles.cpp`. Run it after regenerating the
  profiles; the tests fail if the two copies disagree.

## Preset corpus

`profiles/` holds the whole Oratory1990 list as `sinefold-eq` files, one per
preset PDF, generated by `tools/fetch-oratory-presets.py`. The same profiles are
compiled into the driver (`Source/config/EmbeddedProfiles.cpp`) so the EQ card's
**Headphones** button lists them without the files being installed. Notes on
that set:

- Names are slugs taken from each PDF's "EQ setting for ..." heading, so they
  match the file names, and the `title` member holds the label the picker shows
  ("Sennheiser HD660S (linear subbass)"). Presets that share a heading are told
  apart by what their file name adds (`...-HD660S-linear-subbass`). Older sheets
  draw the heading as outlines, so those fall back to the PDF's file name.
- `preampDb` is the app's Normalise value, so it can differ from the PDF's
  printed pre-gain (that one usually includes headroom below 20 Hz, which
  `eqPeakDb` ignores because it measures from 20 Hz up).
- A preset with fewer than ten bands is written as-is; the loader fills the
  remaining slots with neutral bands.
- `LOW_PASS`/`HIGH_PASS` bands have no SineFold equivalent and are left flat;
  they are listed in the manifest's `warnings`.
- Two presets ask for more than ten bands (a 15 and a 20 band setting) and are
  not representable; they are skipped and listed in `out/oratory-pdf/failures.txt`.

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
