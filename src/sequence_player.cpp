#include "sequence_player.h"
#include "sequence_inputs.h"
#include "sequence_trace.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace ds_studio {
namespace {

constexpr unsigned track_count = 16;
constexpr auto unvisited = std::numeric_limits<std::uint64_t>::max();
constexpr double signal_scale = 8192.0;
constexpr std::size_t trace_event_limit = 250000;
// The driver updates envelopes and levels every 64 * 2728 cycles of the 33.51 MHz ARM7 clock.
constexpr double driver_update_seconds = 64.0 * 2728.0 / 33513982.0;
// Driver levels are centibels (tenths of a decibel); the hardware is silent at -72.3 dB.
constexpr int silent_level = -723;
// Envelope levels keep 7 fraction bits below the centibel.
constexpr int envelope_floor = silent_level * 128;

struct Visit {
    std::uint64_t frame = 0;
    std::uint64_t tick = unvisited;
    std::uint64_t key = 0;
    std::uint64_t generation = 0;
};

// Reserve history before playback so recording a shared command tail never allocates.
class VisitHistory {
public:
    explicit VisitHistory(std::size_t bytes) {
        constexpr std::size_t maximum = 1u << 18;
        const auto requested = std::min(bytes, maximum / 4) * 4;
        std::size_t capacity = 32;
        while (capacity < requested) capacity *= 2;
        slots_.resize(capacity);
    }

    Visit* find(unsigned track, std::size_t address) noexcept {
        const auto key = (static_cast<std::uint64_t>(address) << 4) | track;
        const auto mask = slots_.size() - 1;
        const auto hash = key * 0x9e3779b97f4a7c15ull;
        auto index = static_cast<std::size_t>(hash ^ (hash >> 32)) & mask;
        for (unsigned probe = 0; probe < 32; ++probe, index = (index + 1) & mask) {
            auto& visit = slots_[index];
            if (visit.tick == unvisited || visit.key == key) return &visit;
        }
        return nullptr;
    }

    bool remember(unsigned track, std::size_t address, std::uint64_t generation,
                  std::uint64_t frame, std::uint64_t tick) noexcept {
        auto* visit = find(track, address);
        if (!visit || (visit->tick == unvisited && count_ == slots_.size() / 2)) return false;
        if (visit->tick == unvisited) ++count_;
        if (visit->tick == unvisited || visit->generation != generation) {
            *visit = {frame, tick, (static_cast<std::uint64_t>(address) << 4) | track, generation};
        }
        return true;
    }

private:
    std::vector<Visit> slots_;
    std::size_t count_ = 0;
};

enum class StackKind { call, loop };
struct StackEntry {
    StackKind kind;
    std::size_t address;
    unsigned remaining;
};

struct Track {
    bool active = false;
    bool note_wait = true;
    bool tie = false;
    std::size_t pc = 0;
    std::uint64_t ready = 0;
    unsigned program = 0;
    unsigned volume = 127;
    unsigned expression = 127;
    unsigned pan = 64;
    unsigned priority = 64;
    int transpose = 0;
    int bend = 0;
    unsigned bend_range = 2;
    unsigned mod_depth = 0;
    unsigned mod_speed = 16;
    unsigned mod_range = 1;
    unsigned mod_type = 0;
    unsigned mod_delay = 0;
    std::array<unsigned, 4> envelope{255, 255, 255, 255};
    std::array<StackEntry, 3> stack{};
    std::size_t depth = 0;
};

// Centibels for a 0-127 volume, velocity or sustain value: 40 log10(value / 127), so the amplitude is
// the squared fraction. Zero is silent.
int squared_level(unsigned value) {
    value = std::min(value, 127u);
    if (value == 0) return -32768;
    return std::max(static_cast<int>(std::lround(400.0 * std::log10(value / 127.0))), silent_level + 1);
}

// Centibels for a sequence's INFO volume, which scales amplitude linearly.
int linear_level(unsigned value) {
    value = std::min(value, 127u);
    if (value == 0) return -32768;
    return static_cast<int>(std::lround(200.0 * std::log10(value / 127.0)));
}

// Envelope level lost per driver update in decay and release (1/128 cB).
int fall_rate(unsigned value) {
    value = std::min(value, 127u);
    if (value == 127) return 0xffff;
    if (value == 126) return 0x3c00;
    if (value < 50) return static_cast<int>(value) * 2 + 1;
    return 0x1e00 / (126 - static_cast<int>(value));
}

// Attack multiplier per driver update, out of 256. Values up to 108 step linearly; the fast end is a
// smooth curve that reaches zero (an instant attack) at 127.
int attack_rate(unsigned value) {
    value = std::min(value, 127u);
    if (value < 109) return 255 - static_cast<int>(value);
    const double x = (127 - value) / 18.0;
    return static_cast<int>(std::lround(146.0 * x * x * (3.0 - 2.0 * x)));
}

// The LFO's 128-point sine, scaled to +-127.
int lfo_sine(unsigned index) {
    return static_cast<int>(std::lround(127.0 * std::sin(index * 6.283185307179586 / 128.0)));
}

enum class Stage { off, attack, decay, sustain, release };
struct Voice {
    Stage stage = Stage::off;
    unsigned track = 0;
    unsigned key = 0;
    unsigned root = 60;
    unsigned type = 0;
    unsigned priority = 0;
    unsigned duty = 0;
    unsigned pan = 64;
    int velocity = silent_level;
    double phase = 0;
    double step = 0;
    double gain = 0;
    int level = envelope_floor;
    int attack = 0;
    int decay = 0;
    int sustain = 0;
    int release = 0;
    unsigned lfo_counter = 0;
    unsigned lfo_wait = 0;
    double lfo_semitones = 0;
    int lfo_pan = 0;
    std::uint64_t off_tick = unvisited;
    const detail::Sample* sample = nullptr;
    unsigned noise = 0x7fff;
    bool tied = false;

