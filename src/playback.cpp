#include "playback.h"
#include "sequence_player.h"
#include "stream_decoder.h"

#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#include "miniaudio.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <stdexcept>

namespace ds_studio {
namespace {

constexpr unsigned sequence_rate = 32768;
constexpr std::size_t chunk_frames = 2048;

class SequenceSource final : public AudioSource {
public:
    SequenceSource(const std::filesystem::path& archive, std::uint32_t index,
                   std::optional<std::uint32_t> effect)
        : player_(archive, index, sequence_rate, effect) {}

    unsigned rate() const override { return sequence_rate; }
    std::size_t read(std::int16_t* output, std::size_t frames) override {
        return player_.read_frames(output, frames);
    }
    std::string error() const override {
        const auto state = player_.report().state;
        if (state == PlaybackState::playing || state == PlaybackState::finished) return {};
        return std::string(playback_state_name(state)) + " at track "
            + std::to_string(player_.report().stop_track) + ", sequence byte "
            + std::to_string(player_.report().stop_offset);
    }

private:
    SequencePlayer player_;
};

class StreamSource final : public AudioSource {
public:
    StreamSource(const std::filesystem::path& archive, std::uint32_t index)
        : audio_(decode_stream(archive, index)) {}

    unsigned rate() const override { return audio_.rate; }
    std::uint64_t length() const override { return audio_.frames(); }
    bool seekable() const override { return true; }
    void seek(std::uint64_t frame) override { at_ = std::min<std::uint64_t>(frame, audio_.frames()); }
    std::optional<std::uint64_t> loop_frame() const override {
        if (audio_.loop) return audio_.loop_start;
        return {};
    }
    std::size_t read(std::int16_t* output, std::size_t frames) override {
        const auto count = std::min<std::size_t>(frames, audio_.frames() - at_);
        for (std::size_t i = 0; i < count; ++i) {
            const auto* in = &audio_.pcm[(at_ + i) * audio_.channels];
            output[2 * i] = in[0];
            output[2 * i + 1] = audio_.channels > 1 ? in[1] : in[0];
        }
        at_ += count;
        return count;
    }

private:
    StreamAudio audio_;
    std::uint64_t at_ = 0;
};

}

std::unique_ptr<AudioSource> make_sequence_source(const std::filesystem::path& archive,
                                                  std::uint32_t index,
                                                  std::optional<std::uint32_t> effect) {
    return std::make_unique<SequenceSource>(archive, index, effect);
}

std::unique_ptr<AudioSource> make_stream_source(const std::filesystem::path& archive,
                                                std::uint32_t index) {
    return std::make_unique<StreamSource>(archive, index);
}

struct Playback::Device {
    ma_context context{};
    ma_device device{};
    bool context_ready = false;
    bool device_ready = false;

    ~Device() {
        if (device_ready) ma_device_uninit(&device);
        if (context_ready) ma_context_uninit(&context);
    }
};

void Playback::callback(void* device, void* output, const void*, std::uint32_t frames) {
    static_cast<Playback*>(static_cast<ma_device*>(device)->pUserData)
        ->fill(static_cast<std::int16_t*>(output), frames);
}

Playback::Playback(Factory factory, bool null_device, int volume_percent, bool repeat)
    : factory_(std::move(factory)) {
    auto source = factory_();
    if (!source) throw std::runtime_error("No audio source");
    rate_ = source->rate();
    seekable_ = source->seekable();
    duration_ = static_cast<double>(source->length()) / rate_;
    volume_.store(std::clamp(volume_percent, 0, 100));
    repeat_.store(repeat);
    ring_.assign(static_cast<std::size_t>(rate_ / 2) * 2, 0);
    marks_.push_back({0, 0});

    device_ = std::make_unique<Device>();
    const ma_backend null_only[] = {ma_backend_null};
    if (ma_context_init(null_device ? null_only : nullptr, null_device ? 1 : 0, nullptr,
                        &device_->context) != MA_SUCCESS) {
        throw std::runtime_error("The audio system could not be started");
    }
    device_->context_ready = true;
    auto config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_s16;
    config.playback.channels = 2;
    config.sampleRate = rate_;
    config.dataCallback = [](ma_device* device, void* output, const void* input, ma_uint32 frames) {
        callback(device, output, input, frames);
    };
    config.pUserData = this;
    if (ma_device_init(&device_->context, &config, &device_->device) != MA_SUCCESS) {
        throw std::runtime_error("No audio output device could be opened");
    }
    device_->device_ready = true;
    backend_ = ma_get_backend_name(device_->context.backend);

    worker_ = std::thread([this, source = std::move(source)]() mutable { work(std::move(source)); });
    {
        // Let the ring fill a little so the first notes are not cut by an empty buffer.
        std::unique_lock lock(mutex_);
        wake_.wait_for(lock, std::chrono::milliseconds(300),
                       [this] { return ended_ || count_ >= ring_.size() / 4; });
    }
    if (ma_device_start(&device_->device) != MA_SUCCESS) {
        stop();
        worker_.join();
        throw std::runtime_error("The audio output device could not be started");
    }
}

Playback::~Playback() {
    if (device_ && device_->device_ready) ma_device_stop(&device_->device);
    stop();
    if (worker_.joinable()) worker_.join();
}

void Playback::stop() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
}

