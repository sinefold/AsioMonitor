# SineFold Monitor

A virtual ASIO driver that hosts a VST3 monitoring chain between an ASIO
application and a real ASIO interface. Inputs pass through untouched; the
chain processes outputs only, so correction is heard but never recorded.

## Status

Working pass-through driver, VST3 chain, two profiles, and an in-process
control panel. Verified against the MOTU M Series ASIO driver with the
headless host test; manual integration in Dorico, Bitwig and Eclectic is
still to do.

Design and plan:

- `docs/superpowers/specs/2026-12-09-monitor-shim-design.md`
- `docs/superpowers/plans/2026-12-09-monitor-shim.md`

## Build

```pwsh
git submodule update --init --recursive --depth 1
cmake --preset win-x64
cmake --build --preset win-x64
ctest --preset win-x64
```

## Install for development

Run from an elevated PowerShell:

```pwsh
pwsh tools/install.ps1 -RealDriverName "MOTU M Series"
```

This copies the DLL to `%ProgramFiles%\SineFold\Monitor`, registers the
COM server and the ASIO driver, and writes a default settings file. Close
any ASIO host using the driver first. No reboot is required.

## Use

1. In the ASIO host, select **SineFold Monitor** as the ASIO device.
2. Open the host's ASIO control panel to show the SineFold Monitor panel.
3. Add VST3 plug-ins to the Monitors and Headphones chains, open their
   editors, and click **Save chain state** to persist what you changed.
4. Switch profiles from the panel. Switching crossfades and keeps latency
   pinned to the slower profile.
5. Restart the host (or reconnect the device) after adding/removing plug-ins
   or changing the real driver; the chain is loaded when the device opens.

The driver processes output channels 1-2 and leaves every other channel and
all inputs untouched. An empty chain is bit-exact.

## Settings

`%APPDATA%\SineFold\Monitor\settings.json`:

```json
{
  "version": 1,
  "realDriverName": "MOTU M Series",
  "activeProfile": "monitors",
  "fadeMs": 20,
  "outputTrimDb": 0.0,
  "profiles": {
    "monitors": { "slots": [] },
    "headphones": { "slots": [] }
  }
}
```

Each slot is `{ "path": "...vst3", "state": "<base64>", "bypassed": false,
"wetDry": 1.0 }`. The panel edits the paths and states; editing the file by
hand works too.

## Hardware smoke test

With no other ASIO host open:

```pwsh
$env:SINEFOLD_REAL_DRIVER = "MOTU M Series"
.\build\win-x64\Release\sinefold_hosttest.exe .\build\win-x64\Release\SineFoldMonitorAsio.dll
```

Add `--panel` to open the control panel for ten seconds. The test loads the
DLL directly, so it does not need the driver to be registered.
