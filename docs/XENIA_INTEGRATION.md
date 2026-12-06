# Xenia engine integration plan

AllianceX360 currently provides a Windows launcher scaffold. This document tracks the path to a real emulator-backed application; it does not claim that the Xenia engine is already integrated.

## Target architecture

- **Launcher/UI:** AllianceX360 owns the library, profiles, settings, and launch experience.
- **Emulation core:** use the upstream Xenia project as a separately maintained dependency/fork. Keep upstream copyright and license notices intact.
- **Process boundary (initial milestone):** launch a user-provided, locally built Xenia executable with a selected game file. This is the lowest-risk way to validate the UX before attempting an in-process integration.
- **Configuration:** persist paths and user settings in the user's local application-data directory; never silently download game content, firmware, or dashboard files.
- **Diagnostics:** capture the emulator's exit code and logs, and show actionable errors instead of claiming a title/dashboard booted successfully.

## Milestones

1. **Launcher reliability**
   - Validate executable and content paths before launch.
   - Quote Windows command-line arguments correctly.
   - Start the emulator with its own directory as working directory.
   - Report `CreateProcessW` launch failures with the Win32 error code; runtime log collection and exit-code monitoring remain future work.
2. **Upstream build integration**
   - Pin an upstream Xenia revision rather than tracking a moving branch.
   - Build only supported Windows x64 configurations and document required toolchain/dependencies.
   - Keep engine changes in small, reviewable patches.
3. **Runtime settings**
   - Add graphics and controller options only where the selected Xenia build exposes supported settings.
   - Avoid inventing options or silently writing unsupported config keys.
4. **Dashboard investigation**
   - Treat Blades/NXE/Metro as distinct system software revisions, not skins that can be selected by a launcher dropdown.
   - Validate bootability against a legally obtained dump and emulator support. Dashboard XEX files may depend on kernel/XAM/XUI services and other system files; launching a single XEX is not equivalent to booting a complete dashboard.
   - Record the exact Xenia revision, log, and reproducible failure for each test.
5. **CI and releases**
   - Add Windows x64 build validation after the upstream dependency strategy is settled.
   - Publish only AllianceX360-owned binaries and patches; users provide game/system files they are entitled to use.

## Current status

- Added a process-boundary launch adapter in `src/main.cpp`: Windows argument quoting, validation of both paths, Xenia executable directory as working directory, and Win32 launch-error reporting.
- The repository remains a launcher/customization scaffold, not an Xbox 360 emulator. Xenia core is not vendored or linked; this change starts a user-provided Xenia executable.
- No dashboard compatibility patch or game compatibility claim is included.
