#include "stream_decoder.h"

#include <algorithm>
#include <array>
#include <string_view>

namespace ds_studio {
namespace {

[[noreturn]] void malformed(const char* message) {
    throw CatalogError(CatalogErrorCode::invalid_payload, message);
}

struct View {
    const std::uint8_t* bytes;
    std::size_t size;

    unsigned u8(std::size_t at) const { return bytes[at]; }
    std::uint32_t u16(std::size_t at) const { return u8(at) | (u8(at + 1) << 8); }
    std::uint32_t u32(std::size_t at) const { return u16(at) | (u16(at + 2) << 16); }
    bool tag(std::size_t at, std::string_view text) const {
        return at + 4 <= size && std::equal(text.begin(), text.end(), bytes + at);
    }
};

}

namespace detail {

void ima_decode(const std::uint8_t* data, std::size_t size, std::vector<std::int16_t>& output) {
    constexpr std::array<int, 89> steps{
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31,
        34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
        157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544,
        598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878,
        2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
        6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289,
        16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
    };
    constexpr std::array<int, 8> adjustments{-1, -1, -1, -1, 2, 4, 6, 8};

    if (size < 4 || (data[2] & 0x7f) > 88) {
        throw CatalogError(CatalogErrorCode::invalid_payload, "Invalid ADPCM state");
    }
    int predictor = static_cast<std::int16_t>(data[0] | (data[1] << 8));
    int index = data[2] & 0x7f;
    for (std::size_t i = 4; i < size; ++i) {
        for (const unsigned shift : {0u, 4u}) {
            const auto nibble = (data[i] >> shift) & 15;
            const auto step = steps[static_cast<std::size_t>(index)];
            int delta = step >> 3;
            for (unsigned bit = 0; bit < 3; ++bit) {
                if (nibble & (1u << bit)) delta += step >> (2 - bit);
            }
            predictor = std::clamp(predictor + (nibble & 8 ? -delta : delta), -32768, 32767);
            index = std::clamp(index + adjustments[static_cast<std::size_t>(nibble & 7)], 0, 88);
            output.push_back(static_cast<std::int16_t>(predictor));
        }
    }
}

}

StreamAudio decode_stream(const std::filesystem::path& archive, std::uint32_t index) {
    return decode_stream(open_sdat(archive), index);
}

StreamAudio decode_stream(const OpenSdat& archive, std::uint32_t index) {
    const auto found = std::find_if(archive.catalog.assets.begin(), archive.catalog.assets.end(),
        [=](const Asset& asset) { return asset.kind == AssetKind::stream && asset.index == index; });
    if (found == archive.catalog.assets.end()) {
        throw std::invalid_argument("No STRM with the requested INFO index");
    }
    const View file{archive.bytes.data() + found->file.offset, found->file.length};
    // Header (16), HEAD block (8 + 0x50), DATA block header (8).
    if (file.size < 16 + 0x58 + 8 || !file.tag(0, "STRM") || file.u16(4) != 0xfeff
        || !file.tag(16, "HEAD")) {
        malformed("Invalid STRM header");
    }
    const std::size_t head = 24;
    const auto wave_type = file.u8(head);
    const bool loops = file.u8(head + 1) != 0;
    const auto channels = file.u16(head + 2);
    const auto rate = file.u16(head + 4);
    const auto loop_start = file.u32(head + 8);
    const auto samples = file.u32(head + 12);
    const auto block_count = file.u32(head + 20);
    const auto block_bytes = file.u32(head + 24);
    const auto block_samples = file.u32(head + 28);
    const auto last_bytes = file.u32(head + 32);
    const auto last_samples = file.u32(head + 36);
    if (wave_type > 2) malformed("Unsupported STRM encoding");
    if (channels < 1 || channels > 2) malformed("Unsupported STRM channel count");
    if (rate == 0 || block_count == 0 || block_bytes == 0) malformed("Invalid STRM header values");

    const auto data_block = 16 + std::max<std::size_t>(file.u32(20), 8);
    if (!file.tag(data_block, "DATA")) malformed("STRM has no DATA block");
    const auto data_start = data_block + 8;
    // Blocks hold one run of samples per channel, one channel after the other.
    const std::uint64_t needed = static_cast<std::uint64_t>(block_count - 1) * block_bytes * channels
        + static_cast<std::uint64_t>(last_bytes) * channels;
    if (data_start > file.size || needed > file.size - data_start) malformed("STRM blocks exceed file");

    StreamAudio result;
    result.channels = channels;
    result.rate = rate;
    result.loop = loops;
    result.loop_start = loop_start;
    std::vector<std::vector<std::int16_t>> lanes(channels);
    std::vector<std::int16_t> block;
    std::size_t position = data_start;
    for (std::uint32_t b = 0; b < block_count; ++b) {
        const bool last = b + 1 == block_count;
        const auto bytes = last ? last_bytes : block_bytes;
        const auto wanted = last ? last_samples : block_samples;
        for (unsigned c = 0; c < channels; ++c, position += bytes) {
            block.clear();
            const auto* in = file.bytes + position;
            if (wave_type == 0) {
                for (std::uint32_t i = 0; i < bytes; ++i) {
                    block.push_back(static_cast<std::int16_t>(static_cast<std::int8_t>(in[i]) * 256));
                }
            } else if (wave_type == 1) {
                for (std::uint32_t i = 0; i + 1 < bytes; i += 2) {
                    block.push_back(static_cast<std::int16_t>(in[i] | (in[i + 1] << 8)));
                }
            } else {
                detail::ima_decode(in, bytes, block);
            }
            if (wanted && wanted < block.size()) block.resize(wanted);
            lanes[c].insert(lanes[c].end(), block.begin(), block.end());
        }
    }
    auto frames = lanes[0].size();
    for (const auto& lane : lanes) frames = std::min(frames, lane.size());
    if (samples && samples < frames) frames = samples;
    if (frames == 0) malformed("STRM has no samples");
    if (result.loop && result.loop_start >= frames) result.loop = false;
    result.pcm.resize(frames * channels);
    for (std::size_t i = 0; i < frames; ++i) {
        for (unsigned c = 0; c < channels; ++c) result.pcm[i * channels + c] = lanes[c][i];
    }
    return result;
}

}