    void begin_release() {
        if (stage != Stage::off && stage != Stage::release) {
            stage = Stage::release;
            // A releasing voice is the first one a new note may take.
            priority = 1;
            tied = false;
        }
    }

    // One driver update. Levels move linearly in decibels, so fades are exponential in amplitude.
    void advance_envelope() {
        switch (stage) {
        case Stage::attack: {
            // Each update multiplies the attenuation until its whole centibel changes.
            const int previous = level >> 7;
            do {
                level = level * attack / 256;
            } while (level != 0 && (level >> 7) == previous);
            if (level == 0) stage = Stage::decay;
            break;
        }
        case Stage::decay:
            level = std::max(sustain, level - decay);
            if (level == sustain) stage = Stage::sustain;
            break;
        case Stage::release:
            level -= release;
            if (level <= envelope_floor) stage = Stage::off;
            break;
        case Stage::off:
        case Stage::sustain:
            break;
        }
    }
};

unsigned midi_value(unsigned value) {
    return std::min(value, 127u);
}

int signed_word(unsigned value) {
    return value < 0x8000 ? static_cast<int>(value) : static_cast<int>(value) - 0x10000;
}

int signed_byte(unsigned value) {
    return value < 128 ? static_cast<int>(value) : static_cast<int>(value) - 256;
}

std::int16_t pcm16(double value) {
    return static_cast<std::int16_t>(std::clamp(value * signal_scale, -32768.0, 32767.0));
}

}

struct SequencePlayer::Impl {
    Impl(detail::SequenceInputs source, unsigned rate)
        : input(std::move(source)), sample_rate(rate), tick_threshold(60u * rate),
          update_frames(rate * driver_update_seconds), visits(input.commands.size()) {
        ended.fill(unvisited);
        start_track(0, input.start);
    }

    detail::SequenceInputs input;
    unsigned sample_rate;
    unsigned tick_threshold;
    double update_frames;
    double update_phase = 0;
    VisitHistory visits;
    std::array<Track, track_count> tracks{};
    std::array<Voice, 16> voices{};
    PlaybackReport status;
    unsigned tempo = 120;
    int master_level = 0;
    unsigned tick_phase = 0;
    std::uint16_t track_mask = 0xffff;
    bool sequence_ended = false;
    std::array<bool, track_count> started{};
    std::array<std::uint64_t, track_count> generations{};
    std::array<std::uint64_t, track_count> ended{};
    std::array<std::int16_t, 32> variables{};
    std::array<bool, track_count> condition{};
    // Random commands use a fixed seed so every play and export of a sequence makes the same choices.
    std::uint32_t random_state = 0x2f6e2b1u;
    // A 0xa0/0xa1 prefix supplies the final parameter of the command it wraps.
    bool override_active = false;
    std::size_t override_pc = 0;
    std::size_t override_end = 0;
    unsigned override_value = 0;
    std::array<std::optional<ExportLoop>, track_count> repeats{};
    bool ambiguous_repeat = false;
    bool conditional_flow = false;
    std::optional<std::uint64_t> first_repeat_tick;
    std::vector<detail::SequenceEvent>* trace = nullptr;

    void start_track(unsigned id, std::size_t pc) noexcept {
        auto& track = tracks[id];
        if (started[id]) {
            ambiguous_repeat = true;
            ++generations[id];
            event(id, detail::EventKind::track_reset, 0);
        }
        started[id] = true;
        track = Track{};
        track.active = true;
        ended[id] = unvisited;
        track.pc = pc;
        track.ready = status.ticks;
        track.priority = input.priority + 64;
    }

