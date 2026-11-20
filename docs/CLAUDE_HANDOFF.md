# Claude Handoff — Qt/QML Stage

**When this applies:** After Codex has passed the CLI playback gate (M3) and stabilized essential export APIs (M4). Do not start this handoff solely because a UI prototype is visually attractive.

## Preconditions

- [ ] Native C++17 core builds cleanly on target platforms.
- [ ] Headless CLI opens SDAT, resolves entries, and renders repeatable PCM.
- [ ] The public façade is documented and tested: archive open, list, play/pause/stop/seek/loop, render, export, and error reporting.
- [ ] The GUI will be in its own folder/target; core has no Qt dependency.
- [ ] Test harness includes at least three representative sequences and basic export/loop checks.
- [ ] Codex publishes a current known-issues list and any threading constraints.

## UI task boundaries

Claude owns the application shell, QML layout, dark theme, input affordances, list/detail navigation, transport bar, progress/errors, export dialogs, keyboard shortcuts, and accessibility/usability polish.

The following are **not** GUI work unless separately authorized: SSEQ interpreter changes, voice mixing, bank decoding, loop calculations, replacement parser work, new audio libraries, or refactors that alter working DSP behavior.

## Proposed UI flows

1. **Open archive** → display game/archive label, sequence/stream/effect groups, file metadata, and missing-reference warnings.
2. **Select entry** → show bank links, source format, instrument/sample metadata where available, and playback controls.
3. **Play** → start/pause/stop, seek if supported, enable/disable loop, report position/duration honestly (unknown durations stay unknown).
4. **Export** → WAV with embedded `smpl` loops, MIDI with Duke markers by default, SF2 where supported; show disabled options and reasons when unavailable.
5. **Diagnostics** → clear error details, warnings for unsupported SSEQ events or missing assets; don't conceal fallback behavior.

## Integration rules

- Call only the approved public core API; don't duplicate archive parsing in QML/Qt.
- Keep disk IO, decoding, and offline exports away from GUI/audio callback threads.
- Make ownership explicit: a playing sequence must not retain pointers to an archive already closed or replaced.
- Route play and export through the same underlying core; do not implement a separate QML audio renderer.
- Do not silently modify CMake compiler standards, dependency versions, library choices, or third-party licenses.
- Each UI milestone gets focused commits and smoke tests, with screenshots or a brief screen recording when helpful.
- If a core bug is discovered, document reproduction and request a focused engine change rather than modifying the DSP code as part of a UI patch.

## Handoff package to supply Claude

| Material | Source |
| --- | --- |
| Scope and constraints | `README.md`, `DECISIONS.md`, `ROADMAP.md` |
| API contract and thread model | `ARCHITECTURE.md` plus Codex's implemented API docs |
| Test fixtures and expected behavior | `TEST_PLAN.md` and latest CLI test summary |
| Dependencies and notices | `REUSE_AND_LICENSES.md` and final `DEPENDENCY_DECISION.md` |
| Bugs/limitations | Current issue list and latest CI results |
| Visual direction | Dark-only, clean, distinct from JAudio Studio; can borrow ideas but not its engine |

## Example future Claude prompt

> Build the DS Studio Qt Quick/QML interface against the approved, tested C++17 core façade. Treat the audio engine and parser as stable. Implement archive browsing, metadata inspection, transport controls, looping, and WAV/MIDI/SF2 export flows with a polished dark-only UI. Keep the sound engine and export semantics unchanged; report any backend issue with a reproducer. Verify the GUI end-to-end using the same CLI-tested functions, make logical commits, and stop only if a test fails or a blocking API choice must be made.

## Known issues and constraints (as of `fix/review-followups`)

- `SequencePlayer` re-reads and parses the whole SDAT on construction; there is no shared archive handle yet. Do not replace or close an archive under a playing sequence.
- Not implemented: game-accurate random choices (a fixed seed is used), portamento, sweep pitch, seek, loop playback in the player, STRM.
- Envelopes, levels and the LFO follow the driver's decibel model (see `milestones/research/M3_PLAYBACK_NOTES.md`), but hardware volume quantization and the exact fast-attack curve are not reproduced. SF2 export uses the same curves, but SoundFont attacks are linear and the LFO is a triangle. No reference-audio comparison or `sseq2mid -d` comparison has been run.
- Windows/MSVC CI has not run yet.
