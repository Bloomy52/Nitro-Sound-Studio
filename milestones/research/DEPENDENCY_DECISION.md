# Dependency decision

**Recommend adapting the sdatxtract archive reader for M1.** Use its table walks and record layouts from `src/sdat.cpp` and `src/sdat.hpp` at `792cc11ace54f02f466ca27a4a98db16d390b4ad`. Retain Oreo639's copyright and the full MIT permission and disclaimer in the adapted source or its accompanying third-party notices. The four selected INFO/SYMB readers and FAT walk need only the C++17 standard library after removing CLI error/logging helpers. See the [pinned parser](https://github.com/oreo639/sdatxtract/blob/792cc11ace54f02f466ca27a4a98db16d390b4ad/src/sdat.cpp) and [license](https://github.com/oreo639/sdatxtract/blob/792cc11ace54f02f466ca27a4a98db16d390b4ad/LICENSE.md).

Adapt `SDAT::ReadHeader`, `SDATi_ProcessRecordSYMB`, `SDATi_ProcessRecordINFO` and the four INFO record layouts around a bounded little-endian reader. Keep file IDs, table indices, bank IDs and all four wave archive slots through projection. The original code drops those relationships from `SdatFiles`. It also trusts table counts, indexes FAT and symbols without checking the index, reads strings through unbounded pointers and treats zero table offsets as addresses. Replace `MemFile` and the raw pointer output. Defer SSAR records and other metadata tables to an explicitly scoped extension. sdatxtract credits VGMTrans for its SYMB parser. Before copying that helper, trace its historical source and retain the applicable VGMTrans notice, or implement the narrow symbol lookup from the archive layout. The INFO/FAT adaptation is independently useful.

| Candidate | Integration recommendation |
| --- | --- |
| sdatxtract | Selectively adapt the archive code. Exclude the CLI, converters and legacy build. The imported loveemu decoder directory carries its own MIT notice. |
| VGMTrans | Run as an external export and catalog reference. The NDS scanner uses framework-owned `RawFile`, `pRoot` and collections. The C++20 core also brings several generic loader dependencies. Revisit export code once the normalized bank/event formats exist. |
| kode54 SSEQPlayer / CyberBotX in_xsf | Prefer the standalone C++ tree as the first native playback candidate to spike. Limit that spike to a checked input adapter and `Player`/track/channel integration. Gate code reuse on clearing the mixed renderer provenance. Use the Winamp wrapper as a reference. |
| CyberBotX NCSF | External comparison reference. Managed runtime and NuGet dependencies add packaging cost. Its archive/player paths center on sequenced NCSF content. |
| DualRip | External reference for SSAR, playback edge cases, stream WAV and loop behavior. Its Python/NumPy/ndspy runtime and shared FeOS lineage make it a poor native dependency and a correlated sequence playback reference. |
| loveemu sseq2mid | External byte-level MIDI marker oracle. A future exporter can emit the two controllers from the native timeline without embedding the converter. |
| vgmstream | Link only after the stream phase justifies it. Prototype the public C API with optional codecs and plugins disabled; verify the final linked objects, enabled options and notices on each OS. Use standalone SWAV decodes as a cross-check. |

For a future vgmstream build, retain all applicable copyright and permission notices from `COPYING` and included files. Disable FFmpeg, mpg123, Vorbis, G.722.1, G.719, ATRAC9, CELT and Speex in the DS profile and inspect the CMake summary and binary dependencies. The inspected DS STRM/SWAV paths use built-in PCM and IMA-family decoding. Keep tools used as comparators external and independently installed. Before adopting any additional files, record their revision, origin, modifications, per-file notices and actual transitive dependencies. [vgmstream build options](https://github.com/vgmstream/vgmstream/blob/24ffd6ce3e1f34fdebf9f5316d18ad2e162838ce/CMakeLists.txt)

## Open questions

- Which redistributable SSEQPlayer mixer files can be isolated once the cited DeSmuME interpolation and FeOS derivation are traced to original revisions?
- Which real archives expose dynamic bank slots, unusual FAT length conventions, DSi SWAV quirks or multichannel STRM layouts? Use owner-supplied fixtures when available.
- What is the playback fidelity target on DS hardware for timing, envelopes, interpolation and voice stealing? Use hardware captures to decide, especially where FeOS-derived tools agree.
- Which legacy MIDI consumers need marker placement identical to loveemu, and how should DS Studio expose a valid per-track loop when a song has no single global region?