    void event(unsigned track, detail::EventKind kind, unsigned value, unsigned velocity = 0,
               unsigned duration = 0) noexcept {
        if (!trace) return;
        if (trace->size() == trace_event_limit) {
            stop(PlaybackState::instruction_limit, track, tracks[track].pc);
            return;
        }
        trace->push_back({static_cast<std::uint32_t>(status.ticks), track, kind, value,
                          velocity, duration});
    }

    void stop(PlaybackState state, unsigned id, std::size_t address) noexcept {
        status.state = state;
        status.stop_offset = address;
        status.stop_track = id;
    }

    int random_between(int low, int high) noexcept {
        if (high < low) std::swap(low, high);
        random_state = random_state * 1664525u + 1013904223u;
        const auto span = static_cast<std::uint32_t>(high - low) + 1u;
        return low + static_cast<int>((random_state >> 8) % span);
    }

    bool read_value(Track& track, unsigned count, unsigned& value) noexcept {
        if (override_active && track.pc == override_pc) {
            track.pc = override_end;
            value = count >= 4 ? override_value : override_value & ((1u << (8 * count)) - 1);
            override_active = false;
            return true;
        }
        if (count > input.commands.size() - track.pc) return false;
        value = 0;
        for (unsigned shift = 0; count != 0; --count, shift += 8) {
            value |= static_cast<unsigned>(input.commands[track.pc++]) << shift;
        }
        return true;
    }

    bool read_vlq(Track& track, unsigned& value) noexcept {
        if (override_active && track.pc == override_pc) {
            track.pc = override_end;
            value = static_cast<int>(override_value) < 0 ? 0 : override_value & 0x0fffffff;
            override_active = false;
            return true;
        }
        value = 0;
        for (unsigned i = 0; i < 4; ++i) {
            unsigned byte = 0;
            if (!read_value(track, 1, byte)) return false;
            value = (value << 7) | (byte & 127);
            if (byte < 128) return true;
        }
        return false;
    }

    void tune(Voice& voice) noexcept {
        const auto& track = tracks[voice.track];
        const double semitones = static_cast<int>(voice.key) - static_cast<int>(voice.root)
            + track.bend * (track.bend_range / 128.0) + voice.lfo_semitones;
        // The driver pitches samples from their channel timer; the rate field is a rounded copy.
        const double base = !voice.sample ? 261.625565 * 8.0
            : voice.sample->timer ? 16756991.0 / voice.sample->timer : voice.sample->rate;
        // One source step cannot be faster than the DS sound timer clock.
        voice.step = std::min(base * std::exp2(semitones / 12.0), 16756991.0) / sample_rate;
    }

    void release_track(unsigned id) noexcept {
        for (auto& voice : voices) {
            if (voice.track == id) voice.begin_release();
        }
    }

    void refresh_pitch(unsigned id) noexcept {
        for (auto& voice : voices) {
            if (voice.stage != Stage::off && voice.track == id) tune(voice);
        }
    }
    Voice* choose_voice(unsigned type, unsigned priority) noexcept {
        // PCM prefers the unrestricted channels. Tone and noise use their hardware channel ranges.
        const unsigned first = type == 1 ? 0 : type == 2 ? 8 : 14;
        const unsigned end = type == 2 ? 14 : 16;
        Voice* victim = nullptr;
        for (unsigned i = first; i < end; ++i) {
            auto& candidate = voices[i];
            if (candidate.stage == Stage::off) return &candidate;
            if (!victim || candidate.priority < victim->priority
                || (candidate.priority == victim->priority && candidate.gain < victim->gain)) {
                victim = &candidate;
            }
        }
        return victim && victim->priority <= priority ? victim : nullptr;
    }

