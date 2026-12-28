# AllianceX360

**AllianceX360** is an experimental Windows front-end and customization project built around the open-source Xenia Xbox 360 emulator.

This Windows launcher starts a separate Xenia executable. It does not include an emulator, games or dashboards.

## Project goals

- A branded Windows launcher and library UI
- Integration with a properly licensed Xenia source tree
- Controller and graphics configuration
- Windows x64 CI builds and tagged release artifacts

## Build the launcher

Requirements: CMake 3.25+, Visual Studio 2022 (Desktop development with C++).

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
```

## Upstream and licensing

Xenia is developed by the Xenia Project: https://github.com/xenia-project/xenia

AllianceX360 is an independent project and is not affiliated with Microsoft or the Xenia Project. Preserve upstream copyright notices and comply with the applicable licenses when integrating or distributing upstream code. Use only game files and firmware/content you are legally entitled to use.

## Controls

Open Settings (F4) to select Xenia, a game and a dashboard XEX for each profile. F2 and F3 select the emulator and game. F1 cycles profiles. Escape or F4 returns from Settings.

Use Left/Right and Enter, or the first XInput controller (D-pad and A, B to return). Click a side tile to select it and the center tile to activate it. Power closes the launcher after confirmation. Social is a placeholder.

F5 backs up the default Documents/Xenia/content directory, F6 opens it and F7 installs the launcher locally. Custom Xenia save locations are not detected. Download and update actions require network access and Windows PowerShell.
