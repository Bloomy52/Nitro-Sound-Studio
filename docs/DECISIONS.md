# DS Studio Decision Log

This records the current intent; a **provisional** item is not a binding implementation decision. Update after each meaningful audit or milestone.

| Date | Decision | Status | Rationale / follow-up |
| --- | --- | --- | --- |
| 2026-11-19 | DS Studio is independent from JAudio Studio, NEOS Studio, and NintendoWare Sound Studio | Confirmed | No cross-project engine coupling or changes to working repos |
| 2026-11-19 | Target Nitro Composer `.sdat` titles first | Confirmed | One defined audio family before custom DS engines |
| 2026-11-19 | Codex handles research, core integration and validation; Claude handles later QML UX | Confirmed | Distinct responsibilities with test-gated handoff |
| 2026-11-19 | Reuse mature open-source format/driver work before implementing replacements | Confirmed | Minimize time, risk, and re-discovery |
| 2026-11-19 | Keep a CLI parser/renderer before the GUI | Confirmed | Easier reproducibility and diagnosis |
| 2026-11-19 | Native app with Qt 6/QML, CMake, C++17 integration | Provisional | M0 may justify another engine language or mixed C/C++ |
| 2026-11-19 | Default MIDI loop export uses Duke Nukem CC116/CC117 | Confirmed intent | Matches preferred `sseq2mid -d` convention; actual behavior tested in M4 |
| 2026-11-19 | Use vgmstream for STRM where practical | Provisional | Validate the actual libvgmstream API and needed codecs |
| 2026-11-19 | Use VGMTrans and SSEQPlayer/NCSF as primary implementation candidates | Provisional | Audit actual modularity, fidelity, licenses, and provenance |
| 2026-11-19 | Do not bundle Nintendo copyrighted game audio | Confirmed | User provides input; test fixtures must be legal/synthetic |
| 2026-11-19 | Random SSEQ commands (`0xa0`, `0xb6`) use a fixed-seed generator, so each sequence makes the same choices on every play and export | Confirmed | Owner asked for every song to render; the seed is arbitrary and does not reproduce the game's randomness |

## Open choices for the owner

1. **Final name:** DS Studio, Nitro Sound Studio, or something else? Use DS Studio for documentation until changed.
2. **First supported input:** Start with `.sdat` only (recommended), add direct `.nds` ROM browsing after a working CLI renderer.
3. **Primary engine implementation:** Select after M0 audit; do not assume every candidate can be embedded unchanged.
4. **Project license:** Decide after the dependency/provenance audit. Avoid applying a license that conflicts with reused code.
5. **Preferred packaging:** macOS `.app` and Windows executable/installer first; defer static Qt distribution promises until dependency licenses and toolchains are evaluated.
6. **Renderer correctness target:** Exact DS mixer matching versus strongly accurate perceptual playback; document measured reference gaps either way.
7. **Initial game fixture set:** Pick two or three user-supplied Nitro titles with differing sequence/bank structures, plus a synthetic file. Do not ship copyrighted input.

## Change control

When an item becomes confirmed, record the decision, date, evidence/commit/test if applicable, and what alternatives were rejected. Keep working engine behavior stable after a milestone is accepted; new work should be guarded by automated regression tests.
| 2026-11-19 | Live output uses vendored miniaudio (public domain / MIT-0), behind `ds_studio_playback` only; the core and exports stay audio-device free | Confirmed | Qt Multimedia is not installed and would tie the engine to Qt; miniaudio is one header with a null backend for tests |
| 2026-11-19 | STRM is decoded natively (PCM8/PCM16/IMA-ADPCM, 1-2 channels) instead of linking libvgmstream | Confirmed | The format is small and the synthetic tests pin it; revisit if a title needs another codec |
| 2026-11-19 | Streams export to WAV only; MIDI and SF2 are refused in the window and in the controller | Confirmed | A stream has no score or instruments |
| 2026-11-19 | Sequence and stream titles come from optional JSON song-names files (format after JAudio Studio's song catalogs), applied only in the GUI display layer; sound effects are not named | Confirmed | Names never touch `Asset` records, so sequence/bank/wave links, playback and exports are unaffected. See docs/SONG_NAMES.md |
