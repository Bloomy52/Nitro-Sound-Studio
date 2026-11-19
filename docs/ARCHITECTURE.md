# DS Studio — Proposed Architecture

**Status:** Provisional, subject to the M0 code-reuse audit.

## Core boundaries

```text
User-supplied .sdat (later .nds)
              |
      Archive/catalog reader
              |
     Normalized asset model
      /                  \
 SSEQ + SBNK/SWAR      STRM
      |                  |
 Sequence interpreter   vgmstream decoder (candidate)
      |                  |
 DS voice mixer          |
      \                  /
       Common PCM producer
           /        \
     Real-time audio    Offline WAV/export
           |              |
       Qt/QML UI       MIDI + SF2 (from normalized score/instruments)
```

**Rule:** Qt must not leak into `core/`. Audio decoding, sequence execution, and metadata can be tested without a window or audio device.

## Input and format coverage

| Format | Role | Early priority | Note |
| --- | --- | --- | --- |
| `.sdat` | Archive catalog/relationships | P0 | Primary input; SYMB may be missing |
| `.sseq` | Music sequence | P0 | Timing, control flow, and events |
| `.sbnk` | Instrument definitions | P0 | Resolves sample and PSG/noise instruments |
| `.swar` / `.swav` | Wave archive / sample | P0 | PCM8, PCM16, DS IMA-ADPCM as applicable |
| `.ssar` | Sequence archive, often SFX | P1 | Multiple entry points; separate from SSEQ |
| `.strm` | Streamed audio | P1 | Prefer proven vgmstream decoder |
| `.nds` | DS ROM filesystem | P2 | Extract SDAT; not full emulation |

Do not assume every DS title uses SDAT/Nitro Composer. Game-specific systems (e.g., Procyon DSE) are explicitly out of initial scope.

## Proposed modules

```text
core/io/             Bounded binary reads, endianness, source abstraction
core/archive/        SDAT parser and symbol/INFO/FAT relationship resolver
core/model/          Normalized Song, Bank, Instrument, Wave, Loop, Event structs
core/sequence/       SSEQ interpreter and track scheduling
core/synth/          DS voice state, mixing, resampling, ADSR, PSG/noise
core/streams/        Optional libvgmstream adapter
core/exports/        WAV, MIDI, SF2 writers/adapters
cli/                 Inspect/list/render/convert commands
gui/                 C++17 Qt bridge and QML files, added after core gates
tests/               Sanitized parsers, reference comparisons, golden fixtures
third_party/         Only reviewed, pinned, license-compliant dependencies
docs/                Research, architecture decisions, test results
```

This is an *organizational sketch*. Adapt names to the code actually reused; do not create abstraction layers purely for their own sake.

## Interface contract (concept, not fixed function signatures)

The GUI and CLI should share a façade with operations equivalent to:

```cpp
struct CatalogEntry { /* stable ID, name fallback, type, references */ };
struct LoopRegion   { std::uint64_t start_frame, end_frame_exclusive; };
struct RenderInfo   { unsigned sample_rate, channels; /* duration, loops, warnings */ };

// Examples only. The M0 audit decides concrete types and ownership.
open_archive(path) -> archive_handle
list_entries(handle) -> vector<CatalogEntry>
resolve_sequence(handle, id) -> score + bank/wave references
open_player(handle, id, options) -> player_handle
read_pcm(player_handle, frame_count) -> PCM buffer
seek(player_handle, position) -> result
set_looping(player_handle, enabled) -> result
render_to_wav(handle, id, options) -> result
export_midi(handle, id, loop_style) -> result
export_sf2(handle, id, options) -> result
```

Implement explicit lifetime/ownership, error/result types, cancellation, and thread affinity. Choose a stable integer/opaque-ID layer so UI display ordering can change without invalidating references.

## Loop policy

1. **Source semantics first:** Decode SSEQ backward jumps, loop opcodes, track flow, and timing. The internal representation carries a loop in score ticks and/or rendered sample frames with explicit conversion rules.
2. **WAV:** Express an unambiguous loop in the RIFF `smpl` chunk. Internally use `[start, end)` frames; convert to WAV's inclusive `dwEnd` carefully (`end_exclusive - 1`) only for a valid nonempty loop.
3. **MIDI:** Default Duke Nukem-style markers using controller events `0x74`/`0x75`, as produced by loveemu's `sseq2mid -d`. This is a convention, **not** part of the Standard MIDI File looping specification; other players may ignore it.
4. **Fallbacks:** If a song has multiple or conditional loops, report the ambiguity. Never silently invent one global loop from incompatible per-track behavior.

## Export fidelity expectations

- Offline WAV should be determined by the native renderer; sample rate and duration are explicit settings.
- MIDI conversion cannot perfectly encode every SSEQ conditional/random instruction. Log approximations and unsupported events.
- SF2 should represent programs, key zones, tuning, envelopes, wave loops, and percussion as closely as practical; test with an independent SoundFont player.
- The renderer should **never** rely on exported MIDI/SF2 as an intermediate for faithful original DS playback.

## Runtime and safety

- All untrusted binary lengths/offsets are range-checked before allocation/seek.
- Audio callback performs bounded, predictable work and avoids filesystem access or heavyweight allocation.
- Archive and sequence state are separately owned; swapping tracks does not leak voices, decoder state, or pointers.
- The CLI's offline renderer is deterministic for a given input/config/seed. Runtime random events require a documented repeatable seed for testing.
- Parsing errors must be actionable: missing bank, malformed FAT offset, unsupported codec, etc.

## Language decision

Start with a **C++17 public core/API** so well-established C++ parsers can be adapted rather than translated. C17 modules are welcome for standalone codec or DSP code. Qt Quick/QML remains the interface language. If M0 identifies a demonstrably lower-risk C17 solution, record the reasoning before switching.

## Independence

DS Studio has its own repository, build, release, and engine. It does not share a runtime library or versioned dependency with JAudio Studio, NEOS Studio, or NintendoWare Sound Studio. Conceptual reuse and selective code reuse with license verification are allowed.
