#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>

namespace ds_studio {

struct SoundFontReport {
    std::size_t presets = 0;
    std::size_t zones = 0;
    std::size_t samples = 0;
    std::size_t skipped_zones = 0;
    std::size_t approximated_psg_zones = 0;
};

SoundFontReport export_sf2(const std::filesystem::path& archive, std::uint32_t bank,
                           const std::filesystem::path& destination);

}
