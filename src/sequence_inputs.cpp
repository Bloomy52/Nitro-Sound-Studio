#include "sequence_inputs.h"

#include <algorithm>
#include <map>
#include <string_view>
#include <utility>

namespace ds_studio::detail {
namespace {

struct Payload {
    const std::uint8_t* bytes;
    std::size_t size;

    bool contains(std::size_t offset, std::size_t count) const {
        return offset <= size && count <= size - offset;
    }
    unsigned byte(std::size_t offset) const { return bytes[offset]; }
    std::uint32_t le16(std::size_t offset) const {
        return byte(offset) | (byte(offset + 1) << 8);
    }
    std::uint32_t le32(std::size_t offset) const {
        return le16(offset) | (le16(offset + 2) << 16);
    }
};

Payload payload(const OpenSdat& archive, FileRange range) {
    return {archive.bytes.data() + range.offset, range.length};
}

[[noreturn]] void malformed(const char* message) {
    throw CatalogError(CatalogErrorCode::invalid_payload, message);
}

Payload nitro_payload(const OpenSdat& archive, const Asset& asset, std::size_t minimum) {
    auto data = payload(archive, asset.file);
    const std::string_view magic = kind_name(asset.kind);
    if (data.size < minimum || !std::equal(magic.begin(), magic.end(), data.bytes)
        || data.le16(4) != 0xfeff || data.le16(6) != 0x100 || data.le16(12) != 16
        || data.le16(14) != 1 || !std::equal(data.bytes + 16, data.bytes + 20, "DATA")) {
        malformed("Invalid SSEQ or SBNK header");
    }
    const auto size = data.le32(8);
    if (size < minimum || size > data.size || data.le32(20) != size - 16) {
        malformed("Invalid SSEQ or SBNK DATA length");
    }
    data.size = size;
    return data;
}

const Asset* find_asset(const Catalog& catalog, AssetKind kind, std::uint32_t id) {
    const auto found = std::find_if(catalog.assets.begin(), catalog.assets.end(),
        [=](const Asset& asset) { return asset.kind == kind && asset.index == id; });
    return found == catalog.assets.end() ? nullptr : &*found;
}

int signed_word(unsigned word) {
    return word < 0x8000 ? static_cast<int>(word) : static_cast<int>(word) - 0x10000;
}

void decode_ima(Payload data, Sample& output) {
    // IMA/DVI step and index tables. Nitro stores a predictor and index before the nibbles.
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

    if (data.size < 4 || (data.le16(2) & 0x7f) > 88) {
        malformed("Invalid SWAV ADPCM state");
    }
    auto predictor = signed_word(data.le16(0));
    int index = static_cast<int>(data.le16(2) & 0x7f);
    for (std::size_t i = 4; i < data.size; ++i) {
        for (const unsigned shift : {0, 4}) {
            const auto nibble = (data.byte(i) >> shift) & 15;
            const auto step = steps[index];
            int delta = step >> 3;
            for (unsigned bit = 0; bit < 3; ++bit) {
                if (nibble & (1u << bit)) {
                    delta += step >> (2 - bit);
                }
            }
            predictor = std::clamp(predictor + (nibble & 8 ? -delta : delta), -32768, 32767);
            index = std::clamp(index + adjustments[nibble & 7], 0, 88);
            output.pcm.push_back(static_cast<std::int16_t>(predictor));
        }
    }
}

Sample decode_wave(const OpenSdat& archive, const Wave& wave) {
    const auto whole = payload(archive, wave.record);
    const auto words = static_cast<std::size_t>(wave.loop_start_words) + wave.non_loop_length_words;
    const Payload data{whole.bytes + 12, words * 4};
    Sample result;
    result.rate = wave.sample_rate;
    result.loop = wave.loop;
    if (wave.encoding == 0) {
        result.loop_start = static_cast<std::size_t>(wave.loop_start_words) * 4;
        for (std::size_t i = 0; i < data.size; ++i) {
            const auto value = static_cast<int>(data.byte(i));
            result.pcm.push_back(static_cast<std::int16_t>((value < 128 ? value : value - 256) * 256));
        }
    } else if (wave.encoding == 1) {
        result.loop_start = static_cast<std::size_t>(wave.loop_start_words) * 2;
        for (std::size_t i = 0; i < data.size; i += 2) {
            result.pcm.push_back(static_cast<std::int16_t>(signed_word(data.le16(i))));
        }
    } else {
        result.loop_start = wave.loop_start_words ? (wave.loop_start_words - 1u) * 8u : 0u;
        decode_ima(data, result);
    }
    if (result.loop && result.loop_start >= result.pcm.size()) {
        malformed("SWAV loop begins outside decoded data");
    }
    return result;
}

void add_zone(std::vector<Zone>& target, Payload bank, std::size_t at, unsigned type,
              unsigned low, unsigned high) {
    if (!bank.contains(at, 10)) {
        malformed("Truncated SBNK note definition");
    }
    target.push_back({low, high, type, bank.le16(at), bank.le16(at + 2), bank.byte(at + 4),
        {bank.byte(at + 5), bank.byte(at + 6), bank.byte(at + 7), bank.byte(at + 8)},
        bank.byte(at + 9), {}});
}

void read_program(std::vector<Zone>& zones, Payload bank, unsigned type, std::size_t at) {
    if (type == 16) {
        if (!bank.contains(at, 2) || bank.byte(at) > bank.byte(at + 1) || bank.byte(at + 1) > 127) {
            malformed("Invalid SBNK drum range");
        }
        const auto first = bank.byte(at);
        const auto last = bank.byte(at + 1);
        at += 2;
        for (auto key = first; key <= last; ++key, at += 12) {
            if (!bank.contains(at, 12)) {
                malformed("Truncated SBNK drum note");
            }
            add_zone(zones, bank, at + 2, bank.le16(at), key, key);
        }
    } else if (type == 17) {
        if (!bank.contains(at, 8)) {
            malformed("Truncated SBNK split points");
        }
        unsigned low = 0;
        for (unsigned i = 0; i < 8 && bank.byte(at + i) != 0; ++i) {
            const auto high = bank.byte(at + i);
            const auto note = at + 8 + i * 12;
            if (high < low || high > 127 || !bank.contains(note, 12)) {
                malformed("Invalid SBNK split zone");
            }
            add_zone(zones, bank, note + 2, bank.le16(note), low, high);
            low = high + 1;
        }
    } else if (type <= 3) {
        add_zone(zones, bank, at, type, 0, 127);
    } else {
        zones.push_back({0, 127, type, 0, 0, 0, {}, 64, {}});
    }
}

void read_bank(SequenceInputs& result, const OpenSdat& archive, const Asset& asset, bool decode_samples) {
    const auto bank = nitro_payload(archive, asset, 60);
    const auto count = bank.le32(56);
    if (count > (bank.size - 60) / 4) {
        malformed("SBNK program table exceeds DATA");
    }
    result.programs.resize(count);
    result.percussion_programs.resize(count);
    std::array<const Asset*, 4> waves{};
    for (std::size_t slot = 0; slot < waves.size(); ++slot) {
        if (const auto id = asset.wave_archive_ids[slot]) {
            waves[slot] = find_asset(archive.catalog, AssetKind::wave_archive, *id);
        }
    }
    std::map<std::pair<std::uint32_t, unsigned>, std::size_t> decoded;
    for (std::size_t i = 0; i < count; ++i) {
        const auto pointer = 60 + 4 * i;
        const auto type = bank.byte(pointer);
        if (type == 0) {
            continue;
        }
        const auto at = bank.le16(pointer + 1);
        if (type == 1 || type == 2 || type == 3 || type == 16 || type == 17) {
            if (at < 60 + 4 * static_cast<std::size_t>(count)) {
                malformed("SBNK program overlaps program table");
            }
        }
        auto& zones = result.programs[i];
        read_program(zones, bank, type, at);
        result.percussion_programs[i] = type == 16;
        if (!decode_samples) continue;
        for (auto& zone : zones) {
            if (zone.type != 1 || zone.wave_slot >= waves.size()) {
                continue;
            }
            const auto* swar = waves[zone.wave_slot];
            if (!swar || zone.wave_id >= swar->waves.size()) {
                continue;
            }
            const auto& wave = swar->waves[zone.wave_id];
            if (wave.encoding > 2 || wave.sample_rate == 0) {
                continue;
            }
            const auto key = std::make_pair(swar->index, zone.wave_id);
            const auto existing = decoded.find(key);
            if (existing != decoded.end()) {
                zone.sample = existing->second;
                continue;
            }
            Sample sample;
            try {
                sample = decode_wave(archive, wave);
            } catch (const CatalogError&) {
                // An unusable wave only silences the notes that use it.
                continue;
            }
            if (!sample.pcm.empty()) {
                zone.sample = result.samples.size();
                decoded.emplace(key, *zone.sample);
                result.samples.push_back(std::move(sample));
            }
        }
    }
}

}

SequenceInputs load_sequence(const std::filesystem::path& path, std::uint32_t index,
                             std::optional<std::uint32_t> effect, bool decode_samples) {
    const auto archive = open_sdat(path);
    const auto kind = effect ? AssetKind::sequence_archive : AssetKind::sequence;
    const auto* asset = find_asset(archive.catalog, kind, index);
    if (!asset) {
        throw std::invalid_argument("No sequence or sequence archive with the requested INFO index");
    }

    SequenceInputs result;
    auto bank_id = asset->bank_id;
    if (effect) {
        if (*effect >= asset->sequences.size() || !asset->sequences[*effect].event_offset) {
            throw std::invalid_argument("No active effect with the requested SSAR entry index");
        }
        const auto& entry = asset->sequences[*effect];
        const auto data = payload(archive, *asset->event_data);
        result.commands.assign(data.bytes, data.bytes + data.size);
        result.start = *entry.event_offset;
        result.volume = entry.volume;
        result.priority = entry.channel_priority;
        bank_id = entry.bank_id;
    } else {
        const auto data = nitro_payload(archive, *asset, 28);
        const auto start = data.le32(24);
        if (start < 28 || start >= data.size) {
            malformed("SSEQ event offset outside DATA");
        }
        result.commands.assign(data.bytes + start, data.bytes + data.size);
        result.volume = asset->volume.value_or(127);
        result.priority = asset->channel_priority.value_or(64);
    }

    const auto* bank = bank_id ? find_asset(archive.catalog, AssetKind::bank, *bank_id) : nullptr;
    if (!bank) {
        throw std::invalid_argument("Sequence has no usable SBNK reference");
    }
    read_bank(result, archive, *bank, decode_samples);
    return result;
}

SequenceInputs load_bank(const std::filesystem::path& path, std::uint32_t index) {
    const auto archive = open_sdat(path);
    const auto* bank = find_asset(archive.catalog, AssetKind::bank, index);
    if (!bank) throw std::invalid_argument("No SBNK with the requested INFO index");
    SequenceInputs result;
    read_bank(result, archive, *bank, true);
    return result;
}

double envelope_seconds(unsigned value, double slow_seconds) {
    const double inverse = (127 - std::min(value, 127u)) / 127.0;
    return slow_seconds * inverse * inverse;
}

}
