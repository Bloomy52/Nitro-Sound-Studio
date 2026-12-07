#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>

namespace ds_studio {

namespace detail {
struct SequenceTrace;
SequenceTrace trace_sequence(const std::filesystem::path&, std::uint32_t,
                             std::optional<std::uint32_t>, std::uint32_t);
}

enum class PlaybackState {
    playing,
    finished,
    malformed_sequence,
    unsupported_opcode,
    instruction_limit
};

struct LoopObservation {
    std::uint64_t first_frame;
    std::uint64_t repeat_frame;
};

struct ExportLoop {
    std::uint64_t first_frame;
    std::uint64_t repeat_frame;
    std::uint64_t first_tick;
    std::uint64_t repeat_tick;
    unsigned track;
};

struct PlaybackReport {
    PlaybackState state = PlaybackState::playing;
    std::uint64_t frames = 0;
    std::uint64_t ticks = 0;
    std::size_t stop_offset = 0;
    unsigned stop_track = 0;
    std::array<std::uint64_t, 256> unsupported{};
    std::uint64_t missing_notes = 0;
    std::uint64_t rejected_notes = 0;
    std::uint64_t zero_length_notes = 0;
    std::optional<LoopObservation> loop;
    std::optional<ExportLoop> export_loop;
    bool loop_count_reached = false;  // Set by render_wav when every requested pass was written.
};

class SequencePlayer {
public:
    // With effect set, index is the SSAR INFO index and effect selects its local entry.
    SequencePlayer(const std::filesystem::path& archive, std::uint32_t index,
                   unsigned sample_rate, std::optional<std::uint32_t> effect = {});
    ~SequencePlayer();

    SequencePlayer(SequencePlayer&&) noexcept;
    SequencePlayer& operator=(SequencePlayer&&) noexcept;

    // Call from the owning audio worker. Output points to room for 2 * frames samples.
    // A short read means playback ended or encountered a terminal sequence error.
    std::size_t read_frames(std::int16_t* output, std::size_t frames) noexcept;
    const PlaybackReport& report() const noexcept;

private:
    friend detail::SequenceTrace detail::trace_sequence(const std::filesystem::path&, std::uint32_t,
                                                        std::optional<std::uint32_t>, std::uint32_t);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

const char* playback_state_name(PlaybackState state);

}
