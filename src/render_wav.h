#pragma once

#include "sequence_player.h"

namespace ds_studio {

// Render the intro once and then loops complete passes; zero uses only the seconds cap.
PlaybackReport render_wav(const std::filesystem::path& archive, std::uint32_t index,
                          std::optional<std::uint32_t> effect,
                          const std::filesystem::path& destination, unsigned rate,
                          unsigned seconds, unsigned loops = 0);

// Decodes the STRM with that INFO index into a 16-bit WAV (a forward `smpl` loop when the stream loops).
void render_stream_wav(const std::filesystem::path& archive, std::uint32_t index,
                       const std::filesystem::path& destination);

}
