#include "render_wav.h"
#include "audio_output.h"
#include "stream_decoder.h"

#include <algorithm>
#include <array>
#include <limits>
#include <vector>
#include <stdexcept>

namespace ds_studio {
namespace {

using detail::OutputFile;

constexpr std::uint32_t sampler_chunk_size = 68;

template <std::size_t N>
void little_endian(std::array<std::uint8_t, N>& data, std::size_t position, std::uint32_t value,
                   unsigned size = 4) {
    for (unsigned i = 0; i < size; ++i) {
        data[position + i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
}

void write_header(OutputFile& output, unsigned rate, std::uint32_t pcm_bytes, bool has_loop,
                  unsigned channels = 2) {
    std::array<std::uint8_t, 44> header{};
    const auto tag = [&](std::size_t position, const char* literal) {
        std::copy_n(literal, 4, header.begin() + position);
    };
    tag(0, "RIFF");
    little_endian(header, 4, 36 + pcm_bytes + (has_loop ? sampler_chunk_size : 0));
    tag(8, "WAVE");
    tag(12, "fmt ");
    little_endian(header, 16, 16);
    little_endian(header, 20, 1, 2);
    little_endian(header, 22, channels, 2);
    little_endian(header, 24, rate);
    little_endian(header, 28, rate * 2 * channels);
    little_endian(header, 32, 2 * channels, 2);
    little_endian(header, 34, 16, 2);
    tag(36, "data");
    little_endian(header, 40, pcm_bytes);
    output.write(header.data(), header.size());
}

void write_loop(OutputFile& output, unsigned rate, std::uint64_t first, std::uint64_t repeat) {
    std::array<std::uint8_t, sampler_chunk_size> chunk{};
    std::copy_n("smpl", 4, chunk.begin());
    little_endian(chunk, 4, sampler_chunk_size - 8);
    little_endian(chunk, 16, (1000000000u + rate / 2) / rate);
    little_endian(chunk, 20, 60);
    little_endian(chunk, 36, 1); // One forward loop, unlimited repeats.
    little_endian(chunk, 52, static_cast<std::uint32_t>(first));
    little_endian(chunk, 56, static_cast<std::uint32_t>(repeat - 1));
    output.write(chunk.data(), chunk.size());
}

}

PlaybackReport render_wav(const std::filesystem::path& archive, std::uint32_t index,
                          std::optional<std::uint32_t> effect,
                          const std::filesystem::path& destination, unsigned rate,
                          unsigned seconds, unsigned loops) {
    if (loops > 100) throw std::invalid_argument("Loop count must be between 1 and 100");
    if (seconds == 0 || seconds > 3600) {
        throw std::invalid_argument("Duration limit must be between 1 and 3600 seconds");
    }
    auto frame_limit = static_cast<std::uint64_t>(rate) * seconds;
    if (frame_limit > (std::numeric_limits<std::uint32_t>::max() - 36u - sampler_chunk_size) / 4u) {
        throw std::invalid_argument("Duration exceeds classic RIFF size");
    }

    SequencePlayer player(archive, index, rate, effect);
    OutputFile output(destination);
    write_header(output, rate, 0, false);

    constexpr std::size_t sample_count = 4096;
    std::array<std::int16_t, sample_count> samples{};
    std::array<std::uint8_t, sample_count * 2> bytes{};
    while (player.report().frames < frame_limit) {
        const auto request = static_cast<std::size_t>(std::min<std::uint64_t>(
            samples.size() / 2, frame_limit - player.report().frames));
        auto frames = player.read_frames(samples.data(), request);
        if (loops && player.report().export_loop) {
            const auto& loop = *player.report().export_loop;
            const auto end = loop.first_frame + (loop.repeat_frame - loop.first_frame) * loops;
            frame_limit = std::min(frame_limit, end);
            const auto before = player.report().frames - frames;
            if (before > frame_limit) {
                throw std::runtime_error("Loop points were resolved after the requested export ending");
            }
            frames = static_cast<std::size_t>(std::min<std::uint64_t>(frames, frame_limit - before));
        }
        for (std::size_t i = 0; i < frames * 2; ++i) {
            const auto sample = static_cast<std::uint16_t>(samples[i]);
            bytes[2 * i] = static_cast<std::uint8_t>(sample);
            bytes[2 * i + 1] = static_cast<std::uint8_t>(sample >> 8);
        }
        output.write(bytes.data(), frames * 4);
        if (frames < request) break;
    }

    auto report = player.report();
    report.frames = std::min(report.frames, frame_limit);
    if (loops && report.export_loop) {
        const auto& loop = *report.export_loop;
        report.loop_count_reached =
            report.frames >= loop.first_frame + (loop.repeat_frame - loop.first_frame) * loops;
    }
    if (report.state == PlaybackState::finished || report.state == PlaybackState::playing) {
        const auto& loop = report.export_loop;
        const bool has_loop = loop && loop->first_frame < loop->repeat_frame
            && loop->repeat_frame <= report.frames;
        if (has_loop) write_loop(output, rate, loop->first_frame, loop->repeat_frame);
        output.rewind();
        write_header(output, rate, static_cast<std::uint32_t>(report.frames * 4), has_loop);
        output.commit();
    }
    return report;
}

void render_stream_wav(const std::filesystem::path& archive, std::uint32_t index,
                       const std::filesystem::path& destination) {
    const auto audio = decode_stream(archive, index);
    const std::uint64_t bytes = static_cast<std::uint64_t>(audio.pcm.size()) * 2;
    if (bytes > std::numeric_limits<std::uint32_t>::max() - 36u - sampler_chunk_size) {
        throw std::invalid_argument("Stream exceeds classic RIFF size");
    }
    OutputFile output(destination);
    const bool has_loop = audio.loop && audio.loop_start < audio.frames();
    write_header(output, audio.rate, static_cast<std::uint32_t>(bytes), has_loop, audio.channels);
    std::vector<std::uint8_t> chunk;
    for (std::size_t at = 0; at < audio.pcm.size();) {
        const auto count = std::min<std::size_t>(audio.pcm.size() - at, 8192);
        chunk.resize(count * 2);
        for (std::size_t i = 0; i < count; ++i) {
            const auto sample = static_cast<std::uint16_t>(audio.pcm[at + i]);
            chunk[2 * i] = static_cast<std::uint8_t>(sample);
            chunk[2 * i + 1] = static_cast<std::uint8_t>(sample >> 8);
        }
        output.write(chunk.data(), chunk.size());
        at += count;
    }
    if (has_loop) write_loop(output, audio.rate, audio.loop_start, audio.frames());
    output.commit();
}

}
