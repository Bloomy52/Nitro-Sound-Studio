# Codex Kickoff — Initial Assignment

**Purpose:** Give Codex a bounded first task that makes a good long-term architecture decision before implementing audio code.

## Ready-to-paste task

> We are starting a new, independent native desktop project tentatively named **DS Studio**. Its purpose is to inspect, play, and export Nintendo DS/DSi Nitro Composer SDAT audio. It is **not** a rewrite of JAudio Studio and must not modify that repository. NintendoWare Sound Studio is a separate future application.
>
> Initial technical direction is Qt 6/QML for the later GUI, C++17/CMake for native code (with C17 modules when useful), and a headless CLI engine first. Prioritize **proven code reuse** and accurate results over building everything ourselves.
>
> **Your first assignment is RESEARCH AND VERIFICATION ONLY. Do not write the audio engine, vendor dependencies, change project licensing, create a GUI, or begin broad implementation in this phase.**
>
> 1. Inspect the actual source and licensing/provenance for VGMTrans, SSEQPlayer (kode54/CyberBotX), CyberBotX NCSF, DualRip, loveemu sseq2mid, and vgmstream. Include sdatxtract or other relevant utilities if useful. Pin the exact revisions you inspected.
> 2. Map how each handles SDAT archive tables, SSEQ control flow, SBNK instrument zones, SWAR/SWAV samples, SSAR effects, STRM playback, MIDI/SF2 exports, and DS-specific voice/mixer behavior.
> 3. Assess integration feasibility into a C++17/CMake cross-platform core — distinguish code we can link, code we can selectively adapt, and reference-only projects. Evaluate third-party dependencies and redistributability; do not assume all files share a top-level license.
> 4. Specifically investigate Duke Nukem-style MIDI loop markers (CC `0x74`/`0x75`) in loveemu's `sseq2mid -d`. Explain how to preserve original SSEQ looping internally and output those markers without deriving engine behavior from MIDI.
> 5. Identify what existing implementations do not handle, especially random/conditional SSEQ instructions and missing archive metadata. Don't invent support; provide exact locations and evidence.
> 6. If user-supplied test inputs are available, make **read-only**, repeatable comparisons for archive names/counts and rendered output. If there are no sample inputs, define a synthetic test plan and stop short of claiming playback verified.
> 7. Produce a concise `docs/DEPENDENCY_DECISION.md`, a candidate architecture diagram, an implementation milestone plan, and a list of unresolved questions. Recommend the **smallest** implementable stack with justification and license notices.
>
> Keep the task focused. Report a short executive summary, sources/commits, integration risks, and the exact suggested next coding milestone. Only create logical commits if the project repository and commit authorization are established; do not push or publish without permission. Stop and ask only for a blocking issue or when a test requires an input I must supply.

## Required output from Codex

- `docs/DEPENDENCY_DECISION.md`: candidates, commits, licenses, modules to integrate, alternatives rejected, provenance/attribution notes.
- `docs/ARCHITECTURE_RECOMMENDATION.md`: actual reusable APIs, memory/thread boundaries, CLI/Qt integration, gaps and tradeoffs.
- `docs/FIRST_MILESTONE_PLAN.md`: bite-sized implementation tasks and acceptance tests.
- `docs/TEST_INPUTS.md`: synthetic fixtures and optional user-supplied inputs needed to validate the recommendation.
- End-of-task summary: what was *observed* versus inferred, and what has *not* been tested.

## A possible second assignment (only after owner acceptance)

> Implement the approved minimum SDAT catalog/CLI slice from the research decision. Reuse the exact selected parser components as documented; don't replace them with new hand-written parsers unless the decision explicitly requires it. Make the build/test harness portable, add negative-input handling and at least two metadata comparisons, and commit each logically isolated change. Leave GUI and full synthesis for later gates.

## Review rubric

Accept M0 when the selected stack is plausible on macOS + Windows, citations point to actual source paths/commits, there are no unexplained license dependencies, unsupported SSEQ features are acknowledged, and the next implementation step can be completed without inventing a new full engine.
