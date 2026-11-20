# DS Studio Roadmap

**Version:** Draft 0.1 — 2026-11-19  
**Sequencing:** Milestone-based; no invented delivery dates.  
**Ownership:** Codex starts the core/infrastructure; Claude takes the Qt/QML UX after the core API and tests stabilize.

## Milestone overview

| Phase | Goal | Main owner | Exit criterion |
| --- | --- | --- | --- |
| M0 | Research and dependency audit | Codex | Written, evidence-backed build-vs-reuse recommendation |
| M1 | Project skeleton and fixture harness | Codex | macOS/Windows CI builds + deterministic parser smoke tests |
| M2 | SDAT catalog and asset resolution | Codex | Sequence→bank→wave links verified against independent tool |
| M3 | Playable core and CLI renderer | Codex | Repeatable PCM output and reference comparisons |
| M4 | WAV/MIDI/SF2 export and loop semantics | Codex | Exports validated with external viewers and automated checks |
| M5 | Qt/QML frontend integration | Claude (with Codex support) | Complete GUI flows without engine rewrites — done, see [M5](../milestones/M5.md) |
| M6 | Regression hardening and first release | Both | Release checklist passes on supported platforms |

## M0 — Reconnaissance before writing an engine

- [ ] Examine actual source (not just README) for VGMTrans, SSEQPlayer, NCSF, DualRip, sseq2mid, vgmstream, and optionally sdatxtract.
- [ ] Determine what is a reusable library, what requires adaptation, and what is merely a comparison reference.
- [ ] Record version/commit, license, all transitive dependencies, original authors, provenance of reused code, and redistribution obligations.
- [ ] Compare at least two independent implementations on a small user-provided SDAT: names/counts, sequence/bank links, PCM output, loop timing.
- [ ] Write `docs/DEPENDENCY_DECISION.md` with a recommended minimal stack, rejected alternatives, and unresolved risks.
- [ ] Decide whether the audio backend is C++17-only or a mixed C/C++ library based on the reuse audit.

**Stop condition:** No one starts writing a new SDAT parser or synthesizer until M0 documents why existing code cannot be reused intact or adapted economically.

## M1 — Minimal native foundation

- [ ] Establish CMake targets for a headless core, CLI, tests, and (later) GUI.
- [ ] Enable strict warnings, AddressSanitizer/UndefinedBehaviorSanitizer where supported, and a basic CI build on macOS and Windows.
- [ ] Implement stable error reporting for unsupported and corrupted input.
- [ ] Define an intermediate metadata API independent of the chosen parser.
- [ ] Introduce test-data handling that never checks commercial game assets into Git.

**Gate:** Clean configure/build/tests on both targets, one parse-only smoke test, no Qt dependency in the core.

## M2 — Archive discovery and relationships

- [ ] Open a loose `.sdat` file and report names/IDs for SSEQ, SSAR, SBNK, SWAR, SWAV, STRM, player/group metadata when present.
- [ ] Resolve a sequence's bank and up to four wave archive slots correctly.
- [ ] Preserve fallback names when the SYMB section is absent or incomplete.
- [ ] Treat invalid offsets, truncated records, absent banks, and unknown entries as recoverable errors.
- [ ] Add a second fixture with different asset layout; confirm expected structure using VGMTrans, Nitro Studio 2, or another reference.

**Gate:** Catalog and relationships are accurate for at least two diverse archives, including missing-name behavior.

## M3 — Real-time and offline synthesis core

- [ ] Load chosen sequence, bank, and samples into a platform-independent renderer.
- [ ] Support note on/off, tempo, multiple tracks, instruments, volume/pan, envelopes, and common SSEQ control flow.
- [ ] Track and report unsupported events instead of ignoring them silently.
- [ ] Define actual DS voice-allocation and sample/PSG/noise behavior targets for fidelity testing.
- [ ] Add headless `render` to PCM/WAV, plus real-time pull-based PCM API for the GUI later.
- [ ] Compare both ear and numerical output against at least one independent playback engine.

**Gate:** Three representative sequences render deterministically and without crashes; loop and duration findings are documented. A subjective "sounds fine" is not sufficient for declaring fidelity complete.

## M4 — Export correctness

- [ ] WAV export uses decoded PCM, correct channel count/sample rate, and a documented end-of-song policy.
- [ ] Embed loop metadata in the RIFF `smpl` chunk where one well-defined loop exists.
- [ ] MIDI export includes a default **Duke Nukem loop style** using CC `0x74` (116) and CC `0x75` (117), with a normal/no-markers mode.
- [ ] Preserve tempo changes, channels, percussion mapping, control flow semantics where representable; document MIDI limitations where not.
- [ ] SF2 export maps instruments, key ranges, envelopes, and samples; validate with an independent SF2 player.
- [ ] Cross-check exported MIDI timing and markers against loveemu's `sseq2mid -d` on known sequences.
- [ ] Ensure renderer looping is independent of the chosen MIDI marker convention.

**Gate:** Tests assert marker type/tick positions, WAV loop positions, sequence timing, and exported sample/bank relationships.

## M5 — GUI only after core gates

- [ ] Create a native Qt Quick/QML dark interface with drag-and-drop, archive tree, sequence list, metadata details, transport controls, loop toggle, and export dialogs.
- [ ] Link GUI only through a stable playback/catalog/export façade, not parser internals.
- [ ] Keep long-running operations off the UI thread and provide cancellation/progress.
- [ ] Provide clear unsupported-format and missing-sample diagnostics.
- [ ] Use visual design ideas from JAudio Studio only; do not import its fragile audio engine or alter its repo.

**Gate:** GUI play/pause/stop/seek/loop/export runs the *same* headless code as the CLI and passes a functional smoke test.

## M6 — Release readiness

- [ ] Test clean builds and packaging on macOS Apple Silicon and Windows MSVC; add Linux later if desired.
- [ ] Collect copyright notices and complete dependency/license inventory.
- [ ] Add regression fixtures for boundary cases, memory/sanitizer tests, and invalid-file fuzz cases.
- [ ] Validate release build playback, exports, metadata, and error handling on real user-provided archives.
- [ ] Publish a truthful support matrix (supported Nitro formats vs unimplemented game-specific engines).
- [ ] Produce a first release with versioned changelog only after owner approval.

## Prioritization notes

- **P0:** SDAT parsing correctness, audio engine selection, stability, real-time PCM output, CLI renderer.
- **P1:** WAV loop markers, Duke MIDI loops, SF2 export, metadata fidelity.
- **P2:** GUI polish, player visualizers, catalog naming, batch conveniences.
- **Avoid:** Feature creep into 3DS/Wii/Wii U; those belong in the independent NintendoWare Sound Studio project.

## Team workflow

Each milestone should produce: a short design note, a diff limited to that milestone, the tests it passes, limitations that remain, and a logical commit message. If tests fail, diagnose the failure before expanding the feature set. Claude's GUI assignment begins only after M3's playback API is accepted, with M4 export operations stable enough to bind to.
