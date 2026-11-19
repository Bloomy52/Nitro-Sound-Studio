# Test inputs and repeatable comparisons

No sample SDAT, NDS, NCSF, WAV or SSEQ files were found in the project tree. No fixture was generated or rendered during M0. Build the following in M1 and later phases.

## M1 synthetic archives

| Fixture | Expected catalog |
| --- | --- |
| Named archive | Two sequences with distinct names both reference bank INFO index 1. Bank 0 is empty. Bank 1 links its four slots to wave archive indices 2, 0, unused, 1 in that order. Include three wave archives and one named STRM. Arrange FAT files in a different order from INFO, with at least two asset IDs differing from their file IDs. |
| Unnamed archive | Omit SYMB entirely. Keep a hole before a valid sequence, include an unused wave slot, and include an empty optional table. Verify stable fallback names, no phantom rows, and correct valid links. |
| Partial symbols and links | Present SYMB with a zero string offset and a symbol table shorter than the corresponding INFO table. Keep a dangling bank ID and an invalid non-sentinel wave link. Verify typed diagnostics and fallback by INFO index. |
| Invalid structure | Truncate a record and section header; set section/string/table offsets past their containing block; omit INFO or FAT; use a huge table count, invalid FAT ID or a payload range crossing FILE. Check deterministic failure and bounded memory use. |

Construct valid byte fixtures independently of the adapted parser and record their expected tables manually. Run DS Studio twice on each file and compare deterministic JSON. Compare both valid fixtures to pinned ndspy via `ndspy.soundArchive.SDAT.fromFile` and its sequences, banks, waveArchives and streams. Use independently checked FAT IDs/ranges from the byte layout where that API hides them. Optionally compare VGMTrans's visible named SSEQ collections for complete playable relationships. Normalize source names, generated names, holes and table counts explicitly before comparison. Never equate a VGMTrans visible collection count to the number of SSEQ INFO slots.

## Playback and export fixtures

- **SSEQ and SSAR:** Cover track opening, note/rest/tempo, calls/returns, finite and infinite loops, zero-time cycles and two SSAR entries into one shared blob with different banks. Compare offsets, event order and absolute ticks. Add a variable/compare/false-IF sequence and RNG operand overrides, including skipped prefixes. Fix the seed or record the RNG trace. Use the [marker tests](LOOP_BEHAVIOR.md) for MIDI.
- **Banks and voices:** Use single-note, drum-range and split-key instruments. Test PCM8, PCM16, DS IMA, valid sample loop boundaries, PSG and noise, envelope stages and more than 16 concurrent note requests under different priorities. Separate sample decoder checks from mixer parity.
- **STRM and WAV:** Use mono and stereo PCM/IMA, distinct channel patterns, a loop crossing a block boundary, a short final block and truncation. Compare WAV PCM/frame count and stream loop frames against pinned vgmstream. Verify RIFF `smpl` uses the inclusive end and that unwritable or ambiguous loops yield diagnostics.
- **SF2:** Check key boundaries, program and sample mapping, tuning and sample loops with an independent SF2 player. Label envelope and PSG approximations.

## Optional owner-supplied inputs

Use two loose SDATs with different bank layouts, ideally one with incomplete symbols or dynamic slots and one with named SSAR entries and STRM. Keep input assets and exported game audio outside Git. Record an alias, SHA-256, exact tool revisions, input and output options, and expected index/name/link counts. Read source files in place and place comparator outputs in scratch storage; check source hashes before and after.

For sequence audio, compare one controlled iteration against standalone SSEQPlayer or NCSF and DualRip, then use a DS hardware capture if available. Align the start and control sample rate, gain, channels, interpolation and seed before measuring duration, loop-boundary deltas, peak error and RMS error. Compare event or voice traces before correcting audio differences. Shared FeOS ancestry makes those renderers correlated references; agreement alone cannot establish hardware parity.
