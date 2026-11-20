#pragma once

#include "sdat_catalog.h"

#include <array>

namespace ds_studio::detail {

struct Sample {
    std::vector<std::int16_t> pcm;
    std::size_t loop_start = 0;
    std::uint16_t rate = 0;
    // The channel timer the driver programs; the true rate is 16756991 / timer Hz.
    std::uint16_t timer = 0;
    bool loop = false;
};

struct Zone {
    unsigned low_key;
    unsigned high_key;
    unsigned type;
    unsigned wave_id;
    unsigned wave_slot;
    unsigned root_key;
    std::array<unsigned, 4> envelope;
    unsigned pan;
    std::optional<std::size_t> sample;
};

struct SequenceInputs {
    std::vector<std::uint8_t> commands;
    std::vector<std::vector<Zone>> programs;
    std::vector<Sample> samples;
    std::vector<bool> percussion_programs;
    std::size_t start = 0;
    unsigned volume = 127;
    unsigned priority = 64;
};

SequenceInputs load_sequence(const std::filesystem::path& path, std::uint32_t index,
                             std::optional<std::uint32_t> effect, bool decode_samples = true);
SequenceInputs load_bank(const std::filesystem::path& path, std::uint32_t index);
double envelope_seconds(unsigned value, double slow_seconds);

}
