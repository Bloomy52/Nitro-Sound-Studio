#pragma once

#include "sequence_player.h"

#include <vector>

namespace ds_studio {

struct RollNote {
    double start;  // seconds
    double end;
    unsigned key;
    unsigned part;  // the sequence track, 0-15
    unsigned velocity;
    bool drum;
};

struct PianoRoll {
    std::vector<RollNote> notes;  // ordered by start
    double seconds = 0;           // one pass: up to the first repeat, the last note or the tick limit
    double loop_start = -1;       // -1 without a shared loop
    double loop_end = -1;
    unsigned parts = 0;           // bit k: track k plays notes
    unsigned key_low = 0;
    unsigned key_high = 0;        // the pitched notes only: percussion keys are drum numbers, not pitches
    unsigned all_key_low = 0;     // every note, percussion included
    unsigned all_key_high = 0;
    PlaybackState state = PlaybackState::finished;
    bool limited = false;         // stopped at the tick limit
};

// A score view of one sequence (or one SSAR effect when effect is set), traced by the same interpreter that plays it.
// Tempo changes are applied; the roll covers one pass. Throws like SequencePlayer for unusable input.
PianoRoll build_piano_roll(const std::filesystem::path& archive, std::uint32_t index,
                           std::optional<std::uint32_t> effect, std::uint32_t max_ticks = 46080);

}