    void note_on(unsigned id, unsigned key, unsigned velocity, unsigned duration) noexcept {
        const auto& track = tracks[id];
        key = static_cast<unsigned>(std::clamp(static_cast<int>(key) + track.transpose, 0, 127));
        if (trace) {
            event(id, detail::EventKind::note, key, midi_value(velocity), duration);
            return;
        }
        if (track.tie) {
            for (auto& voice : voices) {
                if (voice.stage != Stage::off && voice.track == id && voice.tied) {
                    voice.key = key;
                    voice.velocity = squared_level(velocity);
                    voice.lfo_counter = 0;
                    voice.lfo_wait = 0;
                    voice.off_tick = duration != 0 ? status.ticks + duration : unvisited;
                    tune(voice);
                    return;
                }
            }
        }
        if (track.program >= input.programs.size()) {
            ++status.missing_notes;
            return;
        }
        const auto& zones = input.programs[track.program];
        const auto found = std::find_if(zones.begin(), zones.end(),
            [key](const detail::Zone& zone) { return key >= zone.low_key && key <= zone.high_key; });
        if (found == zones.end() || found->type < 1 || found->type > 3
            || (found->type == 1 && !found->sample)) {
            ++status.missing_notes;
            return;
        }
        auto* voice = choose_voice(found->type, track.priority);
        if (!voice) {
            ++status.rejected_notes;
            return;
        }

        *voice = Voice{};
        voice->stage = Stage::attack;
        voice->track = id;
        voice->key = key;
        // Tone and noise zones are pitched from their own root key like samples, with C4 as the base tone.
        voice->root = midi_value(found->root_key);
        voice->type = found->type;
        voice->priority = track.priority;
        voice->duty = found->wave_id & 7;
        voice->pan = midi_value(found->pan);
        voice->velocity = squared_level(velocity);
        voice->sample = found->sample ? &input.samples[*found->sample] : nullptr;
        voice->tied = track.tie;
        if (duration != 0) voice->off_tick = status.ticks + duration;

        auto envelope = found->envelope;
        for (std::size_t stage = 0; stage < envelope.size(); ++stage) {
            if (track.envelope[stage] != 255) envelope[stage] = track.envelope[stage];
        }
        voice->attack = attack_rate(envelope[0]);
        voice->decay = fall_rate(envelope[1]);
        voice->sustain = squared_level(envelope[2]) * 128;
        voice->release = fall_rate(envelope[3]);
        tune(*voice);
        // The driver starts the channel with its first update, so the note sounds from this frame.
        update_voice(*voice);
    }

    void repeat(unsigned id, std::size_t target, bool exportable) noexcept {
        if (conditional_flow) {
            // A state-dependent back edge may be finite, so it must neither end tracing nor define a loop.
            ambiguous_repeat = true;
            return;
        }
        const auto* previous = visits.find(id, target);
        if (!previous || previous->generation != generations[id] || previous->tick >= status.ticks) return;
        if (!first_repeat_tick) first_repeat_tick = status.ticks;
        if (!exportable) {
            ambiguous_repeat = true;
            return;
        }
        if (!repeats[id]) {
            repeats[id] = ExportLoop{previous->frame, status.frames, previous->tick, status.ticks, id};
        }
        if (id == 0 && !status.loop && previous->frame < status.frames) {
            status.loop = LoopObservation{previous->frame, status.frames};
        }
    }

    void resolve_export_loop() noexcept {
        status.export_loop.reset();
        if (!first_repeat_tick || ambiguous_repeat) return;
        const auto candidate = std::find_if(repeats.begin(), repeats.end(),
            [](const auto& region) { return region.has_value(); });
        if (candidate == repeats.end()) return;
        for (unsigned id = 0; id < track_count; ++id) {
            if (!started[id] || ended[id] <= (*candidate)->first_tick) continue;
            const auto& region = repeats[id];
            if (!region || region->first_tick != (*candidate)->first_tick
                || region->repeat_tick != (*candidate)->repeat_tick) return;
        }
        status.export_loop = **candidate;
    }

    bool control_flow(unsigned id, unsigned opcode, unsigned operand, std::size_t address) noexcept {
        auto& track = tracks[id];
        if (opcode == 0x94 || opcode == 0x95) {
            if (operand >= input.commands.size()) return false;
            if (opcode == 0x95) {
                if (track.depth == track.stack.size()) return false;
                track.stack[track.depth++] = {StackKind::call, track.pc, 0};
            } else if (operand <= address) {
                repeat(id, operand, track.depth == 0);
            }
            track.pc = operand;
            return true;
        }
        if (opcode == 0xd4) {
            if (track.depth == track.stack.size()) return false;
            track.stack[track.depth++] = {StackKind::loop, track.pc, operand};
            return true;
        }
        if (track.depth == 0) return false;
        auto& top = track.stack[track.depth - 1];
        if (opcode == 0xfd && top.kind == StackKind::call) {
            track.pc = top.address;
            --track.depth;
            return true;
        }
        if (opcode == 0xfc && top.kind == StackKind::loop) {
            if (top.remaining == 0) {
                if (top.address >= input.commands.size()) return false;
                repeat(id, top.address, track.depth == 1);
                track.pc = top.address;
            } else if (--top.remaining != 0) {
                track.pc = top.address;
            } else {
                --track.depth;
            }
            return true;
        }
        return false;
    }

    bool skip_bytes(Track& track, std::size_t count) noexcept {
        if (count > input.commands.size() - track.pc) return false;
        track.pc += count;
        return true;
    }

