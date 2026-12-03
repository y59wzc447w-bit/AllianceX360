# AllianceX360

**AllianceX360** is an experimental Windows front-end and customization project built around the open-source Xenia Xbox 360 emulator.

> This repository is currently a starter scaffold. It does not yet emulate Xbox 360 hardware or launch games.

## Project goals

- A branded Windows launcher and library UI
- Integration with a properly licensed Xenia source tree
- Controller and graphics configuration
- Windows x64 CI builds and tagged release artifacts

## Build the scaffold

Requirements: CMake 3.25+, Visual Studio 2022 (Desktop development with C++).

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
```

## Upstream and licensing

Xenia is developed by the Xenia Project: https://github.com/xenia-project/xenia

AllianceX360 is an independent project and is not affiliated with Microsoft or the Xenia Project. Preserve upstream copyright notices and comply with the applicable licenses when integrating or distributing upstream code. Use only game files and firmware/content you are legally entitled to use.

## Status

Early scaffold — launcher shell and build automation are the next milestones.
