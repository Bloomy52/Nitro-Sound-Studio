# DS Studio — Project Starter Pack

**Status:** CLI core implemented (catalog, sequence render, WAV/MIDI/SF2 export); GUI not started  
**Prepared:** 2026-11-19  
**Working name:** DS Studio (not final)  
**Primary target:** Nintendo DS and DSi titles using Nintendo's Nitro Composer / NITRO-System SDAT audio formats

## Mission

Create a native, cross-platform desktop application for exploring, playing, and exporting Nintendo DS audio with a focus on faithful playback, clear metadata, looping, and MIDI/SoundFont export. Do this by **evaluating and reusing existing open-source implementations first**, writing new low-level code only where a demonstrable gap remains.

This is a **new, independent project**. It must not modify, depend on, or destabilize NEOS Studio or JAudio Studio. NintendoWare Sound Studio is a separate future application and is not part of the initial DS Studio scope.

## Non-negotiable principles

1. **Evidence before implementation.** Compare existing parsers/players; record a license and provenance review before importing code.
2. **CLI before GUI.** Establish a verifiable parser and headless renderer first.
3. **Fidelity is measurable.** Compare rendered PCM, timing, voices, and loop behavior with known references; do not treat "it plays" as proof of accuracy.
4. **Preserve loop semantics.** Internal loop representation is authoritative. MIDI and WAV exports are distinct presentations of it.
5. **Independent layers.** Parsing, sequence execution, synthesis, streaming, exporting, and Qt/QML must be separable and testable.
6. **No unnecessary rewrites.** Borrow mature implementations selectively. Do not modernize unrelated working code.
7. **Small logical commits.** Record tests and any remaining limitations with each change. Never silently commit or publish outside the user's instructions.

## Proposed technology (provisional)

- **Language:** C++17 for the application and the integration layer; C17 for standalone components only where it materially helps. Existing proven C++ code should not be rewritten in C merely for stylistic uniformity.
- **GUI:** Qt 6 / Qt Quick (QML), dark theme.
- **Build:** CMake, with portable macOS/Windows support as the initial packaging targets. See [Building](#building).
- **Testing:** Native C/C++ tests, golden-output comparisons, and Python utilities if helpful.
- **Third-party candidates:** VGMTrans, SSEQPlayer, CyberBotX NCSF, DualRip, loveemu's sseq2mid, and vgmstream. **None is selected as an implementation dependency yet.**

## Building

Requirements: CMake 3.20+, a C++17 compiler, Python 3 (used by the tests), and Qt 6.5+ for the GUI. Without Qt, configure with `-DDS_STUDIO_GUI=OFF` to build only the CLI.

### Windows (MSVC)

The `windows` preset in `CMakePresets.json` uses the Visual Studio 18 2026 generator (x64) and expects Qt at `C:/Qt/6.12.0/msvc2022_64`. If your Visual Studio or Qt differs, edit `generator` / `CMAKE_PREFIX_PATH` in the preset, or pass `-DCMAKE_PREFIX_PATH=<your Qt>` on the configure line.

```powershell
cmake --preset windows                      # configure into build/windows
cmake --build --preset windows              # compile (Release)
ctest --preset windows                      # optional: run the tests
cmake --build --preset windows-package      # package into out/
```

Day to day, `cmake --build --preset windows-package` on its own is enough: it builds everything it packages, so the separate build step is redundant. Run the configure step only on a fresh checkout or after changing a `CMakeLists.txt` or the preset, and the plain build step only when you also want the test executables (for `ctest`).

The package step runs `cmake --install` (clearing only what it owns in `out/` first), so the result is a self-contained folder that runs without Qt or the Visual C++ Redistributable installed:

```
out/DS Studio.exe   small launcher: the one program to open
out/runtime/        the window, its Qt DLLs, plugins and QML modules
out/cli/            ds-studio.exe, the command-line tools
```

Run `out/DS Studio.exe`, not anything inside `runtime/`. The package is pruned of Qt modules the window never loads, and the install fails if a remaining binary is missing a Qt DLL it needs (this check uses `dumpbin`, which is available from a Developer PowerShell).

For a plain developer build without packaging, use `cmake --build --preset windows` and run `build/windows/src/gui/Release/DS Studio.exe`; it needs Qt's `bin` folder on `PATH`.

### macOS

```sh
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DDS_STUDIO_GUI=ON
cmake --build build/release --target package-gui
```

This fills `out/` with an ad-hoc-signed `DS Studio.app` (Qt bundled inside) and `cli/ds-studio`.

### Linux / other

The core and CLI build with the generic presets: `cmake --preset release && cmake --build --preset release`. Packaging (`package-gui`) exists only for Windows and macOS.

`out/` and `build/` are git-ignored.

## Documents in this pack

| File | Purpose |
| --- | --- |
| [ROADMAP.md](docs/ROADMAP.md) | Phased work, dependencies, acceptance gates, and handoff timing |
| [ARCHITECTURE.md](docs/ARCHITECTURE.md) | Proposed boundaries, data flows, formats, loop model, and public interfaces |
| [REUSE_AND_LICENSES.md](docs/REUSE_AND_LICENSES.md) | Candidate source projects, what each does, licensing checks, and selection process |
| [TEST_PLAN.md](docs/TEST_PLAN.md) | Golden tests, format coverage, audio comparison, and CI quality gates |
| [CODEX_KICKOFF.md](docs/CODEX_KICKOFF.md) | Ready-to-use initial Codex assignment and expected research deliverable |
| [CLAUDE_HANDOFF.md](CLAUDE_HANDOFF.md) | Future frontend assignment, engine freeze rules, and handoff checklist |
| [DECISIONS.md](docs/DECISIONS.md) | Confirmed decisions, provisional choices, and unresolved questions |

## Initial scope

**In:** User-supplied `.sdat`, SSEQ music, SBNK instruments, SWAR/SWAV samples, SSAR sound effects, STRM where feasible, metadata inspection, real-time playback, offline WAV export with loop markers, MIDI export with Duke Nukem-style markers, SF2 export.

**Later:** Direct `.nds` browsing and decompression, batch jobs, instrument inspectors, piano visualization, advanced sound effects and tools, native distribution polish.

**Out for first release:** Full Nintendo DS emulation, ROM modification/repacking, game-specific proprietary audio engines other than Nitro Composer, NintendoWare formats, any Nintendo copyrighted assets bundled with the app.

## Definition of the first meaningful success

On a user-provided SDAT, DS Studio can list sequences, resolve each selected sequence's bank/waves, render one representative SSEQ to repeatable PCM/WAV via a headless CLI, and report whether it detected the original loop. The render is compared to an independent reference and the result documented. No GUI is required for this milestone.

## References

- [VGMTrans](https://github.com/vgmtrans/vgmtrans)
- [loveemu sseq2mid](https://github.com/loveemu/loveemu-lab/tree/master/nds/sseq2mid)
- [SSEQPlayer](https://github.com/kode54/SSEQPlayer)
- [NCSF](https://github.com/CyberBotX/NCSF)
- [DualRip](https://github.com/TetraSsky/DualRip)
- [vgmstream](https://github.com/vgmstream/vgmstream)

> This document is a plan, not a claim that any integration has been implemented, licensed, or validated yet.
