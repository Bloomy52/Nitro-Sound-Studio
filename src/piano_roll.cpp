#include "piano_roll.h"
#include "sequence_trace.h"

#include <algorithm>
#include <array>
#include <map>

namespace ds_studio {

PianoRoll build_piano_roll(const std::filesystem::path& archive, std::uint32_t index,
                           std::optional<std::uint32_t> effect, std::uint32_t max_ticks) {
    using detail::EventKind;
    const auto trace = detail::trace_sequence(archive, index, effect, max_ticks);
    PianoRoll roll;
    roll.state = trace.report.state;
    roll.limited = trace.limited;

    // One tick lasts 60 / (tempo * 48) seconds; a tempo change applies from its own tick.
    std::map<std::uint32_t, unsigned> tempos{{0, 120}};
    for (const auto& event : trace.events) {
        if (event.kind == EventKind::tempo && event.value) tempos[event.tick] = event.value;
    }
    struct Span { std::uint32_t tick; double seconds; double per_tick; };
    std::vector<Span> spans;
    double seconds = 0;
    std::uint32_t last_tick = 0;
    double per_tick = 60.0 / (120 * 48);
    for (const auto& [tick, tempo] : tempos) {
        seconds += (tick - last_tick) * per_tick;
        per_tick = 60.0 / (tempo * 48.0);
        spans.push_back({tick, seconds, per_tick});
        last_tick = tick;
    }
    const auto at = [&](std::uint64_t tick) {
        auto next = std::upper_bound(spans.begin(), spans.end(), tick,
            [](std::uint64_t value, const Span& span) { return value < span.tick; });
        const auto& span = *(next - 1);
        return span.seconds + (tick - span.tick) * span.per_tick;
    };

    std::array<unsigned, 16> program{};
    bool any = false, any_note = false;
    for (const auto& event : trace.events) {
        if (event.track >= program.size()) continue;
        if (event.kind == EventKind::program) {
            program[event.track] = event.value;
        } else if (event.kind == EventKind::note) {
            const auto length = std::max(event.duration, 1u);
            const bool drum = program[event.track] < trace.percussion_programs.size()
                && trace.percussion_programs[program[event.track]];
            const double start = at(event.tick);
            const double end = at(static_cast<std::uint64_t>(event.tick) + length);
            roll.notes.push_back({start, end, event.value, event.track, event.velocity, drum});
            roll.parts |= 1u << event.track;
            roll.seconds = std::max(roll.seconds, end);
            roll.all_key_low = any_note ? std::min(roll.all_key_low, event.value) : event.value;
            roll.all_key_high = any_note ? std::max(roll.all_key_high, event.value) : event.value;
            any_note = true;
            if (!drum) {
                roll.key_low = any ? std::min(roll.key_low, event.value) : event.value;
                roll.key_high = any ? std::max(roll.key_high, event.value) : event.value;
                any = true;
            }
        }
    }
    std::stable_sort(roll.notes.begin(), roll.notes.end(),
        [](const RollNote& a, const RollNote& b) { return a.start < b.start; });
    if (const auto& loop = trace.report.export_loop; loop && loop->first_tick < loop->repeat_tick) {
        roll.loop_start = at(loop->first_tick);
        roll.loop_end = at(loop->repeat_tick);
        roll.seconds = std::max(roll.seconds, roll.loop_end);
    } else {
        roll.seconds = std::max(roll.seconds, at(trace.report.ticks));
    }
    return roll;
}

}
