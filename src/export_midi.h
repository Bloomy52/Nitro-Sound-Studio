#pragma once

#include "sequence_player.h"

namespace ds_studio {

struct MidiExportReport {
    PlaybackReport playback;
    std::uint32_t ticks;
    bool loop_markers;
    bool ambiguous_loop;
    bool duration_limited;
    bool extra_port;
    bool tempo_clamped;
};

MidiExportReport export_midi(const std::filesystem::path& archive, std::uint32_t index,
                             std::optional<std::uint32_t> effect,
                             const std::filesystem::path& destination, std::uint32_t max_ticks,
                             bool duke_markers);

}
