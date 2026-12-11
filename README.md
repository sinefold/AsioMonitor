# SineFold Monitor

A virtual ASIO driver that hosts a VST3 monitoring chain between an ASIO
application and a real ASIO interface. Inputs pass through untouched; the
chain processes outputs only, so correction is heard but never recorded.

## Status

Working pass-through driver, VST3 chain, a user-defined list of named chains,
a native zero-latency per-chain EQ, an optional zero-latency per-chain
convolution stage, and an in-process control panel with drag reordering,
per-slot bypass, chain management, configuration/chain import and export, and a
tray switcher.
Verified against the MOTU M Series ASIO driver with the headless host test;
manual integration in Dorico, Bitwig and Eclectic is still to do.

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
3. Use the **Chain bank** selector to choose the active chain. **New chain**
   adds another chain (for example one per headphone model), **Rename**
   renames it and **Remove** deletes it. At least one chain always remains.
4. Add VST3 plug-ins to the active chain with **Add plug-in**, open their
   editors, and click **Save state** to persist what you changed. Plug-ins
   with auxiliary or sidechain input buses are supported; the extra inputs are
   fed silence.
5. Each chain also has a native EQ above the plug-in list. It always runs
   after the VST slots and adds no latency. The quickest way to set it up is
   **Headphones**: pick a model from the built-in Oratory1990 list, searchable
   by make or model, and its profile replaces the active chain's EQ. To enter
   one by hand, use the ten bands: choose **PEAK**, **LOW SHELF** or
   **HIGH SHELF**, then type the frequency, gain and Q. The graph shades any
   part above 0 dB and the readout shows the overshoot; **Normalise** sets the
   preamp so the highest point sits at 0 dB. **Import** and **Export** in the
   EQ card move a standalone EQ profile (JSON); importing replaces the active
   chain's EQ. EQ edits apply immediately, even while audio is playing. Chain
   and configuration import/export also carry the EQ.
6. Below the EQ, the convolution card loads a WAV, AIFF or FLAC impulse
   response with **Load IR**. It runs after the EQ and adds no latency. The
   graph shows the magnitude response, the readout shows the peak, and
   **Normalise** scales the response so its highest point sits at 0 dB.
   **Clear** removes it. Loading, clearing and normalising apply immediately,
   even while audio is playing. Chain and configuration import/export carry the
   impulse-response path and gain.
7. Drag chain rows to reorder them; select a row and use **Bypass** to
   exclude it. Order and bypass are saved and take effect when the device is
   reconnected, so the pinned latency never changes under a running stream.
8. Switch chains from the panel or the tray icon. Switching crossfades and
   keeps latency pinned to the slowest chain.
9. Use **Bypass chain** for an instant A/B against uncorrected audio. The dry
   path keeps the same pinned delay, so timing does not jump.
10. **Export config** and **Import config** move the complete
    configuration (real driver, chains, slot states, EQ, convolution and global
    settings) as one JSON file. **Export** and **Import** in the chain card move
    a single chain, including its EQ and convolution; importing adds it under a
    unique name and makes it active.
11. Restart the host (or reconnect the device) after adding/removing/reordering
    plug-ins or chains, changing bypass, importing a configuration, or changing
    the real driver; the chain is loaded when the device opens. EQ and
    convolution edits do not need a reconnect.

The tray icon belongs to the ASIO host process that loads the driver; it
appears when a host initialises SineFold Monitor, even if the control panel has
never been opened. Windows 11 usually puts new tray icons in the overflow menu,
so check the `^` chevron or pin the icon. If several ASIO hosts use the driver
at once, each host shows its own tray icon.

The driver processes output channels 1-2 and leaves every other channel and
all inputs untouched. An empty chain is bit-exact. The native EQ is only
active when a band has gain or the preamp is not 0 dB, and the convolution is
only active when an impulse response is loaded, so adding unused native stages
does not colour an otherwise empty chain.

## Settings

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
      "slots": [],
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
    { "name": "Headphones", "slots": [], "convolution": { "path": "", "gainDb": 0.0 } }
  ]
}
```

Each slot is `{ "path": "...vst3", "state": "<base64>", "bypassed": false,
"wetDry": 1.0, "name": "" }`. A chain without an `eq` object gets the neutral
ten-band layout; bands beyond those present in the array are filled with the
same defaults. `type` accepts `peak`, `lowShelf` (or `LOW_SHELF`) and
`highShelf` (or `HIGH_SHELF`), which covers the Oratory1990 filter types. A
chain without a `convolution` object gets an empty path, which keeps the stage
inactive; `gainDb` is the Normalise/trim applied to the loaded impulse
response. The panel edits the paths, states, EQ and convolution; editing the
file by hand works too. Version 1 files with `activeProfile` and `profiles` are
migrated automatically on load.

Exported chain files use the same slot shape and include the EQ and
convolution:

```json
{
  "format": "sinefold-chain",
  "version": 3,
  "name": "HD 600",
  "slots": [],
  "eq": { "preampDb": 0.0, "bands": [] },
  "convolution": { "path": "C:/Impulse Responses/hd600.wav", "gainDb": -5.5 }
}
```

The EQ card's **Export** writes a standalone profile, and **Import** reads one
back. `profiles/` ships the full Oratory1990 preset list as profiles, one per
preset, for example `profiles/Oratory1990-Sennheiser-HD600.json` (shortened
here):

```json
{
  "format": "sinefold-eq",
  "version": 1,
  "name": "Oratory1990-Sennheiser-HD600",
  "title": "Sennheiser HD600",
  "eq": {
    "preampDb": -9.3,
    "bands": [
      { "type": "peak", "frequency": 20, "gainDb": 4.0, "q": 1.1 },
      { "type": "peak", "frequency": 97, "gainDb": -2.5, "q": 0.7 },
      { "type": "lowShelf", "frequency": 105, "gainDb": 5.5, "q": 0.71 }
    ]
  }
}
```

`title` is the label the **Headphones** picker shows; `name` matches the file
name. The same profiles are also compiled into the driver, so the picker lists
them without `profiles/` being installed. `Source/config/EmbeddedProfiles.cpp`
is generated from `profiles/` by `tools/embed-oratory-profiles.py`; re-run that
script after changing the profiles (the headless suite fails if the two copies
disagree).

Presets and measurements are by Oratory1990
([preset list](https://www.reddit.com/r/oratory1990/wiki/index/list_of_presets/));
the panel links to that list at the bottom of the window. Commercial use of
those measurements is not permitted.

A profile import accepts the full `sinefold-eq` file, a bare
`{ "preampDb": ..., "bands": [...] }` object, or the `eq` object from a chain
or configuration file. `gain` is accepted as an alias for `gainDb`, and
`LOW_SHELF`/`HIGH_SHELF` are accepted for the filter type.

## Hardware smoke test

With no other ASIO host open:

```pwsh
$env:SINEFOLD_REAL_DRIVER = "MOTU M Series"
.\build\win-x64\Release\sinefold_hosttest.exe .\build\win-x64\Release\SineFoldMonitorAsio.dll
```

Add `--panel` to open the control panel for ten seconds. The test loads the
DLL directly, so it does not need the driver to be registered.
