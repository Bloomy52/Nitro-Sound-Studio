#pragma once

#include "sdat_catalog.h"

namespace ds_studio {

// A decoded STRM: 16-bit PCM with the channels interleaved.
struct StreamAudio {
    unsigned channels = 0;
    unsigned rate = 0;
    bool loop = false;
    std::uint32_t loop_start = 0;  // in frames
    std::vector<std::int16_t> pcm;

    std::size_t frames() const { return channels ? pcm.size() / channels : 0; }
};

// index is the STRM INFO index. Throws CatalogError for a missing or malformed stream.
StreamAudio decode_stream(const std::filesystem::path& archive, std::uint32_t index);
StreamAudio decode_stream(const OpenSdat& archive, std::uint32_t index);

namespace detail {

// Nitro IMA ADPCM: a 4-byte predictor and step index, then two nibbles per byte (low first).
// Throws CatalogError when the state is invalid. Appends to output.
void ima_decode(const std::uint8_t* data, std::size_t size, std::vector<std::int16_t>& output);

}

}
