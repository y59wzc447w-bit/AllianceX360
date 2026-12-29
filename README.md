# AllianceX360

Experimental independent Xbox 360 emulator project for Windows x64. No external emulator is downloaded or launched.

## Current state

This is an early CPU prototype, not a working Xbox 360 emulator. Commercial games and dashboard XEX files cannot boot yet.

- Minimal Library and Settings interface with folder scanning and drag and drop.
- Basic XEX1/XEX2 header validation and remembered dashboard profiles.
- Independent PowerPC interpreter: immediate/register addition, subtraction, logical operations, signed/unsigned 32/64-bit comparisons, conditional branches, LR/CTR calls and returns, SPR transfers and byte/halfword/word loads and stores.
- 32 general registers, PC, LR, CTR, CR and XER storage, plus bounds-checked big-endian memory. Record forms update CR0, including XER's SO bit. Arithmetic overflow/carry generation and unsupported instruction variants are not implemented; unsupported variants stop execution.
- F2 runs a built-in CPU demonstration: a five-iteration conditional loop sums 1 through 5, stores 15 in memory and finishes after 24 instructions.
- Open a raw big-endian `.ppc` program with F3 to execute up to 10,000 instructions, starting at address zero. Its file contents form the entire memory, limited to 1 MiB. Execution stops on unmapped memory, an unsupported instruction or the instruction budget.

Missing subsystems include a complete CPU, executable loading, Xbox kernel services, GPU, audio and guest input. XEX validation does not execute the file. The CPU demonstration does not demonstrate game compatibility.

## Build

Requires CMake 3.25+ and Visual Studio 2022 with Desktop development with C++.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
```

## Controls

F3 opens a file, F4 switches Settings and Library, F8 selects a folder. Up/Down selects a library entry. Enter or a double-click inspects it or runs a raw PPC program. Settings includes CPU demo, dashboard inspection, launcher updates, local installation and tools for AllianceX360's own content directory. Existing saved dashboard paths are preserved.

Automatic GitHub builds publish an executable on pushes to main. No emulator, games, firmware or dashboard files are bundled.
