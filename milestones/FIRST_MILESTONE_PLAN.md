# M1 · Loose SDAT catalog

Start after owner acceptance of M0. The exact first coding deliverable is a C++17 core plus `ds-studio inspect <file.sdat> --json` for loose Nitro SDATs. Cover SSEQ, SBNK, SWAR and STRM rows, including original names, file IDs and sequence→bank→wave-archive links. Include a diagnostic when other populated archive tables cannot yet be listed.

1. Establish headless CMake library, CLI and CTest targets. Choose a minimum CMake version available on both supported platforms. Configure clean Apple Clang and Visual Studio/MSVC builds.
2. Adapt the pinned sdatxtract catalog functions and record layouts with attribution. Check section headers, offsets and lengths, size arithmetic, table count against remaining bytes before allocating, bounded string terminators, and FILE/FAT containment. Return typed errors for malformed structure. Preserve stable table IDs when records are sparse.
3. Project names and relationships into the catalog. Use deterministic fallback names such as `SSEQ_0002` keyed by INFO index. Keep the raw optional symbol separately. Resolve bank and SWAR indices independently of file IDs. Preserve four ordered SWAR slots, including `0xffff` as an unused slot. Report dangling references and keep their raw IDs.
4. Emit deterministic JSON with an explicit schema version, stable ordering, diagnostic codes and proper string escaping. Use a nonzero exit code for I/O or structural failure. Read archive inputs without modifying them or writing outputs beside them.
5. Run the [fixture and comparison plan](../docs/research/TEST_INPUTS.md). Record pinned comparator versions and results. Require CTest on macOS Apple Silicon and Windows x64/MSVC and sanitizer coverage on supported local toolchains.

**Acceptance:** Two valid synthetic fixtures agree with independently checked names, counts and relationships. Invalid cases fail predictably without partial successful JSON. Missing metadata remains inspectable where structure is valid. Repeated reads produce identical output.

**Later gates:** Add SSAR/catalog metadata first. Then choose and test a provenance-cleared sequence renderer and optional vgmstream STRM adapter, with measured timing and PCM parity. Add WAV/MIDI/SF2 exports once native event and loop semantics are stable. Bind Qt/QML after the headless catalog/playback APIs are exercised.
