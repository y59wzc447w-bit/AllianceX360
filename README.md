# AllianceX360

**AllianceX360** is an independent experimental Xbox 360 emulator/runtime and dashboard project for Windows x64.

The project is being developed incrementally: XEX2 metadata inspection, import-library parsing, guest address-space primitives, a partial PowerPC interpreter, kernel scheduling primitives, and a Win32 dashboard shell are present. This is not yet a compatible Xbox 360 emulator and it cannot currently boot retail Dashboard or commercial games.

## Current development areas

- XEX2 header, security metadata, import-library directory, and static-library inspection
- XEX2 extraction for supported unencrypted layouts: uncompressed, Basic zero-fill, and Normal/LZX block-chain framing with LZX decode and Intel E8 transform
- Guest virtual address space, bounded guest heap, and PE mapping groundwork
- Partial PowerPC interpreter and execution loop (expanded integer ALU/compare/rotate-mask/shift/divide/carry instructions, update-form integer loads/stores and bounded execution loop; still incomplete and not retail-game compatible)
- Kernel/XAM export ordinal metadata and a small set of explicit kernel handlers
- Win32 dashboard shell with an animated NXE-inspired perspective tile carousel, luminous green scene/floor treatment, custom-drawn library rows, searchable/sortable game list, and keyboard category navigation
- XEX inspection and PE extraction tools
- Windows x64 CI builds

## Dashboard shell controls

The dashboard now includes a first-pass five-category carousel (`Games`, `Social`, `Music`, `Video`, `System`). Xbox One controllers connected to Windows are supported through XInput: D-pad/left stick navigates, A confirms, B returns focus to the local library, and Start displays the options hint. Keyboard navigation remains available. Use `Left`/`Right` to move the focus and `Enter` to open/activate the focused category. The carousel animation and scene are custom GDI drawings; they are an original approximation of the visual reference, not the original Xbox dashboard renderer or assets. `Games` moves focus to the local library; the other categories currently report that their services are not implemented.

The current Win32 shell defaults to the NXE-inspired theme. The local library supports adding `.exe`/`.xex` files, filtering, sorting, selecting, removing, and inspecting entries. Keyboard shortcuts: `Up`/`Down` to move through the library, `Enter` to activate the selected item, `Delete` to remove it, `Ctrl+O` to add files, `F1` to inspect XEX metadata/imports, `F2` to attempt supported PE extraction, and `F5` to refresh the library. These controls operate the current shell; they do not imply native Xbox 360 controller support or that XEX execution is complete.

## Known XEX limitations

The current extractor supports unencrypted XEX2 images using uncompressed, Basic zero-fill, and Normal/LZX compression paths, including validated block-chain framing and Intel E8 transform. Retail encrypted images remain unsupported; no retail decryption bypass is implemented. The PE mapper applies PE32 HIGHLOW base relocations and rejects unsupported relocation types. Broad Kernel/XAM compatibility, XUI, authentic Xenos graphics, audio, and full retail dashboard/game execution remain incomplete. The Normal/LZX path is CI-tested but has not yet been validated against a legally obtained decrypted commercial-title image.

A static analysis of the user-supplied Dashboard XEX is documented in [docs/dash-xex-analysis.md](docs/dash-xex-analysis.md). The executable payload itself is not included in this repository.

## Build

Requirements: CMake 3.25+ and Visual Studio 2022 with the Desktop development with C++ workload.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
```

## Independence and licensing

AllianceX360 does not link, bundle, or invoke the Xenia runtime. Third-party metadata and code must retain their applicable provenance and license notices; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Use only console firmware, system files, and game files you are legally entitled to use.

AllianceX360 is not affiliated with or endorsed by Microsoft.
