# SineFold Monitor - source map

- `Source/asio/ShimDriver.*` - `IASIO` implementation, state forwarding,
  zero-copy buffer sharing, degraded startup, profile/chain wiring.
- `Source/asio/RealDriverHost.*` - enumerates and opens the real ASIO driver
  through the SDK's COM loader.
- `Source/asio/SampleConvert.*` - ASIO native sample formats to/from float.
- `Source/asio/Registration.*`, `Source/asio/ComEntry.cpp` - COM class factory
  and `HKLM\SOFTWARE\ASIO` registration.
- `Source/chain/OutputChain.h` - audio-thread processing boundary.
- `Source/chain/ProfileChain.*` - monitors/headphones crossfade, pinned
  latency, per-profile delay, and a dry A/B bypass that keeps the pinned
  delay.
- `Source/chain/VstChain.*` - VST3 hosting and in-place processing.
- `Source/config/Settings.*` - JSON settings under
  `%APPDATA%\SineFold\Monitor`.
- `Source/config/ChainModel.*` - slot reorder and bypass edits shared by the
  panel and tests.
- `Source/platform/HotKey.*` - shortcut description, Windows virtual-key
  mapping and global hotkey registration.
- `Source/ui/ControlPanel.*` - in-process control panel; opens on the host's
  ASIO control-panel thread. Owns the tray icon and hotkey.
- `Source/ui/PluginBrowser.*` - "Select VST3..." window: incremental scan of the
  VST3 default locations with search, cached in `known-plugins.xml` next to the
  settings file. Querying a plugin loads it in the host process.
- `Source/ui/TrayIcon.*` - taskbar icon with profile switching and "Open
  control panel".
- `tests/` - headless suite and `sinefold_hosttest` hardware smoke test.
- `tools/install.ps1`, `tools/uninstall.ps1` - development install.

## Invariants

- Inputs are never modified.
- Output channels other than 1-2 are never modified.
- An inactive/empty chain is bit-exact.
- No allocation, locks, file I/O or logging on the audio thread.
- Reported latency is the pinned maximum of both profiles.
- Chain order and bypass are persisted but applied only when the device is
  recreated, so pinned latency cannot change under a running stream.
- The tray icon and hotkey live in the host process and are created when the
  driver initialises, so opening the panel is not required. A hotkey is owned
  by the first host that registers it.
- The chain A/B bypass is transient: it delays the dry signal by the pinned
  latency and resets when the driver is reloaded.
- Sample-rate change under a running stream gates the chain dry until the
  next `createBuffers`.
