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

### Extracted games and dashboards

The minimal interface has two pages: Library and Settings. The old console carousel, decorative tiles, gradients and Social placeholder have been removed. Dashboard profiles still select executable paths and do not change the launcher appearance.

Press F8, click Add folder or drop a games folder onto the window. The launcher looks for `default.xex` in that folder and its subfolders, skipping reparse points. Select a game in Library, then click Launch game or double-click the entry. The remembered folder is scanned automatically at startup; Refresh rescans it. Open file (F3) or dropping a single game file also works for other XEX names, ISO and XCP files. Dropping a file selects it without starting a process.

For a dashboard, select a profile and browse to its XEX, paste the directory containing `dash.xex` into the dashboard field, or drop `dash.xex` on the window. Use Boot Selected Dashboard to launch. Game folders entered directly in the game field resolve to `default.xex`.

XEX1/XEX2 checks cover the signature, header size and optional header count, not the executable contents. Xenia still handles loading and execution. Passing these checks does not guarantee a game will boot.

Open Settings (F4) to select Xenia and a dashboard XEX for each profile, or use the download, update, install and save tools. F2 and F3 select the emulator and game. F1 cycles dashboard profiles. Escape or F4 returns from Settings. Saved paths are preserved across the redesign.

Use Up/Down to select games and Enter to launch the selected game. Tab navigates controls. The first XInput controller supports D-pad Up/Down, A to launch and B to return to Library. Close the launcher using the window close button.

F5 backs up the default Documents/Xenia/content directory, F6 opens it and F7 installs the launcher locally. Custom Xenia save locations are not detected. Download and update actions require network access and Windows PowerShell.
