# SineFold Monitor

A virtual ASIO driver for Windows that puts a monitoring chain — VST3 plug-ins, a
native 10-band EQ and optional convolution — between your ASIO host and your audio
interface. Set it up once and every ASIO application hears the same correction.

Correction you hear, never a correction you record: inputs and all output channels
except 1–2 pass through untouched.

[Download for Windows](https://github.com/sinefold/AsioMonitor/releases) ·
[Project page](https://sinefold.github.io/AsioMonitor/) ·
[Build from source](#build)

<img src="web/images/signal-flow.svg" width="900" alt="Signal flow: an ASIO host such as a DAW calls SineFold Monitor, which loads the real ASIO driver for an interface such as a MOTU M2 and sends audio to monitors or headphones. Inputs and output channels 3 and above bypass the monitor chain untouched.">

## What it is

Corrective EQ usually lives in a DAW's monitor FX, or in Equalizer APO for Windows
audio. Neither reaches ASIO applications that don't host the correction themselves.
SineFold Monitor closes that gap: a virtual ASIO driver that the host talks to as if
it were the interface, hosting the chain in the host process on the way to the real
driver. Any 64-bit ASIO host sees a single ASIO device, with no per-application routing,
and only outputs 1–2 are ever processed.

Because the driver shares the interface's buffers and runs the chain synchronously in
the host process, it adds no buffering of its own. Reported latency is only what the
plug-ins add; the native EQ and convolution are zero-latency. An inactive or empty
chain is bit-exact, so adding the driver never colours an uncorrected signal.

## Features

- **Native 10-band EQ** — peaking, low-shelf and high-shelf filters with frequency,
  gain and Q, plus a preamp. A live response graph shades anything above 0 dB;
  **Normalise** sets headroom in one click. It uses the same Q convention as
  AutoEq/JUCE, so Oratory1990 values give the expected response.
- **Built-in headphone presets** — the full Oratory1990 list (1,067 presets) is
  compiled into the driver. Search by make or model and the preset replaces the active
  chain's EQ, with its band count and preamp shown.
- **Zero-latency convolution** — load a WAV, AIFF or FLAC impulse response, resampled
  to the stream rate. The panel graphs the magnitude response and normalises the peak
  to 0 dB. Handy for room correction from REW.
- **VST3 monitoring chain** — add any installed VST3 plug-in, open its editor, reorder
  slots by dragging, bypass per slot and save the plug-in state with the chain.
  Plug-ins with auxiliary or sidechain input buses are supported; the extra inputs are
  fed silence.
- **Named chain bank** — one chain per headphone or room (for example Monitors, HD 650,
  ATH-M50x). Chains switch with a 20 ms crossfade, and latency stays pinned to the
  slowest configured chain, so timing never jumps.
- **Instant A/B bypass** — **Bypass chain** drops to the dry signal through the same
  pinned delay, so you can compare corrected and uncorrected audio without a timing
  shift.
- **Tray switcher** — the tray icon lists every chain and opens the control panel. It
  lives in the host process and appears even if the panel was never opened.
- **Import and export** — move a single chain, a standalone EQ profile or the complete
  configuration as JSON. Settings persist in `%APPDATA%\SineFold\Monitor`.
- **Live edits** — EQ, preamp and impulse-response changes apply while audio plays; slot
  and chain changes take effect on the next device reconnect.
- **Fails open** — if a chain cannot load, the driver passes dry audio instead of going
  silent, and the control panel stays available to explain why.
- **User-mode driver** — a COM DLL registered under `HKLM\SOFTWARE\ASIO`. No kernel
  driver or driver signing; administrator rights are needed once, to install.

## Use cases

### Room correction with REW

Measure the room with [REW (Room EQ Wizard)](https://www.roomeqwizard.com/), design the
correction there, and bring the result into SineFold Monitor as an impulse response:
export the correction as a WAV from REW and load it with **Load IR** in the convolution
card, then normalise the peak. Alternatively enter REW's filter list by hand in the
native 10-band EQ (**PEAK**, **LOW SHELF**, **HIGH SHELF**). Either way the correction
applies to every ASIO app using the driver, and you can keep a separate chain per
listening position or speaker set.

REW is free room-acoustics software by John Mulcahy: <https://www.roomeqwizard.com/>.

### Headphone correction with Oratory1990

SineFold Monitor ships with the complete [Oratory1990 preset
list](https://www.reddit.com/r/oratory1990/wiki/index/list_of_presets/) built in. Press
**Headphones** in the EQ card, search for your model, and load the preset — ten bands
and preamp replace the active chain's EQ. Because each chain keeps its own EQ, switching
between headphones from the panel or tray icon applies the right correction immediately.

Presets and measurements are by Oratory1990 ([preset list and
wiki](https://www.reddit.com/r/oratory1990/wiki/index/list_of_presets/)); commercial use
of those measurements is not permitted. SineFold Monitor is not affiliated with
Oratory1990.

## Screenshots

<img src="web/images/Main.png" width="880" alt="SineFold Monitor control panel showing the device picker, monitoring controls, chain bank, native EQ with response graph and ten bands, convolution card and VST3 plug-in list.">

*The control panel: device and monitoring controls, chain bank, native EQ, convolution
and the VST3 chain, with a live status strip.*

| Headphone presets | Tray switcher |
| --- | --- |
| <img src="web/images/Headphones.png" width="430" alt="Headphone presets window listing Oratory1990 profiles with a search field, band counts and preamp values."> | <img src="web/images/Systray.png" width="320" alt="Tray menu listing the chains Monitors, Audio-Technica ATH-M50X, Sennheiser HD650 and HifiMan HE400se, plus Open control panel."> |
| The built-in picker searches the full Oratory1990 list and loads a preset in one click. | Switch chains from the tray icon, without opening the host. |

## Status

Working pass-through driver, VST3 chain, a user-defined list of named chains, a native
zero-latency per-chain EQ, an optional zero-latency per-chain convolution stage, and an
in-process control panel with drag reordering, per-slot bypass, chain management,
configuration/chain import and export, and a tray switcher. Verified against the MOTU M
Series ASIO driver with the headless host test; manual integration in Dorico, Bitwig and
Eclectic is still to do.

A 0.1.0 pre-release is available as a zip on the
[releases page](https://github.com/sinefold/AsioMonitor/releases). The build is unsigned,
so expect a SmartScreen prompt. The first release focuses on the driver, chain bank, EQ,
convolution and tray switcher; manual integration testing in Dorico, Bitwig and Eclectic
is still to do.

The static landing page for the repo is in [`web/`](web/index.html) and is deployed to
GitHub Pages by `.github/workflows/pages.yml`; set the repository's Pages source to
**GitHub Actions** once to enable it.

## Download and install

The packaged build is a zip with the driver, double-click install and uninstall scripts,
the licence and notices, and the Visual C++ runtime. It needs no Git, Visual Studio or
CMake.

1. Download `SineFoldMonitor-<version>-win-x64.zip` from the
   [releases page](https://github.com/sinefold/AsioMonitor/releases) and extract it.
2. Double-click `install.cmd` and approve the administrator prompt.
3. Choose your interface's ASIO driver when the installer asks.
4. Select **SineFold Monitor** as the ASIO device in your host, then open its ASIO control
   panel for the SineFold panel.

The installer copies the driver to `%ProgramFiles%\SineFold\Monitor`, registers it under
`HKLM\SOFTWARE\ASIO`, and updates the existing `settings.json` without replacing your
chains. `uninstall.cmd` removes the driver but keeps your chains unless you ask it to
delete them.

Each release publishes a `.sha256` file for the zip. Packages are also built locally with
`tools/package.ps1`; there is no packaging workflow.

## Requirements

To run:

- Windows 10 or 11, x64 (no 32-bit build in v1)
- A 64-bit ASIO host application
- An audio interface with an ASIO driver
- Administrator rights once, for installation
- VST3 plug-ins are optional; the native EQ and convolution need none

To build: Visual Studio 2022 and CMake 3.27+. The packaged installer includes
the Microsoft Visual C++ 2015-2022 x64 runtime and adds it only if missing.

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

The built DLL alone is not enough: hosts read the installed copy from
`%ProgramFiles%\SineFold\Monitor` and the registration under
`HKLM\SOFTWARE\ASIO`.

## Package a release

Packages are built locally, not by CI:

```pwsh
pwsh tools/package.ps1
```

This builds and tests Release, stages the driver with `packaging/install.cmd`,
`packaging/install.ps1`, the uninstallers, the licence, third-party notices and
`vc_redist.x64.exe`, then writes
`dist/SineFoldMonitor-<version>-win-x64.zip` and its `.sha256`. Upload both to a
GitHub release with `gh release create`. `-SkipBuild -SkipTests` reuses the
current build, and `-NoRedist` leaves the runtime out of the zip.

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

## Design and plan

- `docs/superpowers/specs/2026-12-09-monitor-shim-design.md`
- `docs/superpowers/plans/2026-12-09-monitor-shim.md`
- `docs/monitor-notes.md` — source map and invariants

## Licence

SineFold Monitor is free software under the GNU Affero General Public License,
version 3. See [LICENSE](LICENSE) for the full text.

The corresponding source for a packaged build is this repository; check out the
release tag and run `git submodule update --init --recursive` to fetch JUCE and
the ASIO SDK. Third-party components and attribution are listed in
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md). The Oratory1990 preset data is
not covered by the AGPL, and commercial use of those measurements is not
permitted.
