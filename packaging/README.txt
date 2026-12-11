SineFold Monitor @VERSION@ (pre-release)
=========================================

A virtual ASIO driver for Windows that hosts a monitoring chain - VST3
plug-ins, a native 10-band EQ and optional convolution - between your ASIO
host and your audio interface. Set it up once and every ASIO application
hears the same correction.

Inputs and all output channels except 1-2 pass through untouched, so the
correction is heard in the room or on headphones but never recorded.

Project and source: https://github.com/sinefold/AsioMonitor


Requirements
------------

- Windows 10 or 11, 64-bit.
- A 64-bit ASIO host application (DAW, notation app, live-performance host).
- An audio interface with its own ASIO driver installed.
- Administrator rights once, for installation.

The package includes the Microsoft Visual C++ 2015-2022 x64 runtime and
installs it only if it is missing.


Install
-------

1. Extract this zip to a folder you can keep (for example Documents).
   Do not run the files from inside the zip.

2. Double-click install.cmd and approve the Windows administrator prompt.

3. Choose your audio interface's ASIO driver from the list. This is the real
   driver SineFold Monitor will load, for example "MOTU M Series". If your
   interface is not listed, install its ASIO driver first.

4. Open your ASIO application, select "SineFold Monitor" as its ASIO device,
   and open the application's ASIO control panel to reach the SineFold panel.
   If the application was already running, close and reopen it.

To install without prompts from an elevated prompt:

   powershell -ExecutionPolicy Bypass -File install.ps1 -RealDriverName "MOTU M2" -Quiet


First setup
-----------

Headphone correction: in the EQ card press "Headphones", search for your model
and load a preset from the built-in Oratory1990 list (1,067 presets).

Room correction: measure and design the correction in REW (Room EQ Wizard,
https://www.roomeqwizard.com/), export the correction as a WAV impulse
response, and load it with "Load IR" in the convolution card. Alternatively
enter REW's filter list by hand in the native 10-band EQ.

Add VST3 plug-ins with "Add plug-in". They run before the native EQ and the
convolution. Use "Save state" after changing a plug-in.

Create one chain per headphone or room in the chain bank, and switch between
them from the panel or the tray icon. "Bypass chain" gives an instant A/B
against uncorrected audio without changing the timing.


Settings
--------

Your chains, EQ, convolution and driver choice are stored in:

   %APPDATA%\SineFold\Monitor\settings.json

Close the ASIO application before changing the real driver or the plug-in
chain. EQ and convolution edits apply while audio is playing.


Uninstall
---------

Double-click uninstall.cmd and approve the administrator prompt. Your saved
chains and settings are kept by default; answer yes at the prompt to delete
them as well.


Troubleshooting
---------------

"Could not replace the installed driver":
   An ASIO application is still using it. Close every ASIO host (including
   tray applications) and run install.cmd again.

No ASIO drivers are listed:
   Install the ASIO driver that came with your audio interface first.

The device does not appear in the host:
   Make sure the host is 64-bit, then close and reopen it. The driver is
   registered for 64-bit ASIO hosts on Windows 10/11.

Windows SmartScreen or "Windows protected your PC":
   This build is unsigned, so Windows may warn. Choose "More info" and
   "Run anyway" if you downloaded the zip from the official GitHub releases
   page. Compare the SHA-256 checksum published with the release.

No sound after switching drivers:
   Open the SineFold control panel, check that the real driver is connected
   and that the correct output channels are selected in the host.


Licence
-------

SineFold Monitor is free software under the GNU Affero General Public
License, version 3. The full licence is in LICENSE.txt in this folder.

The corresponding source code for this exact version is available at:

   https://github.com/sinefold/AsioMonitor/tree/v@VERSION@

Third-party components and attribution (JUCE, the Steinberg ASIO and VST3
SDKs, and the Oratory1990 preset data) are listed in THIRD-PARTY-NOTICES.txt.
The Oratory1990 measurements are not covered by the AGPL, and commercial use
of those measurements is not permitted.

This program is distributed in the hope that it will be useful, but WITHOUT
ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
FITNESS FOR A PARTICULAR PURPOSE. See the AGPLv3 for details.

SineFold Monitor is an independent project and is not affiliated with
Oratory1990, REW, Steinberg or any audio interface manufacturer.
