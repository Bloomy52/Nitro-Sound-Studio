#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace ds_studio {

// Stereo 16-bit PCM from a sequence or a stream. Used from one thread at a time.
class AudioSource {
public:
    virtual ~AudioSource() = default;
    virtual unsigned rate() const = 0;
    // Returns fewer frames than asked for only when the source has ended.
    virtual std::size_t read(std::int16_t* output, std::size_t frames) = 0;
    virtual std::uint64_t length() const { return 0; }  // frames; 0 when unknown
    virtual bool seekable() const { return false; }
    virtual void seek(std::uint64_t) {}
    virtual std::optional<std::uint64_t> loop_frame() const { return {}; }  // where a looping stream restarts
    virtual std::string error() const { return {}; }  // why the source ended early, if it did
};

// effect set: index is an SSAR INFO index and effect selects its entry.
std::unique_ptr<AudioSource> make_sequence_source(const std::filesystem::path& archive,
                                                  std::uint32_t index,
                                                  std::optional<std::uint32_t> effect);
std::unique_ptr<AudioSource> make_stream_source(const std::filesystem::path& archive,
                                                std::uint32_t index);

// Live output. A worker thread keeps a half-second ring filled from the source while the device drains it, so
// loading, decoding and restarts never run on the audio callback.
class Playback {
public:
    using Factory = std::function<std::unique_ptr<AudioSource>()>;

    // Builds the first source now (errors throw std::exception) and starts playing. The factory is called again,
    // on the worker thread, to start a repeat. null_device plays in real time without sound.
    Playback(Factory factory, bool null_device, int volume_percent, bool repeat);
    ~Playback();
    Playback(const Playback&) = delete;
    Playback& operator=(const Playback&) = delete;

    void set_paused(bool paused);
    bool paused() const { return paused_.load(); }
    void set_volume(int percent) { volume_.store(percent < 0 ? 0 : percent > 100 ? 100 : percent); }
    void set_repeat(bool repeat) { repeat_.store(repeat); }
    bool seekable() const { return seekable_; }
    void seek(double seconds);

    double position() const;  // seconds into the current pass, of what the device has taken
    double duration() const { return duration_; }  // seconds; 0 when unknown
    bool finished() const;    // the source ended and everything it made has played
    std::string error() const;
    std::string backend() const { return backend_; }
    // Peak since the last call, 0..1.
    void take_levels(double& left, double& right);

private:
    struct Mark {
        std::uint64_t produced;  // frames made before this mark
        std::uint64_t offset;    // the source frame that the next made frame is
    };
    struct Device;
    static void callback(void* device, void* output, const void* input, std::uint32_t frames);
    void fill(std::int16_t* output, std::size_t frames);
    void stop();
    void work(std::unique_ptr<AudioSource> source);

    Factory factory_;
    unsigned rate_ = 0;
    double duration_ = 0;
    bool seekable_ = false;
    std::string backend_;
    std::unique_ptr<Device> device_;

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::vector<std::int16_t> ring_;
    std::size_t read_ = 0, write_ = 0, count_ = 0;  // frames
    std::uint64_t consumed_ = 0, produced_ = 0;
    std::deque<Mark> marks_;
    std::optional<std::uint64_t> seek_to_;
    bool ended_ = false;
    std::string error_;

    std::atomic<bool> stop_{false}, paused_{false}, repeat_{false};
    std::atomic<int> volume_{100};
    std::atomic<int> peak_left_{0}, peak_right_{0};
    std::thread worker_;
};

}
