# Third-party notices

SineFold Monitor is licensed under the GNU Affero General Public License,
version 3 (see [LICENSE](LICENSE)). The downloadable package is built from this
repository, and the corresponding source is available at
<https://github.com/sinefold/AsioMonitor>.

SineFold Monitor is built with, links against or bundles the following
third-party components.

## JUCE 8.0.15

Copyright (c) Raw Material Software Limited.

JUCE is dual-licensed under the AGPLv3 and the commercial JUCE licence.
SineFold Monitor uses JUCE under the AGPLv3. The JUCE source is in
`libs/JUCE`, and its full licence text and dependency list are in
`libs/JUCE/LICENSE.md`. JUCE itself bundles further components (for example
Ogg Vorbis, FLAC and the VST3 SDK) under their own licences; see the licence
files next to each component.

<https://juce.com>

## Steinberg ASIO SDK 2.3

Copyright (c) 2025 Steinberg Media Technologies GmbH. All rights reserved.

The ASIO SDK is licensed under the Steinberg ASIO License, or alternatively
under the GNU General Public License version 3. SineFold Monitor uses it under
the GPLv3 option. The SDK source is in `libs/asiosdk`, and its full licence
text is in `libs/asiosdk/LICENSE.txt`.

<https://www.steinberg.net/developers/>

## VST3 SDK (bundled with JUCE)

Copyright (c) Steinberg Media Technologies GmbH.

The VST3 SDK is dual-licensed under the GPLv3 and the Steinberg VST3 licence.
SineFold Monitor uses it under the GPLv3 option. Its full licence text is in
`libs/JUCE/modules/juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt`.

## Oratory1990 headphone presets

The built-in headphone presets and the files in `profiles/` are generated from
measurements and preset sheets published by Oratory1990:

<https://www.reddit.com/r/oratory1990/wiki/index/list_of_presets/>

Presets and measurements are by Oratory1990, and commercial use of those
measurements is not permitted. That data is not covered by the AGPLv3 licence
that applies to the program itself, and it keeps Oratory1990's terms.
SineFold Monitor is not affiliated with Oratory1990.

## Microsoft Visual C++ Redistributable (packaged builds only)

The Windows package may include `vc_redist.x64.exe`, copyright (c)
Microsoft Corporation. It is redistributed under the Microsoft Visual Studio
licence terms and is installed only when the Visual C++ 2015-2022 x64 runtime
is missing from the machine.

## Other dependencies

Windows system libraries (COM, DirectShow, Win32) are used under their normal
platform terms. No other third-party code is bundled with the driver.