    // Bytes of a command before its final parameter, or -1 if a prefix cannot wrap it.
    static int bytes_before_last_parameter(unsigned opcode) noexcept {
        if (opcode < 0x80 || opcode == 0x93 || (opcode >= 0xb0 && opcode <= 0xbd)) return 1;
        if (opcode == 0x80 || opcode == 0x81 || opcode == 0x94 || opcode == 0x95 || opcode == 0xd4
            || opcode == 0xfe || (opcode >= 0xc0 && opcode <= 0xd7) || (opcode >= 0xe0 && opcode <= 0xe3)) {
            return 0;
        }
        return -1;
    }

    // Advances past a whole command whose opcode was already read. Returns false if it is truncated or unknown.
    bool skip_command(Track& track, unsigned opcode) noexcept {
        unsigned ignored = 0;
        if (opcode < 0x80) return skip_bytes(track, 1) && read_vlq(track, ignored);
        if (opcode == 0x80 || opcode == 0x81) return read_vlq(track, ignored);
        if (opcode == 0x93) return skip_bytes(track, 4);
        if (opcode == 0x94 || opcode == 0x95) return skip_bytes(track, 3);
        if (opcode == 0xd4 || (opcode >= 0xc0 && opcode <= 0xd7)) return skip_bytes(track, 1);
        if (opcode == 0xa0 || opcode == 0xa1) {
            unsigned wrapped = 0;
            const auto fixed = read_value(track, 1, wrapped) ? bytes_before_last_parameter(wrapped) : -1;
            return fixed >= 0 && skip_bytes(track, static_cast<std::size_t>(fixed) + (opcode == 0xa0 ? 4 : 1));
        }
        if (opcode == 0xfc || opcode == 0xfd || opcode == 0xff) return true;
        if (opcode == 0xfe || (opcode >= 0xe0 && opcode <= 0xe3)) return skip_bytes(track, 2);
        if (opcode >= 0xb0 && opcode <= 0xbd) return skip_bytes(track, 3);
        return false;
    }

    // Variable arithmetic, comparisons and seeded random.
    bool variable_command(unsigned id, unsigned opcode, std::size_t address) noexcept {
        auto& track = tracks[id];
        unsigned index = 0;
        unsigned raw = 0;
        if (!read_value(track, 1, index) || !read_value(track, 2, raw) || index >= variables.size()) {
            return false;
        }
        if (opcode == 0xb7) {
            ++status.unsupported[opcode];
            stop(PlaybackState::unsupported_opcode, id, address);
            return true;
        }
        const int value = raw < 0x8000 ? static_cast<int>(raw) : static_cast<int>(raw) - 0x10000;
        const int current = variables[index];
        if (opcode == 0xb6) {
            variables[index] = static_cast<std::int16_t>(value < 0 ? random_between(value, 0)
                                                                   : random_between(0, value));
            return true;
        }
        int result = current;
        switch (opcode) {
        case 0xb0: result = value; break;
        case 0xb1: result = current + value; break;
        case 0xb2: result = current - value; break;
        case 0xb3: result = current * value; break;
        case 0xb4: if (value != 0) result = current / value; break;
        case 0xb5:
            result = value >= 0 ? current * (1 << std::min(value, 15)) : current >> std::min(-value, 15);
            break;
        case 0xb8: condition[id] = current == value; return true;
        case 0xb9: condition[id] = current >= value; return true;
        case 0xba: condition[id] = current > value; return true;
        case 0xbb: condition[id] = current <= value; return true;
        case 0xbc: condition[id] = current < value; return true;
        case 0xbd: condition[id] = current != value; return true;
        default: break;
        }
        variables[index] = static_cast<std::int16_t>(static_cast<std::uint16_t>(result));
        return true;
    }

