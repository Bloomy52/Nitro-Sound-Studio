#pragma once

#include "sequence_player.h"

namespace ds_studio {

PlaybackReport render_wav(const std::filesystem::path& archive, std::uint32_t index,
                          std::optional<std::uint32_t> effect,
                          const std::filesystem::path& destination, unsigned rate,
                          unsigned seconds);

}