void Playback::set_paused(bool paused) {
    paused_.store(paused);
}

void Playback::seek(double seconds) {
    if (!seekable_) return;
    const auto frame = static_cast<std::uint64_t>(std::max(0.0, seconds) * rate_);
    {
        std::lock_guard lock(mutex_);
        seek_to_ = std::min<std::uint64_t>(frame, static_cast<std::uint64_t>(duration_ * rate_));
        ended_ = false;
    }
    wake_.notify_all();
}

double Playback::position() const {
    std::lock_guard lock(mutex_);
    const Mark* current = &marks_.front();
    for (const auto& mark : marks_) {
        if (mark.produced <= consumed_) current = &mark;
    }
    return static_cast<double>(current->offset + (consumed_ - current->produced)) / rate_;
}

bool Playback::finished() const {
    std::lock_guard lock(mutex_);
    return ended_ && count_ == 0;
}

std::string Playback::error() const {
    std::lock_guard lock(mutex_);
    return error_;
}

void Playback::take_levels(double& left, double& right) {
    left = peak_left_.exchange(0) / 32768.0;
    right = peak_right_.exchange(0) / 32768.0;
}

void Playback::fill(std::int16_t* output, std::size_t frames) {
    std::fill_n(output, frames * 2, std::int16_t{0});
    if (paused_.load()) return;
    {
        std::lock_guard lock(mutex_);
        const auto take = std::min(frames, count_);
        const auto capacity = ring_.size() / 2;
        for (std::size_t i = 0; i < take; ++i) {
            output[2 * i] = ring_[2 * read_];
            output[2 * i + 1] = ring_[2 * read_ + 1];
            read_ = (read_ + 1) % capacity;
        }
        count_ -= take;
        consumed_ += take;
        // Marks that the playhead has passed are only needed for the newest one.
        while (marks_.size() > 1 && marks_[1].produced <= consumed_) marks_.pop_front();
        frames = take;
    }
    const int volume = volume_.load();
    int left = 0, right = 0;
    for (std::size_t i = 0; i < frames * 2; ++i) {
        output[i] = static_cast<std::int16_t>(output[i] * volume / 100);
        int& peak = i % 2 ? right : left;
        peak = std::max(peak, std::abs(static_cast<int>(output[i])));
    }
    if (left > peak_left_.load()) peak_left_.store(left);
    if (right > peak_right_.load()) peak_right_.store(right);
    wake_.notify_one();
}

void Playback::work(std::unique_ptr<AudioSource> source) {
    const auto capacity = ring_.size() / 2;
    // A slow stream has a ring smaller than one chunk; reads shrink to fit or they would never be allowed.
    const auto chunk = std::max<std::size_t>(1, std::min<std::size_t>(chunk_frames, capacity));
    std::vector<std::int16_t> buffer(chunk * 2);
    bool pass_had_audio = false;
    for (;;) {
        std::optional<std::uint64_t> seek;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [&] {
                return stop_.load() || seek_to_ || (!ended_ && capacity - count_ >= chunk);
            });
            if (stop_) return;
            if (seek_to_) {
                seek = seek_to_;
                seek_to_.reset();
                read_ = write_ = count_ = 0;
                produced_ = consumed_;
                marks_.assign(1, {consumed_, *seek});
            }
        }
        if (seek) {
            source->seek(*seek);
            pass_had_audio = true;
        }
        const auto got = source->read(buffer.data(), chunk);
        pass_had_audio = pass_had_audio || got > 0;
        bool restart = false, finished = false;
        std::string failure;
        if (got < chunk) {
            failure = source->error();
            // A pass that made no sound does not repeat, or an empty source would spin.
            if (repeat_.load() && failure.empty() && pass_had_audio) restart = true;
            else finished = true;
        }
        {
            std::lock_guard lock(mutex_);
            if (seek_to_) continue;  // a seek arrived while reading: those frames are stale
            for (std::size_t i = 0; i < got; ++i) {
                ring_[2 * write_] = buffer[2 * i];
                ring_[2 * write_ + 1] = buffer[2 * i + 1];
                write_ = (write_ + 1) % capacity;
            }
            count_ += got;
            produced_ += got;
            if (!failure.empty()) error_ = failure;
            if (finished) ended_ = true;
        }
        wake_.notify_all();
        if (restart) {
            std::uint64_t offset = 0;
            try {
                if (const auto loop = source->loop_frame()) {
                    source->seek(*loop);
                    offset = *loop;
                } else {
                    source = factory_();
                }
            } catch (const std::exception& error) {
                std::lock_guard lock(mutex_);
                error_ = error.what();
                ended_ = true;
                continue;
            }
            std::lock_guard lock(mutex_);
            marks_.push_back({produced_, offset});
            pass_had_audio = false;
        }
    }
}

}
