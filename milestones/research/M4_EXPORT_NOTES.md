# M4 · Export format and validation notes

## Loop evidence

The native scheduler supplies both tick and frame positions. A backward top-level jump or zero-count top-level loop must revisit an executed destination after time has advanced. Every track that participates in the repeat must agree on its tick interval. Tracks that ended by the loop start can be part of the intro. The exporter omits markers when tracks disagree, a track is reopened, or a candidate is nested in other control flow. This is a conservative loop detection rule. It does not establish that oscillator phase, instrument envelopes, or residual notes match across the PCM boundary.

WAV uses a `smpl` forward loop with an inclusive end. MIDI uses an exclusive repeat boundary expressed as the tick of CC 117. loveemu writes value 0 for both CC 116 and CC 117, using the mapped track and channel of the loop. Its global marker guards and some nested cases differ from DS Studio. [IBM/Microsoft RIFF specification](https://www.mmsp.ece.mcgill.ca/Documents/AudioFormats/WAVE/Docs/RIFFNEW.pdf) · [Pinned loveemu loop code](https://github.com/loveemu/loveemu-lab/blob/e3e047356cb6d3c0a1a3621339e0892f0d589a67/nds/sseq2mid/src/sseq2mid.c#L594-L635)

Loop history distinguishes tracks and their invocations. A shared command tail cannot end a MIDI export on another track's first visit. Reopening a track resets its MIDI program and controllers before its next note and closes notes from the earlier invocation. Structural scenarios cover both cases. If preallocated history fills, playback continues and marker detection stays conservative.

## MIDI and SoundFont mapping

The MIDI file has a conductor track and one channel track per used SSEQ track, with 48 PPQN. Its timing comes from the same interpreter as PCM playback. MIDI exports note start/duration, program changes, tempo, pan, volume, expression, master volume and pitch bend. A track containing only a drum-range program or programs in the first 128 slots can use MIDI channel 10. The exporter assigns this channel to at most one such track. Other tracks use melodic mappings. When all 16 tracks are melodic, the last uses MIDI port 1. Port-aware playback is required to keep those channels separate. High-numbered melodic programs use CC 0 as bank MSB, CC 32 as zero, and a program within the bank. A synth configured for a different bank-select convention may need channel or preset remapping.

MIDI note events use source durations subject to the export boundary. A zero duration becomes one tick. Ties, overlapping identical notes, DS envelopes and per-voice or modulation behavior can sound different on a MIDI synthesizer. Unknown-width events and random or conditional prefixes stop export. Known unsupported events are diagnosed. Execution is bounded by the tick limit and a command/event budget. MIDI emits through the first positive repeat boundary or the finite end, whichever comes first. A conflicting repeat still bounds the file but emits no loop controllers.

Each SF2 preset refers to one instrument and its decoded or generated sample zones. Programs divide into banks of 128, and type 16 drum programs in the first 128 slots also get a percussion-bank preset (bank 128). The output uses the existing PCM/ADPCM decoding, preserves zone key ranges, approximates ADSR and pan with SoundFont generators, and approximates pulse/noise voices with looped samples. Very short loops are tiled by complete periods to satisfy SF2 loop minima. One-shot samples use zero padding as needed, and every sample has 46 trailing zero guard points. [Creative/E-mu SoundFont Technical Specification §§6–8](https://www.polyphone.io/doc/files/sf_specifications_v2.04.pdf)

## Owner validation

1. Run CTest to inspect the WAV RIFF size and sampler loop bounds, MIDI tempo/note/controller ticks, finite and conflicting repeat behavior, and SF2 preset → instrument → zone → sample references.
2. Extract a simple SSEQ with an intro and a backward loop and run pinned loveemu `sseq2mid -d` on it. Compare CC values, tick positions, and tracks. Repeat for the explicit zero-count loop and record any differences in channel mapping or same-tick event order.
3. Load the generated SF2 into an independent SoundFont player. Audition the exported MIDI with the selected SSEQ's matching bank. Check melodic and percussion presets, key splits, envelope transitions, and loop playback on a PCM sample and a PSG approximation.
4. Use a RIFF reader to check `smpl` against the native trace and listen for discontinuities. Compare WAV PCM when MIDI markers are enabled or omitted. The MIDI option should have no effect on WAV output.
