# AllianceX360: Xenia-style engine architecture

This document records the implementation direction. AllianceX360 is an independent emulator project; it is not a fork or a drop-in copy of Xenia. Follow the same broad engineering pattern: small subsystems with explicit contracts, testable CPU/runtime boundaries, and a traceable guest boot pipeline.

## Target architecture

```
Host UI / input / audio / display
            |
        Emulator App
            |
   Runtime orchestration + trace
   |        |          |       |
 XEX      Kernel     CPU      GPU
 loader   services   PPC      command
   |        |       backend   processor
   |        |          |       |
 Guest address space + memory + interrupt/event model
            |
        Guest title
```

## Current foundation (verified in repository)

- `AddressSpace` in `src/main.cpp`: bounded guest regions and guest heap; never maps guest addresses directly to host pointers.
- XEX inspection and extraction diagnostics in `src/main.cpp`.
- AES-CBC primitive in `src/xex_crypto.hpp`; caller-provided key only. No embedded console secrets or key derivation.
- XEX security/page-chain validation in `src/xex_security.hpp`.
- Normal/LZX container framing in `src/xex_normal.hpp`; LZX header and first uncompressed block helpers in `src/xex_lzx.hpp`. These are not a complete LZX decompressor.
- Cooperative scheduler and persistent guest-session/dashboard scaffolding already exist.

## Implementation phases

### 1. Runtime contracts (next)
Move loader, guest memory, CPU state, kernel objects, and execution loop out of the monolithic UI translation unit into independently testable headers/sources. Add structured boot stages and failure codes. No UI thread should execute an unbounded guest loop.

### 2. PowerPC CPU core
Implement a documented PPC instruction subset with:
- 32 GPRs, LR, CTR, XER, CR and FPR state;
- big-endian guest loads/stores and alignment checks;
- branch/condition semantics and exception reporting;
- deterministic single-step and bounded execution slices;
- unit tests per opcode and instruction trace comparison.

Then add a translation-cache interface. Begin with an interpreter for correctness; only add host-code JIT after interpreter tests pass. Never execute arbitrary bytes from an XEX as host code.

### 3. Kernel / ABI
Build guest syscall dispatch, thread scheduling, synchronization objects, virtual memory APIs, module/export resolution and exception delivery. Keep Xbox 360 ABI and PPC calling convention explicit. Stubs must return documented unsupported statuses, not silently pretend success.

### 4. GPU
Introduce a command processor and guest GPU register/state model, then shader translation and a host backend (initially D3D12 or Vulkan). Dashboard rendering must eventually be guest-generated output, not a separately painted imitation.

### 5. Media, input and compatibility
Add audio, XInput/GameInput mapping, timers, filesystem/device services, and compatibility tests. Track title-specific behavior in data/config, not scattered special cases.

### 6. XEX boot pipeline
Keep stages separate: parse container -> validate bounds -> obtain authorized key material where applicable -> decrypt -> validate block chain -> decompress LZX -> parse PE sections -> map guest image -> resolve imports -> initialize PPC state -> enter bounded execution. Retail encrypted content must fail clearly if legitimate key material is unavailable; do not bypass security or bundle console keys.

## Definition of progress

A feature is complete only with:
1. a unit test or reproducible fixture;
2. explicit failure paths and resource limits;
3. a trace/log entry identifying guest address and stage;
4. CI build/test passing;
5. no claim of Dashboard/game boot until real guest code executes and produces the output.

## First milestone

A minimal PPC interpreter running synthetic guest instructions from a mapped test image, with register/memory assertions and a bounded run loop. This is the first genuine step toward an Xenia-like execution engine; improving the dashboard mock alone is not.
