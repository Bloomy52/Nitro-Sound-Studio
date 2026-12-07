#include "export_sf2.h"
#include "audio_output.h"
#include "driver_curves.h"
#include "sequence_inputs.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace ds_studio {
namespace {

using Bytes = std::vector<std::uint8_t>;
using namespace detail::driver;

void text(Bytes& bytes, std::string_view value) {
    bytes.insert(bytes.end(), value.begin(), value.end());
}

void word(Bytes& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value));
    bytes.push_back(static_cast<std::uint8_t>(value >> 8));
}

void dword(Bytes& bytes, std::uint32_t value) {
    word(bytes, static_cast<std::uint16_t>(value));
    word(bytes, static_cast<std::uint16_t>(value >> 16));
}

std::uint32_t riff_size(std::uint64_t value) {
    if (value > std::numeric_limits<std::uint32_t>::max()) {
        throw std::runtime_error("SoundFont exceeds RIFF size limits");
    }
    return static_cast<std::uint32_t>(value);
}

std::uint16_t index16(std::size_t index) {
    if (index > std::numeric_limits<std::uint16_t>::max()) {
        throw std::runtime_error("SoundFont exceeds the 16-bit table index limit");
    }
    return static_cast<std::uint16_t>(index);
}

void name(Bytes& bytes, std::string_view value) {
    value = value.substr(0, 19);
    text(bytes, value);
    bytes.insert(bytes.end(), 20 - value.size(), 0);
}

void chunk(Bytes& list, std::string_view id, const Bytes& data) {
    text(list, id);
    dword(list, riff_size(data.size()));
    list.insert(list.end(), data.begin(), data.end());
    if (data.size() & 1) list.push_back(0);
}

void info_string(Bytes& info, std::string_view id, std::string_view value) {
    Bytes string;
    text(string, value);
    string.push_back(0);
    if (string.size() & 1) string.push_back(0);
    chunk(info, id, string);
}

struct SamplePool {
    Bytes pcm;
    Bytes headers;

    std::uint16_t append(const detail::Sample& sample, std::string_view title) {
        const auto id = index16(headers.size() / 46);
        const auto start = riff_size(pcm.size() / 2);
        const auto put = [&](std::int16_t point) {
            if (pcm.size() > std::numeric_limits<std::uint32_t>::max() - 2u) {
                throw std::runtime_error("SoundFont sample pool exceeds RIFF size limits");
            }
            word(pcm, static_cast<std::uint16_t>(point));
        };
        std::uint32_t loop_start = start + 8;
        std::uint32_t loop_end = start + 40;
        if (sample.loop) {
            const auto first = sample.pcm.begin() + sample.loop_start;
            const auto append_cycle = [&] { std::for_each(first, sample.pcm.end(), put); };
            std::for_each(sample.pcm.begin(), first, put);
            while (pcm.size() / 2 - start < 8) append_cycle();
            loop_start = riff_size(pcm.size() / 2);
            do {
                append_cycle();
            } while (pcm.size() / 2 - loop_start < 32);
            loop_end = riff_size(pcm.size() / 2);
            for (std::size_t i = 0; i < 8; ++i) {
                put(sample.pcm[sample.loop_start + i % (sample.pcm.size() - sample.loop_start)]);
            }
        } else {
            std::for_each(sample.pcm.begin(), sample.pcm.end(), put);
            while (pcm.size() / 2 - start < 48) put(0);
        }
        const auto end = riff_size(pcm.size() / 2);
        for (unsigned i = 0; i < 46; ++i) put(0);

        name(headers, title);
        dword(headers, start);
        dword(headers, end);
        dword(headers, loop_start);
        dword(headers, loop_end);
        // The channel timer is the true rate; the rate field is rounded and can be 4 cents off.
        dword(headers, sample.timer ? static_cast<std::uint32_t>(std::lround(16756991.0 / sample.timer))
                                    : sample.rate);
        headers.push_back(60);
        headers.push_back(0);
        word(headers, 0);
        word(headers, 1); // Mono sample.
        return id;
    }
};

struct ZoneTable {
    Bytes bags;
    Bytes generators;
    Bytes modulators;

    void bag() {
        word(bags, index16(generators.size() / 4));
        word(bags, index16(modulators.size() / 10));
    }

    void modulator(std::uint16_t source, std::uint16_t destination, int amount) {
        word(modulators, source);
        word(modulators, destination);
        word(modulators, static_cast<std::uint16_t>(amount));
        word(modulators, 0); // No amount source.
        word(modulators, 0); // Linear transform.
    }

