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
  latency, per-profile delay.
- `Source/chain/VstChain.*` - VST3 hosting and in-place processing.
- `Source/config/Settings.*` - JSON settings under
  `%APPDATA%\SineFold\Monitor`.
- `Source/ui/ControlPanel.*` - in-process control panel; opens on the host's
  ASIO control-panel thread.
- `tests/` - headless suite and `sinefold_hosttest` hardware smoke test.
- `tools/install.ps1`, `tools/uninstall.ps1` - development install.

## Invariants

- Inputs are never modified.
- Output channels other than 1-2 are never modified.
- An inactive/empty chain is bit-exact.
- No allocation, locks, file I/O or logging on the audio thread.
- Reported latency is the pinned maximum of both profiles.
- Sample-rate change under a running stream gates the chain dry until the
  next `createBuffers`.