    bool execute(unsigned id, unsigned opcode, std::size_t address) noexcept {
        auto& track = tracks[id];
        unsigned value = 0;
        if (opcode < 0x80) {
            unsigned duration = 0;
            if (!read_value(track, 1, value) || !read_vlq(track, duration)) return false;
            if (duration == 0) ++status.zero_length_notes;
            note_on(id, opcode, value, duration);
            if (track.note_wait) track.ready = status.ticks + duration;
            return true;
        }
        switch (opcode) {
        case 0x80:
        case 0x81:
            if (!read_vlq(track, value)) return false;
            if (opcode == 0x80) track.ready = status.ticks + value;
            else {
                track.program = value;
                event(id, detail::EventKind::program, value);
            }
            return true;
        case 0x93: {
            unsigned target = 0;
            if (!read_value(track, 1, value) || !read_value(track, 3, target)
                || value == 0 || value >= tracks.size() || target >= input.commands.size()) return false;
            if ((track_mask & (1u << value)) != 0 && !tracks[value].active) {
                release_track(value);
                // Later tracks can run on this tick, earlier tracks on the next one.
                start_track(value, target);
            }
            return true;
        }
        case 0x94: case 0x95:
            return read_value(track, 3, value) && control_flow(id, opcode, value, address);
        case 0xd4:
            return read_value(track, 1, value) && control_flow(id, opcode, value, address);
        case 0xfc: case 0xfd:
            return control_flow(id, opcode, 0, address);
        case 0xfe:
            if (!read_value(track, 2, value)) return false;
            track_mask = static_cast<std::uint16_t>(value);
            return true;
        case 0xff:
            track.active = false;
            ended[id] = status.ticks;
            for (auto& voice : voices) {
                if (voice.track == id && voice.off_tick == unvisited) voice.begin_release();
            }
            return true;
        case 0xe1:
            if (!read_value(track, 2, value) || value == 0) return false;
            tempo = value;
            event(id, detail::EventKind::tempo, value);
            return true;
        default:
            break;
        }

        if (opcode == 0xa0 || opcode == 0xa1) {
            unsigned wrapped = 0;
            if (!read_value(track, 1, wrapped)) return false;
            const auto fixed = bytes_before_last_parameter(wrapped);
            const std::size_t tail = opcode == 0xa0 ? 4 : 1;
            if (fixed < 0 || static_cast<std::size_t>(fixed) + tail > input.commands.size() - track.pc) {
                return false;
            }
            override_pc = track.pc + static_cast<std::size_t>(fixed);
            override_end = override_pc + tail;
            const auto at = [&](std::size_t offset) {
                return static_cast<unsigned>(input.commands[override_pc + offset]);
            };
            if (opcode == 0xa1) {
                if (at(0) >= variables.size()) return false;
                override_value = static_cast<unsigned>(static_cast<int>(variables[at(0)]));
            } else {
                override_value = static_cast<unsigned>(random_between(
                    signed_word(at(0) | (at(1) << 8)), signed_word(at(2) | (at(3) << 8))));
            }
            // A randomized or variable jump cannot be reported as one fixed loop.
            if (wrapped == 0x94 || wrapped == 0x95 || wrapped == 0xd4) ambiguous_repeat = true;
            override_active = true;
            conditional_flow = true;
            const bool executed = execute(id, wrapped, address);
            conditional_flow = false;
            const bool consumed = !override_active;
            override_active = false;
            return executed && consumed;
        }
        if (opcode == 0xa2) {
            unsigned next = 0;
            if (!read_value(track, 1, next)) return false;
            if (next == 0xa2) {
                ++status.unsupported[next];
                stop(PlaybackState::unsupported_opcode, id, address);
                return true;
            }
            if (!condition[id]) return skip_command(track, next);
            // A state-dependent jump cannot be reported as one fixed loop.
            if (next == 0x94 || next == 0x95 || next == 0xd4 || next == 0xfc || next == 0xfd) {
                ambiguous_repeat = true;
            }
            conditional_flow = true;
            const bool executed = execute(id, next, address);
            conditional_flow = false;
            return executed;
        }
        if (opcode >= 0xb0 && opcode <= 0xbd) return variable_command(id, opcode, address);

        if (opcode >= 0xc0 && opcode <= 0xd7) {
            if (!read_value(track, 1, value)) return false;
            switch (opcode) {
            case 0xc0: track.pan = midi_value(value); event(id, detail::EventKind::pan, track.pan); break;
            case 0xc1: track.volume = midi_value(value); event(id, detail::EventKind::volume, track.volume); break;
            case 0xc2:
                master_level = squared_level(value);
                event(id, detail::EventKind::master_volume, midi_value(value));
                break;
            case 0xc3: track.transpose = signed_byte(value); break;
            case 0xc4:
                track.bend = signed_byte(value);
                refresh_pitch(id);
                event(id, detail::EventKind::bend, static_cast<unsigned>(track.bend + 128));
                break;
            case 0xc5:
                track.bend_range = midi_value(value);
                refresh_pitch(id);
                event(id, detail::EventKind::bend_range, track.bend_range);
                break;
            case 0xc6: track.priority = input.priority + value; break;
            case 0xc7: track.note_wait = value != 0; break;
            case 0xc8:
                release_track(id);
                track.tie = value != 0;
                break;
            case 0xca: track.mod_depth = midi_value(value); break;
            case 0xcb: track.mod_speed = value; break;
            case 0xcc: track.mod_type = value; break;
            case 0xcd: track.mod_range = value; break;
            case 0xd0: case 0xd1: case 0xd2: case 0xd3:
                track.envelope[opcode - 0xd0] = midi_value(value);
                break;
            case 0xd5:
                track.expression = midi_value(value);
                event(id, detail::EventKind::expression, track.expression);
                break;
            default: ++status.unsupported[opcode]; break;
            }
            // The trace has no LFO, so exports report modulation as unsupported.
            if (trace && opcode >= 0xca && opcode <= 0xcd) ++status.unsupported[opcode];
        } else if (opcode == 0xe0 || opcode == 0xe3) {
            if (!read_value(track, 2, value)) return false;
            if (opcode == 0xe0) track.mod_delay = value;
            else ++status.unsupported[opcode];
        } else {
            ++status.unsupported[opcode];
            stop(PlaybackState::unsupported_opcode, id, address);
        }
        return true;
    }

