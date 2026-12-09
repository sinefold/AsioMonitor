# AGENTS.md

## Build, test, install (Windows)

```pwsh
git submodule update --init --recursive --depth 1
cmake --preset win-x64
cmake --build --preset win-x64
ctest --preset win-x64
```

Install (elevated, after closing ASIO hosts):

```pwsh
pwsh tools/install.ps1 -RealDriverName "MOTU M Series"
```

The built DLL alone is not enough: hosts read the installed copy from
`%ProgramFiles%\SineFold\Monitor` and the registration under
`HKLM\SOFTWARE\ASIO`.

## Hardware smoke test

With the interface connected and no ASIO host open:

```pwsh
$env:SINEFOLD_REAL_DRIVER = "MOTU M Series"
.\build\win-x64\Release\sinefold_hosttest.exe .\build\win-x64\Release\SineFoldMonitorAsio.dll
```

## Conventions

- Windows x64, C++17, JUCE 8.0.15, ASIO SDK 2.3.
- Do not allocate, lock, log or do file I/O on the audio thread.
- Inputs and output channels beyond 1-2 stay untouched.
- An inactive/empty chain is bit-exact.
- Update `docs/monitor-notes.md` and the design/plan when behavior changes.
- Do not commit unless asked.
