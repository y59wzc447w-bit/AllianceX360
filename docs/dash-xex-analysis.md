# Analysis of the supplied Xbox 360 Dashboard XEX

This note records metadata parsed directly from the user-supplied `dash(2).xex` (4,845,568 bytes). It does not contain executable payload bytes.

## Identity and image layout

| Field | Value |
|---|---:|
| Magic | `XEX2` |
| Optional-header count | 16 |
| Security header offset | `0x00000118` |
| Security header size | `0x00001774` |
| Image size | `0x00E63000` |
| Guest load address | `0x92000000` |
| Entry point | `0x92146DC8` |
| Security page descriptors | 234 |
| Title ID | `0xFFFE07D1` (Xbox 360 Dashboard) |
| File-format encryption type | 1 |
| File-format compression type | 2 |

The XEX2 file-format metadata identifies encryption type 1 and compression type 2. The current AllianceX360 extractor intentionally supports only unencrypted images and no-compression/basic-compression layouts, so it cannot extract this image yet. The public XEX2 format reference identifies the payload as a potentially AES-encrypted and LZX-compressed PE image, and lists import libraries as ordinal-based imports. See the format reference: https://reverseengineering.wiki/index.php/Format:XEX2_(Xbox_360_executable).

## Import-library directory

The import-library header reports:
- Total directory size: `0x1334`
- String-table size: `0x30`
- String-table entry count: 4
- Four library records
- Total import descriptor entries across those records: 1,150

The four strings in the string table, in order, are:
1. `xam.xex`
2. `xboxkrnl.exe`
3. `xam.xex`
4. `xboxkrnl.exe`

The four library records contain raw name-index values `0, 1, 1, 2` and import counts `86, 83, 433, 548`. Because the name-index values do not form a simple one-to-one sequence with the four string-table entries, keep the raw indices visible in diagnostics until the association is independently confirmed. Do not silently infer ordinals from the descriptor addresses.

The descriptors themselves contain guest virtual addresses. They are not ordinal values. To obtain the imported ordinal and function-thunk address, the loader must map the decrypted/decompressed PE image and read the import record at each descriptor address.

## Static-library directory

The static-library header has size `0x104`, containing 16 records. Names decoded from the fixed-width records:

- `XAPILIB`
- `LIBCMT`
- `XBOXKRNL`
- `D3D9`
- `XUIRUN`
- `XUIRNDR`
- `XUIHTM`
- `XMPP`
- `XONLINEP`
- `XCAM`
- `XAVATAR`
- `XAPILBP`
- `XAUD`
- `D3DX9`
- `XGRAPHC`
- `XHV`

The static-library records are useful for identifying major dashboard subsystems, but they are not a substitute for the runtime import table.

## Work required before the dashboard can boot

1. Implement and test retail XEX decryption and Normal/LZX decompression (or a separately licensed, independently implemented equivalent).
2. Extract and validate the PE image, then map it at the guest load address.
3. Read each import record at its guest descriptor address and decode library/type/ordinal/thunk information.
4. Resolve the actual imports against the Xbox Kernel and XAM export tables.
5. Implement the required handlers and supporting XUI, graphics, filesystem, profile, and system services incrementally.
6. Add a regression test using this XEX's public metadata and import-directory bounds; keep the proprietary payload out of the repository.

## Accuracy note

This is static metadata analysis only. It does not establish that the current AllianceX360 runtime can execute this dashboard, and it does not claim that any of the 1,150 imports have been resolved or implemented.
