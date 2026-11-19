# Reuse, Licensing, and Source Audit

**Date reviewed:** 2026-11-19  
**Status:** Candidate inventory only. Listing a license does **not** establish that every transitive source file can safely be copied. Pin and inspect the exact commit before inclusion.

## The work we should avoid redoing

SDAT file structure and relationships, SSEQ commands, bank/wave decoding, STRM output, MIDI translation, sample loops, and software synthesis already have independent open-source implementations. The project's added value should be robust integration, fidelity verification, workflows, UI, and predictable exports — not a novel SDAT parser written for its own sake.

## Candidate matrix

| Project | Main language | Declared repository license | Existing capabilities | Initial role |
| --- | --- | --- | --- | --- |
| [VGMTrans](https://github.com/vgmtrans/vgmtrans) | C++ | Zlib | SDAT recognition, SSEQ/SBNK/SWAR processing; MIDI/SF2/DLS export and playback preview | **Top candidate** for parser/export code reuse |
| [SSEQPlayer (kode54)](https://github.com/kode54/SSEQPlayer) | C++ | WTFPL-2.0 reported by consumers; verify exact files | SDAT structures, SSEQ playback (also used for NCSF) | **Top candidate** for native synthesis basis |
| [CyberBotX NCSF](https://github.com/CyberBotX/NCSF) | C# | MIT (repository) | Updated NCSF/SDAT playback/timing; describes using Pokémon Diamond decompilation C code | Reference and possible alternative engine, with additional provenance review |
| [DualRip](https://github.com/TetraSsky/DualRip) | Python | MIT | SDAT/SSAR/3DS parsing, real-time sequence rendering, loop-aware WAV `smpl`, tests | **Top independent comparison** for DSP/loops and UI contract ideas |
| [loveemu sseq2mid](https://github.com/loveemu/loveemu-lab/tree/master/nds/sseq2mid) | C | Reuse terms **to verify**; source says redistribution permitted but not a standard SPDX declaration in the reviewed file | SSEQ→MIDI, Duke `-d` CC 116/117, FF7 `-7` text markers | Semantic reference and possible adapted MIDI exporter |
| [vgmstream](https://github.com/vgmstream/vgmstream) | C | ISC (core) | STRM and many streamed Nintendo formats; sample-accurate loop metadata | Preferred streamed-audio decoder via public library API |
| [sdatxtract](https://github.com/oreo639/sdatxtract) | C/C++ (verify source) | MIT (repository) | Extracts SDAT files and uses loveemu's converters | Optional archive extraction comparator; assess imported code separately |
| [FeOS Sound System](https://github.com/fincs/FSS) | DS-native C/C++ | WTFPL | DS hardware SSEQ/SBNK/SWAR player | Historical algorithm/reference, **not** a native-desktop drop-in |
| [Nitro Studio 2](https://github.com/Gota7/NitroStudio2) | C# | No top-level license identified in reviewed repository | SDAT editor and detailed format specifications | Documentation and independent parser comparison; do not copy until terms verified |
| [ndspy](https://github.com/RoadrunnerWMC/ndspy) | Python | GPL-3.0 | Documented SDAT/DS filesystem and compression handling | Reference/test utility; avoid combining its source into permissively licensed core without compatibility analysis |
| [Kermalis VGMusicStudio](https://github.com/Kermalis/VGMusicStudio) | C# | LGPL-3.0 | SDAT player/visualizer and reference renderer | Comparison/reference, not default engine dependency |

**Licensing reality:** If code is reused, inspect actual source headers, bundled third-party code, dependencies, build options, and licenses. Some implementations derive behavior from proprietary game decompilations; investigate provenance before distribution. Treat all decisions as provisional until written down in `docs/DEPENDENCY_DECISION.md`.

## Priority investigation questions

### VGMTrans

- Is SDAT decoding separable from the GUI and generic VGM collection framework?
- Can the DS-specific parser/sequence/bank/wave classes be compiled as a small C++17 library?
- What is already implemented in MIDI and SF2 export? How does it map percussion, envelope regions, PSG/noise, and loops?
- What third-party libraries appear in the relevant dependency graph?

### SSEQPlayer / NCSF

- Does it take a **loose SDAT**, or does it expect a wrapped NCSF/miniNCSF file? If wrapped, where is the adaptation boundary?
- Does it render portable PCM frames from native desktop code with no Winamp/foobar/Qt runtime?
- How are tracks, priority, channel allocation, PSG/noise, sample interpolation, tempo, conditional flow, and seeking handled?
- Are its dependencies and their license/provenance acceptable? How accurate is it relative to newer NCSF behavior?

### DualRip

- How close are its DS and 3DS renderers to a reference waveform? Which tests are genuinely independent versus derived from the same upstream?
- Which DS sound/loop cases are covered by its golden tests?
- Could it serve as a differential test tool without becoming a runtime dependency?

### loveemu sseq2mid

- Is it useful as a **reference** instead of a production conversion engine? It dates to 2007 and has TODO handlers for some conditional/variable/random commands.
- Confirm exact redistribution/license terms at repository and subdirectory/file level.
- Reproduce `-d` loop semantics (MIDI CC `0x74` start and CC `0x75` end) and tick positions, including intros and backward branches.

### vgmstream

- Use `libvgmstream.h` public API; its internal structs are not a stable integration contract.
- Confirm NDS STRM support, loop metadata, and the build's optional codec dependencies.
- Do not expect it to synthesize SSEQ. Its maintainers explicitly exclude sequenced audio from its design.

## Decision process

1. Capture and pin the **exact commit SHA** for each dependency/reference.
2. Record import scope (file list), author attribution, license notices, transitive dependencies, and license compatibility.
3. Compile or run each candidate independently on at least two representative, locally supplied SDATs.
4. Compare archive counts/metadata and playback/export behavior. Record correctness *and* maintenance cost.
5. Choose the minimum components that can be integrated cleanly. Avoid bundling multiple engines unnecessarily.
6. Vendor/submodule/link only after explicit decision; keep an `ATTRIBUTIONS.md` / third-party notices file once code is incorporated.
7. Do not assume "MIT project" means every vendored or decompiled file is MIT.

## Suggested initial stack (hypothesis, not decision)

- **Archive/sequence/bank interpretation:** selected VGMTrans C++ components if modular enough.
- **Native synthesis:** tested SSEQPlayer-derived engine or an independently licensed implementation; prove this choice with audio comparisons.
- **Streams:** libvgmstream for STRM.
- **MIDI:** adapt and test the proven VGMTrans exporter, using loveemu `sseq2mid -d` as the loop-marker reference.
- **SF2:** adapt proven VGMTrans code, validate against external synthesizers.
- **Comparison:** DualRip and newer CyberBotX NCSF (without runtime embedding by default).

This intentionally minimizes new engine code. If the C++ components cannot be isolated cleanly, report the reason rather than force them into an unstable architecture.

## Research links

- [VGMTrans official repository](https://github.com/vgmtrans/vgmtrans) — use official GitHub releases, not an unaffiliated `vgmtrans.com` site.
- [vgmstream usage: why sequences are out of scope](https://github.com/vgmstream/vgmstream/blob/master/doc/USAGE.md#sequences-and-streams)
- [vgmstream development and public API](https://github.com/vgmstream/vgmstream/blob/master/doc/DEV.md)
- [sseq2mid source and loop options](https://github.com/loveemu/loveemu-lab/blob/master/nds/sseq2mid/src/sseq2mid.c)
- [Nitro Studio 2 SDAT documentation](https://gota7.github.io/NitroStudio2/specs/soundData.html)
- [ndspy SDAT structure reference](https://ndspy.readthedocs.io/en/stable/appendices/sdat-structure.html)

## Vendored in M5

| Component | Where | License | Used for |
| --- | --- | --- | --- |
| [miniaudio](https://miniaud.io) v0.11.26 | `third_party/miniaudio/` (header and license copied unchanged) | Public domain (Unlicense) or MIT-0, at your choice | Live audio output (`src/playback.cpp`, implementation in `src/miniaudio_impl.cpp`; decoding, encoding and generation are compiled out) |
