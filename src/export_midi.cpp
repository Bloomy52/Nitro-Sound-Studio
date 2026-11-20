#include "export_midi.h"
#include "audio_output.h"
#include "sequence_trace.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <stdexcept>
#include <vector>

namespace ds_studio {
namespace {

using Bytes = std::vector<std::uint8_t>;
using detail::EventKind;

struct Message {
    std::uint32_t tick;
    unsigned order;
    std::array<std::uint8_t, 10> bytes{};
    std::size_t size;
};
using Track = std::vector<Message>;

void add(Track& track, std::uint32_t tick, std::initializer_list<unsigned> bytes,
         unsigned order = 2) {
    Message message{tick, order, {}, bytes.size()};
    std::transform(bytes.begin(), bytes.end(), message.bytes.begin(),
                   [](unsigned value) { return static_cast<std::uint8_t>(value); });
    track.push_back(message);
}

void integer(Bytes& output, std::uint32_t value, unsigned width) {
    while (width) {
        output.push_back(static_cast<std::uint8_t>(value >> (8 * --width)));
    }
}

void vlq(Bytes& output, std::uint32_t value) {
    std::array<std::uint8_t, 4> encoded{};
    std::size_t first = encoded.size() - 1;
    encoded[first] = static_cast<std::uint8_t>(value & 127);
    while ((value >>= 7) != 0) {
        encoded[--first] = static_cast<std::uint8_t>(128 | (value & 127));
    }
    output.insert(output.end(), encoded.begin() + first, encoded.end());
}

void write_track(detail::OutputFile& output, Track& track, std::uint32_t end) {
    std::stable_sort(track.begin(), track.end(), [](const auto& left, const auto& right) {
        return left.tick != right.tick ? left.tick < right.tick : left.order < right.order;
    });
    Bytes data;
    std::uint32_t previous = 0;
    for (const auto& message : track) {
        vlq(data, message.tick - previous);
        data.insert(data.end(), message.bytes.begin(), message.bytes.begin() + message.size);
        previous = message.tick;
    }
    vlq(data, end - previous);
    data.insert(data.end(), {0xff, 0x2f, 0});
    Bytes chunk{'M', 'T', 'r', 'k'};
    integer(chunk, static_cast<std::uint32_t>(data.size()), 4);
    output.write(chunk.data(), chunk.size());
    output.write(data.data(), data.size());
}

void tempo(Track& track, std::uint32_t tick, unsigned bpm, MidiExportReport& report) {
    const auto raw = 60000000u / bpm;
    const auto micros = std::min(raw, 0xffffffu);
    report.tempo_clamped |= micros != raw;
    add(track, tick, {0xff, 0x51, 3, micros >> 16, (micros >> 8) & 255, micros & 255});
}

struct Channel {
    unsigned number = 0;
    unsigned port = 0;
    bool active = false;
};

bool before_end(const detail::SequenceEvent& event, const detail::SequenceTrace& trace) {
    return !trace.repeated || event.tick < trace.report.ticks;
}

std::array<Channel, 16> assign_channels(const detail::SequenceTrace& trace, MidiExportReport& report) {
    std::array<Channel, 16> channels{};
    std::array<unsigned, 16> program{};
    std::array<bool, 16> percussion{};
    std::array<bool, 16> melodic{};
    for (const auto& event : trace.events) {
        if (!before_end(event, trace)) continue;
        const auto id = event.track;
        if (event.kind == EventKind::track_reset) {
            program[id] = 0;
        } else if (event.kind == EventKind::program) {
            program[id] = event.value;
        } else if (event.kind == EventKind::note) {
            channels[id].active = true;
            const auto patch = program[id];
            if (patch < 128 && patch < trace.percussion_programs.size() && trace.percussion_programs[patch]) {
                percussion[id] = true;
            } else {
                melodic[id] = true;
            }
        }
    }
    if (trace.report.export_loop) channels[trace.report.export_loop->track].active = true;

    bool channel_nine_used = false;
    unsigned next_channel = 0;
    for (std::size_t id = 0; id < channels.size(); ++id) {
        auto& channel = channels[id];
        if (!channel.active) continue;
        if (percussion[id] && !melodic[id] && !channel_nine_used) {
            channel.number = 9;
            channel_nine_used = true;
            continue;
        }
        if (next_channel == 9) ++next_channel;
        channel.number = next_channel % 16;
        channel.port = next_channel / 16;
        report.extra_port |= channel.port != 0;
        ++next_channel;
    }
    return channels;
}

void program(Track& track, std::uint32_t tick, unsigned channel, unsigned patch) {
    if (patch >= 128u * 128u || (channel == 9 && patch >= 128)) {
        throw std::runtime_error("SSEQ program is outside the MIDI/SoundFont bank mapping");
    }
    if (channel != 9) {
        add(track, tick, {0xb0 | channel, 0, patch / 128});
        add(track, tick, {0xb0 | channel, 32, 0});
    }
    add(track, tick, {0xc0 | channel, patch % 128});
}

void bend_range(Track& track, std::uint32_t tick, unsigned control, unsigned range) {
    add(track, tick, {control, 101, 0});
    add(track, tick, {control, 100, 0});
    add(track, tick, {control, 6, range});
    add(track, tick, {control, 38, 0});
    add(track, tick, {control, 101, 127});
    add(track, tick, {control, 100, 127});
}

// MIDI players square CC7, but the sequence volume scales amplitude linearly, so it folds in as a
// square root.
unsigned channel_volume(unsigned volume, unsigned sequence_volume) {
    return static_cast<unsigned>(std::lround(volume * std::sqrt(sequence_volume / 127.0)));
}

void channel_event(Track& track, const detail::SequenceEvent& event, unsigned channel,
                   std::uint32_t end, unsigned sequence_volume) {
    const auto time = event.tick;
    const auto value = event.value;
    const auto control = 0xb0 | channel;
    switch (event.kind) {
    case EventKind::note:
        if (time >= end) break;
        if (event.velocity == 0) {
            add(track, time, {0x80 | channel, value, 0}, 0);
        } else {
            add(track, time, {0x90 | channel, value, event.velocity});
            const auto end_note = std::min<std::uint64_t>(end,
                static_cast<std::uint64_t>(time) + std::max(event.duration, 1u));
            add(track, static_cast<std::uint32_t>(end_note), {0x80 | channel, value, 0}, 0);
        }
        break;
    case EventKind::program: program(track, time, channel, value); break;
    case EventKind::volume: add(track, time, {control, 7, channel_volume(value, sequence_volume)}); break;
    case EventKind::pan: add(track, time, {control, 10, value}); break;
    case EventKind::expression: add(track, time, {control, 11, value}); break;
    case EventKind::bend: {
        const auto bend = value * 64;
        add(track, time, {0xe0 | channel, bend & 127, bend >> 7});
        break;
    }
    case EventKind::bend_range:
        bend_range(track, time, control, value);
        break;
    case EventKind::modulation: add(track, time, {control, 1, value}); break;
    case EventKind::track_reset:
        add(track, time, {control, 123, 0});
        program(track, time, channel, 0);
        add(track, time, {control, 7, channel_volume(127, sequence_volume)});
        add(track, time, {control, 10, 64});
        add(track, time, {control, 11, 127});
        add(track, time, {0xe0 | channel, 0, 64});
        add(track, time, {control, 1, 0});
        bend_range(track, time, control, 2);
        break;
    case EventKind::tempo:
    case EventKind::master_volume:
        break;
    }
}

}

MidiExportReport export_midi(const std::filesystem::path& archive, std::uint32_t index,
                             std::optional<std::uint32_t> effect,
                             const std::filesystem::path& destination, std::uint32_t max_ticks,
                             bool duke_markers) {
    if (max_ticks == 0 || max_ticks > 0x0fffffff) {
        throw std::invalid_argument("MIDI tick limit must be between 1 and 268435455");
    }

    const auto trace = detail::trace_sequence(archive, index, effect, max_ticks);
    const auto state = trace.report.state;
    if (state != PlaybackState::playing && state != PlaybackState::finished) {
        throw std::runtime_error(std::string(playback_state_name(state)) + " at track "
            + std::to_string(trace.report.stop_track) + ", sequence byte "
            + std::to_string(trace.report.stop_offset));
    }
    auto end = static_cast<std::uint32_t>(trace.report.ticks);
    if (state == PlaybackState::finished) {
        for (const auto& event : trace.events) {
            if (event.kind != EventKind::note) continue;
            const auto end_note = static_cast<std::uint64_t>(event.tick) + std::max(event.duration, 1u);
            end = static_cast<std::uint32_t>(std::max<std::uint64_t>(end,
                std::min<std::uint64_t>(max_ticks, end_note)));
        }
    }

    const bool emit_markers = duke_markers && trace.report.export_loop.has_value();
    MidiExportReport report{trace.report, end, emit_markers,
                            trace.repeated && !trace.report.export_loop,
                            trace.limited, false, false};
    const auto channels = assign_channels(trace, report);
    std::array<Track, 16> tracks;
    Track conductor;
    tempo(conductor, 0, 120, report);
    unsigned count = 1;
    const auto sequence_volume = std::min(trace.initial_volume, 127u);
    for (std::size_t id = 0; id < tracks.size(); ++id) {
        const auto& channel = channels[id];
        if (!channel.active) continue;
        ++count;
        auto& track = tracks[id];
        if (channel.port) add(track, 0, {0xff, 0x21, 1, channel.port});
        program(track, 0, channel.number, 0);
        add(track, 0, {0xb0 | channel.number, 7, channel_volume(127, sequence_volume)});
    }
    // A note-off from an earlier invocation must not terminate a note on the reopened channel.
    std::vector<std::uint32_t> note_limits(trace.events.size(), end);
    std::array<std::uint32_t, 16> next_reset;
    next_reset.fill(end);
    for (std::size_t i = trace.events.size(); i > 0; --i) {
        const auto& event = trace.events[i - 1];
        if (!before_end(event, trace)) continue;
        note_limits[i - 1] = next_reset[event.track];
        if (event.kind == EventKind::track_reset) next_reset[event.track] = event.tick;
    }
    for (std::size_t i = 0; i < trace.events.size(); ++i) {
        const auto& event = trace.events[i];
        if (!before_end(event, trace)) continue;
        const auto channel = channels[event.track];
        if (event.kind == EventKind::tempo) {
            tempo(conductor, event.tick, event.value, report);
        } else if (event.kind == EventKind::master_volume) {
            const auto volume = event.value * 129;
            add(conductor, event.tick, {0xf0, 7, 0x7f, 0x7f, 4, 1, volume & 127, volume >> 7, 0xf7});
        } else if (channel.active) {
            channel_event(tracks[event.track], event, channel.number, note_limits[i], sequence_volume);
        }
    }

    if (emit_markers) {
        const auto& loop = *trace.report.export_loop;
        auto& track = tracks[loop.track];
        const auto control = 0xb0 | channels[loop.track].number;
        add(track, static_cast<std::uint32_t>(loop.first_tick), {control, 0x74, 0}, 1);
        add(track, static_cast<std::uint32_t>(loop.repeat_tick), {control, 0x75, 0}, 1);
    }

    detail::OutputFile output(destination);
    Bytes header{'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 1};
    integer(header, count, 2);
    integer(header, 48, 2);
    output.write(header.data(), header.size());
    write_track(output, conductor, end);
    for (std::size_t id = 0; id < tracks.size(); ++id) {
        if (channels[id].active) write_track(output, tracks[id], end);
    }
    output.commit();
    return report;
}

}
