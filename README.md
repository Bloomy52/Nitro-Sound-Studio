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
- **Build:** CMake, with portable macOS/Windows support as the initial packaging targets. On macOS, `cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DDS_STUDIO_GUI=ON && cmake --build build/release --target package-gui` fills `out/` with a self-contained, ad-hoc-signed `DS Studio.app` (Qt bundled inside) and `cli/ds-studio`.
- **Testing:** Native C/C++ tests, golden-output comparisons, and Python utilities if helpful.
- **Third-party candidates:** VGMTrans, SSEQPlayer, CyberBotX NCSF, DualRip, loveemu's sseq2mid, and vgmstream. **None is selected as an implementation dependency yet.**

## Building

### Requirements

| Tool | Needed for | Notes |
| --- | --- | --- |
| C++17 compiler | everything | Apple Clang (Xcode command line tools), GCC or Clang on Linux, MSVC 2022+ on Windows |
| CMake 3.20+ | everything | |
| Python 3.8+ | tests | The test suites drive the CLI and the window fixture |
| Qt 6.5+ (Core, Gui, Widgets, Qml, Quick, Test) | the window | Optional: without it only the `ds-studio` CLI is built |
| ccache | faster rebuilds | Optional, picked up automatically |
| Ninja | faster builds | Optional, used by `scripts/build.sh` when installed |

On macOS: `brew install cmake qt ccache ninja`.

### Quick start

```sh
scripts/build.sh            # Debug build into build/dev
scripts/build.sh test       # build, then run all tests
scripts/build.sh run        # build, then open DS Studio.app (macOS)
scripts/build.sh release    # optimized build into build/release
scripts/build.sh package    # release build, then fill out/ with the app and CLI
scripts/build.sh clean      # delete the build folder (add `release` for the release one)
```

The script configures on first use, builds on every CPU core, and prints the ccache hit rate when it finishes.

### Building without the script

```sh
cmake -S . -B build/dev -DCMAKE_BUILD_TYPE=Debug     # add -G Ninja if installed
cmake --build build/dev -j
ctest --test-dir build/dev --output-on-failure
```

To produce the packaged app (macOS: a self-contained, ad-hoc-signed `DS Studio.app` with Qt bundled, plus the CLI) in `out/`:

```sh
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DDS_STUDIO_GUI=ON
cmake --build build/release --target package-gui -j
```

`CMakePresets.json` has `debug` and `release` presets (`cmake --preset debug && cmake --build --preset debug`) and, on Windows, `windows` and `windows-package`.

If CMake cannot find Qt, point it at the install: `-DCMAKE_PREFIX_PATH=/path/to/Qt/6.x/macos`. Pass `-DDS_STUDIO_GUI=OFF` to build only the CLI.

### Outputs

| Output | Location |
| --- | --- |
| CLI | `build/<dir>/ds-studio` |
| Window | `build/<dir>/src/gui/DS Studio.app` (macOS) |
| Packaged app and CLI | `out/` (`package-gui` target; Qt is bundled and the app is ad-hoc signed on macOS) |

### Keeping builds fast

- **ccache** is used automatically when it is on your `PATH`. The cache outlives the build folder, so a clean build, a branch switch or a fresh clone only recompiles what is actually different (a clean Debug build dropped from about 20 s to about 4 s). Check it with `ccache -s`; opt out with `-DDS_STUDIO_CCACHE=OFF`.
- **Ninja** schedules incremental builds faster than Makefiles. `scripts/build.sh` uses it for any new build folder once it is installed. An existing folder keeps its generator, so run `scripts/build.sh clean` once after installing it.
- **Use Debug while iterating.** It compiles faster than Release; build `release` only for performance checks and packaging.
- **Build only what you need.** `cmake --build build/dev --target ds-studio` builds just the CLI; `-DDS_STUDIO_GUI=OFF` skips Qt entirely.
- **Sanitizers** (`-DDS_STUDIO_SANITIZERS=ON`, Clang or GCC) slow builds and runs; use them in a separate folder such as `build/asan`.

### Piano roll: drums

Percussion notes are drawn on the piano keys by default. The "Drums" chip above the roll (shown for songs with percussion) switches them to a separate drums box at the right edge; the choice is remembered between launches.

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