    void generator(std::uint16_t opcode, int value) {
        word(generators, opcode);
        word(generators, static_cast<std::uint16_t>(value));
    }

    std::uint16_t bag_count() const {
        return index16(bags.size() / 4);
    }

    void finish() {
        bag();
        generator(0, 0);
        modulators.insert(modulators.end(), 10, 0);
    }
};

int timecents(double seconds) {
    return seconds <= 0.0 ? -12000
        : std::max(-12000, static_cast<int>(std::lround(1200 * std::log2(seconds))));
}

// Time for the driver's attack to reach full level. Its first update runs as the note starts.
int attack_timecents(unsigned value) {
    const int rate = attack_rate(value);
    unsigned updates = 0;
    for (int level = envelope_floor; level != 0; ++updates) level = attack_step(level, rate);
    return timecents((updates - 1) * driver_update_seconds);
}

// SoundFont players (FluidSynth, spessasynth) time decay and release over a 96 dB fade, linear in dB as
// on the driver, so the time for 960 cB keeps the driver's fade speed.
constexpr int fade_range = 960;

int fall_timecents(unsigned value) {
    return timecents(fade_range * 128.0 / fall_rate(value) * driver_update_seconds);
}

// The driver's sustain level as attenuation; a zero sustain fades out completely.
int sustain_attenuation(unsigned value) {
    return std::min(-squared_level(value), fade_range);
}

void instrument_zone(ZoneTable& table, const detail::Zone& zone, unsigned sample, bool loop) {
    enum Generator {
        pan = 17, vibrato_frequency = 24, attack = 34, decay = 36, sustain = 37, release = 38,
        key_range = 43, sample_id = 53, sample_modes = 54, root_key = 58
    };
    table.bag();
    // The modulation wheel replaces the default 50 cent vibrato with the driver's semitone at 127.
    constexpr std::uint16_t modulation_wheel = 0x0081;
    constexpr std::uint16_t vibrato_to_pitch = 6;
    table.modulator(modulation_wheel, vibrato_to_pitch, 100);
    table.generator(key_range, static_cast<int>(zone.low_key | (zone.high_key << 8)));
    // The driver's default LFO speed of 16: one cycle per 32 updates, 6 Hz.
    table.generator(vibrato_frequency, static_cast<int>(std::lround(
        1200 * std::log2(1.0 / (32 * driver_update_seconds) / 8.176))));
    table.generator(pan, (static_cast<int>(std::min(127u, zone.pan)) - 64) * 500 / 64);
    table.generator(attack, attack_timecents(zone.envelope[0]));
    table.generator(decay, fall_timecents(zone.envelope[1]));
    table.generator(sustain, sustain_attenuation(zone.envelope[2]));
    table.generator(release, fall_timecents(zone.envelope[3]));
    table.generator(sample_modes, loop ? 1 : 0);
    // Tone and noise samples play C4 at their root key, as in playback.
    table.generator(root_key, std::min(127u, zone.root_key));
    table.generator(sample_id, static_cast<int>(sample)); // Required final generator in this zone.
}

detail::Sample psg_sample(unsigned type, unsigned duty) {
    detail::Sample sample;
    sample.rate = 2093;
    sample.loop = true;
    if (type == 2) {
        for (unsigned i = 0; i < 8; ++i) {
            sample.pcm.push_back(i < duty + 1 && duty != 7 ? 8192 : -8192);
        }
    } else {
        unsigned noise = 0x7fff;
        do {
            const bool bit = (noise & 1) != 0;
            sample.pcm.push_back(bit ? -8192 : 8192);
            noise = (noise >> 1) ^ (bit ? 0x6000u : 0u);
        } while (noise != 0x7fff);
    }
    return sample;
}

void preset_header(Bytes& headers, std::string_view title, unsigned program, unsigned bank,
                   std::uint16_t first_bag) {
    name(headers, title);
    word(headers, static_cast<std::uint16_t>(program));
    word(headers, static_cast<std::uint16_t>(bank));
    word(headers, first_bag);
    headers.insert(headers.end(), 12, 0);
}

struct Preset {
    unsigned program;
    unsigned bank;
    std::uint16_t instrument;
    std::string name;
};

void write_list(detail::OutputFile& output, const Bytes& data) {
    Bytes header;
    text(header, "LIST");
    dword(header, riff_size(data.size()));
    output.write(header.data(), header.size());
    output.write(data.data(), data.size());
}

}

