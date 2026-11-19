# Architecture recommendation

```mermaid
flowchart TD
    SDAT[Loose SDAT] --> Catalog[Bounded catalog reader]
    Catalog --> Model[Immutable catalog and owned archive bytes]
    Model --> CLI[Headless CLI]
    Model --> Seq[SSEQ and SSAR interpreter]
    Model --> STRM[Optional libvgmstream STRM decoder]
    Seq --> Mixer[DS voices and mixer]
    Seq --> MIDI[MIDI exporter]
    Model --> SF2[Bank and SF2 exporter]
    Mixer --> PCM[PCM frames and loop metadata]
    STRM --> PCM
    PCM --> WAV[Offline WAV writer]
    PCM --> Qt[Later Qt audio bridge]
    Model --> QML[Later Qt catalog model]
```

**Catalog.** Adapt upstream `SDAT::ReadHeader(MemFile&, SdatFiles&)` and its record helpers behind an owned archive handle. Expose stable keys `(asset kind, INFO index)`, optional source names, display fallbacks, file IDs, slice offset/length and typed references. Represent missing or unpopulated slots explicitly. Keep format offsets numeric and use checked subranges on demand. Cataloging reads archive metadata and validates payload ranges without decoding payloads. Immutable shared archive storage keeps any later decoder slices alive. A missing SYMB or individual name is a display fallback; broken required section structure fails with a location. A dangling bank or wave link remains inspectable with a diagnostic.

**Sequence and samples.** For a later prototype, kode54's `SDAT(PseudoFile&, uint32_t)` resolves one sequence and its bank/waves. `Player::Setup(const SSEQ*)` borrows the sequence and `Player::GenerateSamples(vector<uint8_t>&, unsigned, unsigned)` writes PCM into a caller buffer. Prefer a value/lifetime adapter around the existing player, once provenance is cleared. Preserve raw bytecode, initial player settings, bounded operand/jump reads, and per-instance program counters, stacks, vars, RNG, and voices. Separate validation from playback. Record command-offset/tick/frame traces and terminal reasons. Model SSAR as entry points into one shared bytecode buffer with per-entry bank and priority, using DualRip as a behavioral reference. Preserve finite loop execution and represent recurring playback separately.

**Streams and export.** A worker-owned libvgmstream context uses `libvgmstream_init`, `libvgmstream_open_stream`, `libvgmstream_render` or `libvgmstream_fill`, `libvgmstream_seek` and `libvgmstream_free`. A `libstreamfile_t` adapter exposes bounded STRM bytes with a synthetic filename ending in `.strm` and implements same-file reopening. Close the initial streamfile after opening. Reopened handles retain shared archive ownership through decoder teardown. Copy render data before the next render and use frame counts consistently. WAV uses PCM and a nonempty half-open frame range converted to RIFF `smpl`'s inclusive end. MIDI uses sequence ticks. SF2 uses instrument zones, sample IDs, tuning, envelopes and wave loops. PSG and noise exported as samples and DS envelope conversions are approximations. VGMTrans's `VGMSeq::saveAsMidi` and `conversion::createSF2File` are candidate export references with dependencies on its component model.

**Threads.** The CLI can operate synchronously. Qt/QML will call the same core through a C++ model façade and schedule parse/decode on workers. Keep each mutable player and decoder on one owning thread. For real time, hand prepared PCM to the device via a bounded buffer; the callback drains frames and supplies silence on underrun. Send seek/stop/switch commands to the worker, cancel stale work and reset buffered audio before publishing a new playback session. Progress and catalog snapshots travel back to the UI. The first milestone needs only the catalog portion.
