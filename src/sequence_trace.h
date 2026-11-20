#pragma once

#include "sequence_player.h"

#include <vector>

namespace ds_studio::detail {

enum class EventKind { note, program, tempo, volume, pan, expression, master_volume, bend, bend_range,
                       modulation, track_reset };

struct SequenceEvent {
    std::uint32_t tick;
    unsigned track;
    EventKind kind;
    unsigned value;
    unsigned velocity;
    unsigned duration;
};

struct SequenceTrace {
    std::vector<SequenceEvent> events;
    std::vector<bool> percussion_programs;
    PlaybackReport report;
    unsigned initial_volume;
    bool repeated;
    bool limited;
};

}