SoundFontReport export_sf2(const std::filesystem::path& archive, std::uint32_t bank,
                           const std::filesystem::path& destination) {
    const auto input = detail::load_bank(archive, bank);
    SoundFontReport report;
    SamplePool samples;
    std::map<std::pair<unsigned, std::size_t>, std::uint16_t> sample_ids;
    Bytes instruments;
    ZoneTable instrument_zones;
    std::vector<Preset> presets;
    for (std::size_t program = 0; program < input.programs.size(); ++program) {
        const auto first_bag = instrument_zones.bag_count();
        for (const auto& zone : input.programs[program]) {
            if ((zone.type == 1 && !zone.sample) || zone.type == 0 || zone.type > 3) {
                ++report.skipped_zones;
                continue;
            }
            if (program >= 128u * 128u) {
                throw std::runtime_error("SBNK program exceeds the SoundFont bank mapping");
            }
            const auto source_id = zone.type == 1 ? *zone.sample : zone.type == 2 ? zone.wave_id & 7u : 0u;
            const auto key = std::make_pair(zone.type, source_id);
            auto found = sample_ids.find(key);
            if (found == sample_ids.end()) {
                const auto id = zone.type == 1
                    ? samples.append(input.samples[source_id], "SWAV " + std::to_string(source_id))
                    : samples.append(psg_sample(zone.type, static_cast<unsigned>(source_id)),
                                     zone.type == 2 ? "PSG " + std::to_string(source_id) : "Noise");
                found = sample_ids.emplace(key, id).first;
            }
            instrument_zone(instrument_zones, zone, found->second,
                            zone.type == 1 ? input.samples[source_id].loop : true);
            ++report.zones;
            if (zone.type != 1) ++report.approximated_psg_zones;
        }
        if (instrument_zones.bag_count() == first_bag) continue;
        const auto title = "Program " + std::to_string(program);
        const auto instrument = index16(instruments.size() / 22);
        name(instruments, title);
        word(instruments, first_bag);
        presets.push_back({static_cast<unsigned>(program % 128), static_cast<unsigned>(program / 128),
                           instrument, title});
        if (program < 128 && input.percussion_programs[program]) {
            presets.push_back({static_cast<unsigned>(program), 128, instrument, title});
        }
    }
    if (presets.empty()) throw std::runtime_error("SBNK has no exportable instrument zones");

    std::sort(presets.begin(), presets.end(), [](const auto& a, const auto& b) {
        return a.bank != b.bank ? a.bank < b.bank : a.program < b.program;
    });
    ZoneTable preset_zones;
    Bytes preset_headers;
    for (const auto& preset : presets) {
        preset_header(preset_headers, preset.name, preset.program, preset.bank, preset_zones.bag_count());
        preset_zones.bag();
        preset_zones.generator(41, preset.instrument);
    }
    preset_header(preset_headers, "EOP", 0, 0, preset_zones.bag_count());
    preset_zones.finish();
    name(instruments, "EOI");
    word(instruments, instrument_zones.bag_count());
    instrument_zones.finish();

    name(samples.headers, "EOS");
    samples.headers.insert(samples.headers.end(), 26, 0);

    Bytes info;
    text(info, "INFO");
    chunk(info, "ifil", {2, 0, 1, 0});
    info_string(info, "isng", "EMU8000");
    info_string(info, "INAM", "Nitro Sound Studio bank " + std::to_string(bank));

    Bytes pdta;
    text(pdta, "pdta");
    const Bytes terminal_modulator(10, 0);
    chunk(pdta, "phdr", preset_headers);
    chunk(pdta, "pbag", preset_zones.bags);
    chunk(pdta, "pmod", terminal_modulator);
    chunk(pdta, "pgen", preset_zones.generators);
    chunk(pdta, "inst", instruments);
    chunk(pdta, "ibag", instrument_zones.bags);
    chunk(pdta, "imod", instrument_zones.modulators);
    chunk(pdta, "igen", instrument_zones.generators);
    chunk(pdta, "shdr", samples.headers);

    const auto pcm_size = riff_size(samples.pcm.size());
    const auto wave_list_size = riff_size(12ull + pcm_size);
    const auto riff = riff_size(28ull + info.size() + wave_list_size + pdta.size());
    detail::OutputFile output(destination);
    Bytes header;
    text(header, "RIFF");
    dword(header, riff);
    text(header, "sfbk");
    output.write(header.data(), header.size());
    write_list(output, info);
    header.clear();
    text(header, "LIST");
    dword(header, wave_list_size);
    text(header, "sdtasmpl");
    dword(header, pcm_size);
    output.write(header.data(), header.size());
    output.write(samples.pcm.data(), samples.pcm.size());
    write_list(output, pdta);
    output.commit();

    report.presets = presets.size();
    report.samples = sample_ids.size();
    return report;
}

}
