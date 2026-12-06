# Analysis of the supplied Xbox 360 Dashboard XEX

This note records metadata parsed directly from the user-supplied `dash(2).xex` (4,845,568 bytes). It does not contain executable payload bytes.

## Identity and image layout

| Field | Value |
|---|---:|
| Magic | `XEX2` |
| Module flags | `0x00000001` |
| PE data offset | `0x00004000` |
| Optional-header count | 16 |
| Security header offset | `0x00000118` |
| Security header size | `0x00001774` |
| Image size | `0x00E63000` |
| Guest load address | `0x92000000` |
| Entry point | `0x92146DC8` |
| Security page descriptors | 234 |
| Title ID (execution-info optional header) | `0xFFFE07D1` |
| Encryption type | 1 |
| Compression type | 2 |

The execution-info optional header is at `0x1BCC`; its title ID field is `0xFFFE07D1`. The file-format-info optional header is at `0x1A60`; its encryption and compression fields are 16-bit big-endian values.

The XEX2 file-format metadata identifies encryption type 1 and compression type 2 (Normal/LZX). Its Normal-compression fields are now parsed by AllianceX360: LZX window size `0x00100000` (1 MiB), first compressed block size `0x0000F800` (63,488 bytes), and first-block SHA-1 `3aa6e91e9239bbd353b42364a83b7be1c5c43f6a`. The parser validates the window size (power of two, 32 KiB–2 MiB), nonzero first-block size, and file bounds. The current extractor still supports only unencrypted images and no-compression/basic-compression layouts, so it cannot extract this image yet.

The security-header parser now reads every 24-byte page descriptor instead of validating only the table's outer bounds. Each record is decoded as a big-endian information word (`page_count` in the upper 28 bits and section type in the lower 4 bits) followed by its 20-byte SHA-1 value. The parser preserves unknown section types and stored hashes, totals the described pages, and derives the page size from the image flags (4 KiB when `0x10000000` is set, otherwise 64 KiB). It rejects malformed/truncated records and zero-page descriptors. Page-count coverage is reported as a diagnostic rather than rejecting the XEX, because strict padding/rounding behavior must be confirmed across variants before it can safely become a load-blocking condition. The parser lives in portable `src/xex_security.hpp` and has synthetic regression tests. This is structural parsing only: the SHA-1 chain is not yet verified against a decrypted/decompressed PE image. The public XEX2 format reference documents the encrypted/compressed PE wrapper and optional-header layout: https://reverseengineering.wiki/index.php/Format:XEX2_(Xbox_360_executable).

## Import-library directory

The import-library directory begins at `0x2CCC` and reports:
- Total directory size: `0x1334` bytes
- String-table size: `0x30` bytes
- String-table entry count: 4
- Four library records
- Total import descriptor entries: 1,150

The string table contains, in order:
1. `xam.xex`
2. `xboxkrnl.exe`
3. `xam.xex`
4. `xboxkrnl.exe`

The four library records resolve their 16-bit name indices as follows:

| Record | Name index | Library | Version | Minimum version | Import records |
|---:|---:|---|---:|---:|---:|
| 1 | 0 | `xam.xex` | `0x201DDD00` | `0x2023EF00` | 86 |
| 2 | 1 | `xboxkrnl.exe` | `0x201DDD00` | `0x2023EF00` | 83 |
| 3 | 1 | `xboxkrnl.exe` | `0x201DDD00` | `0x2023EF00` | 433 |
| 4 | 2 | `xam.xex` | `0x2023EF00` | `0x2023EF00` | 548 |

The descriptor entries contain guest virtual addresses. They are not ordinal values. To obtain imported ordinals and function-thunk addresses, the loader must first decrypt/decompress and map the PE image, then parse each import descriptor in guest memory. Therefore, the 1,150 entries are confirmed import-descriptor references, not 1,150 resolved function names.

## Static-library directory

The static-library directory begins at `0x1AB8`, has size `0x104`, and contains 16 fixed-width records:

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

The parser recognizes the original PE name through optional-header key `0x000183FF` and the static-library directory through `0x000200FF`. For this image, the original PE name is `dash.exe`. The neighboring key `0x00018002` is checksum/timestamp metadata and is not a directory pointer. and reads its 16-byte records with bounds checks. These names identify linked subsystem/library families; they are not proof that corresponding runtime services are implemented.

## Security page descriptor parsing

