#include "render_wav.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <system_error>

namespace ds_studio {
namespace {

class OutputFile {
public:
    explicit OutputFile(const std::filesystem::path& path) : path_(path) {
#ifdef _WIN32
        file_ = _wfopen(path.c_str(), L"wbx");
#else
        file_ = std::fopen(path.c_str(), "wbx");
#endif
        if (!file_) {
            throw std::runtime_error("Cannot create WAV output. Choose a new writable path.");
        }
    }

    ~OutputFile() {
        if (file_) std::fclose(file_);
        if (!complete_) {
            std::error_code ignored;
            std::filesystem::remove(path_, ignored);
        }
    }

    OutputFile(const OutputFile&) = delete;
    OutputFile& operator=(const OutputFile&) = delete;

    void write(const void* data, std::size_t bytes) {
        if (std::fwrite(data, 1, bytes, file_) != bytes) {
            throw std::runtime_error("Cannot write WAV output");
        }
    }

    void rewind() {
        if (std::fseek(file_, 0, SEEK_SET) != 0) {
            throw std::runtime_error("Cannot seek in WAV output");
        }
    }

    void commit() {
        const auto result = std::fclose(file_);
        file_ = nullptr;
        if (result != 0) throw std::runtime_error("Cannot finish WAV output");
        complete_ = true;
    }

private:
    const std::filesystem::path& path_;
    std::FILE* file_ = nullptr;
    bool complete_ = false;
};

void write_header(OutputFile& output, unsigned rate, std::uint32_t pcm_bytes) {
    std::array<std::uint8_t, 44> header{};
    const auto tag = [&](std::size_t position, const char* literal) {
        std::copy_n(literal, 4, header.begin() + position);
    };
    const auto little_endian = [&](std::size_t position, std::uint32_t value, unsigned size) {
        for (unsigned i = 0; i < size; ++i) {
            header[position + i] = static_cast<std::uint8_t>(value >> (8 * i));
        }
    };
    tag(0, "RIFF");
    little_endian(4, 36 + pcm_bytes, 4);
    tag(8, "WAVE");
    tag(12, "fmt ");
    little_endian(16, 16, 4);
    little_endian(20, 1, 2);
    little_endian(22, 2, 2);
    little_endian(24, rate, 4);
    little_endian(28, rate * 4, 4);
    little_endian(32, 4, 2);
    little_endian(34, 16, 2);
    tag(36, "data");
    little_endian(40, pcm_bytes, 4);
    output.write(header.data(), header.size());
}

}

PlaybackReport render_wav(const std::filesystem::path& archive, std::uint32_t index,
                          std::optional<std::uint32_t> effect,
                          const std::filesystem::path& destination, unsigned rate,
                          unsigned seconds) {
    if (seconds == 0 || seconds > 3600) {
        throw std::invalid_argument("Duration limit must be between 1 and 3600 seconds");
    }
    const auto frame_limit = static_cast<std::uint64_t>(rate) * seconds;
    if (frame_limit > (std::numeric_limits<std::uint32_t>::max() - 36u) / 4u) {
        throw std::invalid_argument("Duration exceeds classic RIFF size");
    }

    SequencePlayer player(archive, index, rate, effect);
    OutputFile output(destination);
    write_header(output, rate, 0);

    constexpr std::size_t sample_count = 4096;
    std::array<std::int16_t, sample_count> samples{};
    std::array<std::uint8_t, sample_count * 2> bytes{};
    while (player.report().frames < frame_limit) {
        const auto request = static_cast<std::size_t>(std::min<std::uint64_t>(
            samples.size() / 2, frame_limit - player.report().frames));
        const auto frames = player.read_frames(samples.data(), request);
        for (std::size_t i = 0; i < frames * 2; ++i) {
            const auto sample = static_cast<std::uint16_t>(samples[i]);
            bytes[2 * i] = static_cast<std::uint8_t>(sample);
            bytes[2 * i + 1] = static_cast<std::uint8_t>(sample >> 8);
        }
        output.write(bytes.data(), frames * 4);
        if (frames < request) break;
    }

    const auto report = player.report();
    if (report.state == PlaybackState::finished || report.state == PlaybackState::playing) {
        output.rewind();
        write_header(output, rate, static_cast<std::uint32_t>(report.frames * 4));
        output.commit();
    }
    return report;
}

}
