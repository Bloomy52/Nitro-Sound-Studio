# M3 · Sequence playback design and fidelity targets

## Source and provenance

M0 identified a mixed-provenance issue in SSEQPlayer's mixer, including FeOS and DeSmuME lineage. M3 uses an original C++17 interpreter and mixer. It reuses DS Studio's existing catalog, its attributed SDAT table parser, and its bounded FAT ranges. The opcode and file-layout references below informed behavior and field interpretation. No upstream player source or DS driver tables are packaged or linked.

- For regular SSEQ commands, confirm command widths, the default note-wait flag, three stack slots, and zero-count loop behavior against the pinned [SSEQPlayer track interpreter](https://gitlab.com/kode54/sseqplayer/-/blob/77222d3657adff358fb4e610d3e56bb7ada8ec24/Track.cpp).
- For bank layout, confirm direct instruments, type 16 key ranges, type 17 splits, and each region's SWAR slot and wave number against the pinned [DualRip SBNK reader](https://github.com/TetraSsky/DualRip/blob/37cfba8af4754b569889563541dd93dada130e9c/dualrip/formats/sdat/sbnk.py).
- For SWAV data, cross-reference the fixed word counts, encoding IDs, and four-byte ADPCM header. The new decoder reads a signed initial predictor, masks and bounds the step index, steps low nibble first, and accounts for the ADPCM header in the loop position. [Pinned SSEQPlayer SWAV reader](https://gitlab.com/kode54/sseqplayer/-/blob/77222d3657adff358fb4e610d3e56bb7ada8ec24/SWAV.cpp) · [Pinned vgmstream SWAV reader](https://github.com/vgmstream/vgmstream/blob/24ffd6ce3e1f34fdebf9f5316d18ad2e162838ce/src/meta/swav.c)

## Fidelity targets and current choices

| Area | M3 behavior | Reference comparison |
| --- | --- | --- |
| Scheduling | Per-track absolute ticks and integer frame accumulator at 48 ticks per quarter note. Global tempo, track starts, calls, returns, jumps, finite repeats and infinite loops run in native bytecode. | Compare note, release and tempo timing and eventual frame counts. Measure the difference from DS driver timer quantization and track ordering. |
| Voices | Sixteen slots. PCM can use all slots and prefers lower IDs, PSG tones use 8–13, and noise uses 14–15. Lowest priority, then quietest estimated voice, is the eviction candidate. | Overfill channels with mixed priorities and compare actual allocation order and quietness criteria with the reference. |
| Pitch and samples | Use SWAV's sample-rate field, semitone tuning, and linear interpolation. Square and LFSR noise advance independently. | Compare signed PCM and ADPCM against known samples, including predictor edge cases. Compare timer-based pitch, waveform polarity, duty cycles, and noise phase. |
| Envelopes and mix | Monotone linear ADSR approximation, linear pan and gain, defined headroom, stereo PCM16 clipping. | Compare attack, decay and release timing and gain curves. A renderer that uses hardware attenuation tables or different gain scaling will produce different PCM. |
| Events and loops | Known unsupported modulation/portamento commands are counted and skipped by operand width. Unknown widths and dynamic command prefixes stop rendering with track and byte offset. Zero-length notes are reported and held until a release or natural sample end. | Validate random, variable, conditional, mute and portamento separately before adding semantics. The first positive-time root-track repeat is a diagnostic. Coordinated multitrack loop classification belongs to the export milestone. |

## Owner validation handoff

CTest includes three synthetic render scenarios (PCM notes, PSG with tempo and counted repeats, and a separately opened noise track) plus duration, looping, overwrite, and malformed-input cases. Run them in Release and with sanitizers where available. Also build and run on Windows with MSVC.

For a real archive, select three SSEQ/SSAR entries using the catalog and render at a shared sample rate. Use at least one PCM-heavy sequence, one multi-track loop, and one PSG/noise or ADPCM sequence. Compare with pinned DualRip or another standalone reference. Start with event timing and stop/loop frame deltas. Compare aligned stereo data at the same rate and gain using RMS and peak error, then listen for missing voices, tuning changes, and release discontinuities. Record the reference revision, indices, rate, duration limit, loop observation and discrepancies. Hardware capture remains the stronger reference for exact mixer fidelity.