The security-header parser reads the descriptor array at `security_info_offset + 0x184`. A descriptor stores `(page_count << 4) | section_type` in its first big-endian word and a 20-byte SHA-1 value after it. Section types 1, 2, and 3 identify code, data, and read-only data; unknown four-bit values are retained rather than rejected. The image flags select 4 KiB pages when bit `0x10000000` is set, otherwise 64 KiB pages. The parser validates descriptor bounds, nonzero page counts, and aggregate page coverage. It does not yet authenticate the descriptor hash chain; that requires the decrypted and decompressed image.

## AES primitive groundwork

AllianceX360 now has an isolated Windows CNG AES-128-CBC primitive in `src/xex_crypto.hpp`. It accepts a caller-provided 16-byte AES key and IV, rejects non-block-aligned input, disables padding, and returns output only when the decrypted byte count matches the input size. It does not derive console keys, decrypt the XEX security-header key, or apply an assumed XEX page/IV scheme.

A NIST AES-128-CBC known-answer vector and malformed-input rejection check are registered as the `AllianceX360.AES128CBC` CTest. Windows CI now invokes CTest after building. The test has been added to CI, but no successful CI run has yet been observed for this commit.

## Work required before the dashboard can boot

1. Integrate the AES primitive only after the XEX key derivation, page boundaries, IV/reset rules, and integrity checks are verified against documented format behavior. Never embed console secrets or assume the encrypted session key can be recovered from public header metadata alone.
2. Implement and test the XEX Normal-compression block-chain reader and a standalone LZX decoder (window size is 1 MiB for this Dashboard file).
3. Extract and validate the PE image, then map it at the guest load address.
4. Read each import record at its guest descriptor address and decode library/type/ordinal/thunk information.
5. Resolve actual imports against the Xbox Kernel and XAM export tables.
6. Implement the required handlers and supporting XUI, graphics, filesystem, profile, and system services incrementally.
7. Add regression tests for the XEX header, execution-info, Normal-compression metadata, import-directory bounds, and library-record decoding. Keep the proprietary executable payload out of the repository.

## Accuracy note

This is static metadata analysis only. The new Normal-compression parser reads and validates the window-size/first-block metadata; it is not an LZX decoder and does not decrypt the image. It does not establish that the current AllianceX360 runtime can execute this dashboard, and it does not claim that any of the 1,150 imports have been resolved or implemented.

## Guest scheduler hardening

The in-development scheduler now preserves a thread's prior state when it is suspended, including a pending wait; resuming a formerly running thread returns it to the ready queue rather than restoring an invalid running-current state. Terminating a mutex owner releases each owned mutex and transfers ownership to the oldest waiting thread. Kernel object handle allocation skips reserved low values, detects collisions, and wraps back into the usable range rather than issuing handle zero or overwriting a live object. These are project-runtime semantics and are not yet claimed to match the Xbox 360 kernel ABI. Automated scheduler regression tests are still needed.

## Scheduler module and regression coverage

The guest scheduler has been extracted to `src/kernel_scheduler.hpp`, making its thread and synchronization primitives independently includable. `tests/kernel_scheduler_tests.cpp` covers priority selection and round-robin scheduling, manual-reset event behavior, semaphore wake-up, suspension/resumption of a pending wait, mutex ownership transfer on release and owner termination, and wait timeout handling. A thread already in `Waiting` cannot enqueue a second wait; beginning a new wait clears a stale timeout result. These tests exercise AllianceX360's current project-local scheduler model and do not establish Xbox 360 kernel ABI compatibility.

Suspended threads that are waiting remain suspended when their event/semaphore/mutex condition completes; the wait is marked complete and the thread becomes ready only after `resume`. Wait timeouts and object closure also complete suspended waits without accidentally running the suspended thread.

## PPC execution and scheduler integration

`ExecutionLoop::runQuantum` now advances one scheduler tick per guest quantum (including idle calls), then schedules the next runnable thread. A dispatched guest import consumes execution budget, preventing a stream of handled imports from bypassing the quantum limit. After a handled import, the loop checks the thread state and returns distinct stop reasons for blocked, suspended, yielded, or terminated threads instead of continuing to execute a thread that is no longer running. This connects the existing project-local scheduler state machine to the PPC interpreter. The CPU instruction set, import coverage, timer model, and Xbox 360 ABI compatibility remain partial; this is not yet a complete guest OS or a bootable retail Dashboard.


### Scheduler fairness regression fix

The scheduler now retains the ID of the last thread selected independently from the currently running thread. This matters when the selected thread blocks, is suspended, or terminates and the active-thread ID is cleared: the next scheduling decision continues round-robin order instead of restarting from the lowest thread ID. A regression test covers the case where the middle thread in an equal-priority sequence blocks and verifies that the next thread is selected.