    void tick() noexcept {
        constexpr unsigned instruction_budget = 4096;
        // A tied voice waits for the commands at this tick, since a continuation re-pitches it.
        const auto release_due = [this](bool tied) {
            if (status.ticks == 0) return;
            for (auto& voice : voices) {
                if (voice.tied == tied && voice.off_tick <= status.ticks) voice.begin_release();
            }
        };
        release_due(false);
        if (sequence_ended) {
            release_due(true);
            return;
        }
        unsigned remaining = instruction_budget;
        for (unsigned id = 0; id < tracks.size(); ++id) {
            auto& track = tracks[id];
            while (track.active && track.ready <= status.ticks) {
                const auto address = track.pc;
                if (remaining == 0) {
                    stop(PlaybackState::instruction_limit, id, address);
                    return;
                }
                --remaining;
                unsigned opcode = 0;
                if (!read_value(track, 1, opcode)) {
                    stop(PlaybackState::malformed_sequence, id, address);
                    return;
                }
                if (!visits.remember(id, address, generations[id], status.frames, status.ticks)) {
                    ambiguous_repeat = true;
                }
                if (!execute(id, opcode, address)) {
                    stop(PlaybackState::malformed_sequence, id, address);
                    return;
                }
                if (status.state != PlaybackState::playing) return;
            }
        }
        sequence_ended = std::none_of(tracks.begin(), tracks.end(),
            [](const Track& track) { return track.active; });
        release_due(true);
        if (first_repeat_tick) resolve_export_loop();
    }

    // The LFO advances once per driver update after a delay of mod_delay updates; its period is
    // 512 / speed updates. Depth times range is in 1/256 of the pitch, volume or pan swing below.
    int update_lfo(Voice& voice, const Track& track) noexcept {
        if (track.mod_depth == 0) return 0;
        if (voice.lfo_wait < track.mod_delay) {
            ++voice.lfo_wait;
            return 0;
        }
        const int value = lfo_sine(voice.lfo_counter >> 8) * static_cast<int>(track.mod_range * track.mod_depth);
        voice.lfo_counter = (voice.lfo_counter + (track.mod_speed << 6)) % 0x8000;
        return value;
    }

    // Envelope and LFO, then the channel volume from the envelope, velocity and track, master and
    // sequence levels.
    void update_voice(Voice& voice) noexcept {
        voice.advance_envelope();
        if (voice.stage == Stage::off) return;
        const auto& track = tracks[voice.track];
        const int lfo = update_lfo(voice, track);
        // Pitch swings in 1/64 semitones (one semitone at full depth), volume up to 6 dB, pan in pan steps.
        const double semitones = track.mod_type == 0 ? (lfo >> 8) / 64.0 : 0.0;
        if (semitones != voice.lfo_semitones) {
            voice.lfo_semitones = semitones;
            tune(voice);
        }
        voice.lfo_pan = track.mod_type == 2 ? lfo >> 8 : 0;
        const int tremolo = track.mod_type == 1 ? (lfo * 60) >> 14 : 0;
        // Unclamped, so a zero level's mute outweighs any tremolo swing.
        const int channel = master_level + linear_level(input.volume) + squared_level(track.volume)
            + squared_level(track.expression);
        const int total = std::min((voice.level >> 7) + voice.velocity + channel + tremolo, 0);
        voice.gain = total <= silent_level ? 0.0 : std::pow(10.0, total / 200.0);
    }

    double oscillator(Voice& voice) noexcept {
        if (!voice.sample) {
            const auto index = static_cast<unsigned>(voice.phase);
            const double output = voice.type == 2
                ? (index < voice.duty + 1 && voice.duty != 7 ? 1.0 : -1.0)
                : (voice.noise & 1 ? -1.0 : 1.0);
            voice.phase += voice.step;
            if (voice.type == 3) {
                const auto advances = static_cast<unsigned>(voice.phase);
                for (unsigned i = 0; i < advances; ++i) {
                    voice.noise = (voice.noise >> 1) ^ ((voice.noise & 1) ? 0x6000u : 0u);
                }
                voice.phase -= advances;
            } else {
                voice.phase = std::fmod(voice.phase, 8.0);
            }
            return output;
        }

        const auto& sample = *voice.sample;
        const auto at = static_cast<std::size_t>(voice.phase);
        const auto next = at + 1 < sample.pcm.size() ? at + 1
            : sample.loop ? sample.loop_start : at;
        const double fraction = voice.phase - at;
        const double output = sample.pcm[at] * (1.0 - fraction) + sample.pcm[next] * fraction;
        voice.phase += voice.step;
        if (voice.phase >= sample.pcm.size()) {
            if (sample.loop) {
                voice.phase = sample.loop_start + std::fmod(voice.phase - sample.loop_start,
                    static_cast<double>(sample.pcm.size() - sample.loop_start));
            } else {
                voice.stage = Stage::off;
            }
        }
        return output / 32768.0;
    }

    bool render_frame(std::int16_t* out) noexcept {
        if (status.frames == 0) tick();
        while (tick_phase >= tick_threshold && status.state == PlaybackState::playing) {
            tick_phase -= tick_threshold;
            ++status.ticks;
            tick();
        }
        if (status.state != PlaybackState::playing) return false;

        update_phase += 1.0;
        const bool update = update_phase >= update_frames;
        if (update) update_phase -= update_frames;

        double left = 0;
        double right = 0;
        bool audible_voice = false;
        for (auto& voice : voices) {
            if (voice.stage == Stage::off) continue;
            if (update) update_voice(voice);
            if (voice.stage == Stage::off) continue;
            audible_voice = true;
            const auto& track = tracks[voice.track];
            const double pan = std::clamp(static_cast<int>(track.pan + voice.pan) - 64 + voice.lfo_pan, 0, 127)
                / 127.0;
            const double signal = oscillator(voice) * voice.gain;
            left += signal * (1.0 - pan);
            right += signal * pan;
        }
        if (sequence_ended && !audible_voice) {
            status.state = PlaybackState::finished;
            return false;
        }
        out[0] = pcm16(left);
        out[1] = pcm16(right);
        ++status.frames;
        tick_phase += tempo * 48;
        return true;
    }
};

SequencePlayer::SequencePlayer(const std::filesystem::path& archive, std::uint32_t index,
                               unsigned sample_rate, std::optional<std::uint32_t> effect) {
    if (sample_rate < 8000 || sample_rate > 192000) {
        throw std::invalid_argument("Sample rate must be between 8000 and 192000 Hz");
    }
    impl_ = std::make_unique<Impl>(detail::load_sequence(archive, index, effect), sample_rate);
}

SequencePlayer::~SequencePlayer() = default;
SequencePlayer::SequencePlayer(SequencePlayer&&) noexcept = default;
SequencePlayer& SequencePlayer::operator=(SequencePlayer&&) noexcept = default;

std::size_t SequencePlayer::read_frames(std::int16_t* output, std::size_t frames) noexcept {
    std::size_t written = 0;
    while (written < frames && impl_->status.state == PlaybackState::playing
           && impl_->render_frame(output + written * 2)) {
        ++written;
    }
    return written;
}

const PlaybackReport& SequencePlayer::report() const noexcept {
    return impl_->status;
}

detail::SequenceTrace detail::trace_sequence(const std::filesystem::path& archive, std::uint32_t index,
                                             std::optional<std::uint32_t> effect, std::uint32_t max_ticks) {
    SequencePlayer::Impl player(load_sequence(archive, index, effect, false), 32768);
    SequenceTrace result{{}, std::move(player.input.percussion_programs), {}, player.input.volume,
                         false, false};
    result.events.reserve(trace_event_limit);
    player.trace = &result.events;
    while (true) {
        player.tick();
        if (player.status.state != PlaybackState::playing) break;
        if (player.first_repeat_tick) {
            result.repeated = true;
            break;
        }
        if (player.sequence_ended) {
            player.status.state = PlaybackState::finished;
            break;
        }
        std::uint64_t next_tick = unvisited;
        for (const auto& track : player.tracks) {
            if (track.active) next_tick = std::min(next_tick, track.ready);
        }
        next_tick = std::max(next_tick, player.status.ticks + 1);
        if (next_tick > max_ticks) {
            player.status.ticks = max_ticks;
            result.limited = true;
            break;
        }
        player.status.ticks = next_tick;
    }
    result.report = player.status;
    return result;
}

const char* playback_state_name(PlaybackState state) {
    switch (state) {
    case PlaybackState::playing: return "playing";
    case PlaybackState::finished: return "finished";
    case PlaybackState::malformed_sequence: return "malformed_sequence";
    case PlaybackState::unsupported_opcode: return "unsupported_opcode";
    case PlaybackState::instruction_limit: return "instruction_limit";
    }
    return "unknown";
}

}
