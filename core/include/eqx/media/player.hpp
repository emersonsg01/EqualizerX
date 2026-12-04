#pragma once

#include "eqx/audio/spsc_ring_buffer.hpp"
#include "eqx/backends/audio_backend.hpp"
#include "eqx/dsp/channel_mapper.hpp"
#include "eqx/dsp/resampler.hpp"
#include "eqx/media/decoder.hpp"

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace eqx::media {

// Tesseract Player (spec section 11): a queue of files decoded in the service
// and delivered as an audio source at 48 kHz stereo, so the music goes through
// the same per-device EQ, effects and multi-output routing as everything else.
// A decode thread keeps ~1 s buffered (gapless between tracks); the audio side
// only copies from that buffer.
class Player {
public:
    static constexpr double kRate = 48000.0;
    static constexpr int kChannels = 2;

    enum class State { Stopped, Playing, Paused };
    enum class Repeat { Off, All, One };

    struct Status {
        State state = State::Stopped;
        int index = -1;
        double position = 0.0; // seconds into the current track
        double duration = 0.0;
        float volumeDb = 0.0f;
        Repeat repeat = Repeat::Off;
        bool shuffle = false;
        std::vector<TrackInfo> queue;
        std::string error;
    };

    Player();
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    // A file or a folder (added recursively, sorted). Returns tracks added.
    int add(const std::filesystem::path& path, std::string& error);
    void clear();
    bool remove(int index);
    bool play(int index = -1); // -1: resume / start the current track
    void pause();
    void stop();
    bool next();
    bool previous();
    bool seek(double seconds);
    void setVolumeDb(float db);
    void setRepeat(Repeat repeat);
    void setShuffle(bool shuffle);
    [[nodiscard]] Status status() const;

    // Audio side (one thread): interleaved stereo at kRate.
    void render(float* interleaved, int frames) noexcept;
    void setRendering(bool rendering) noexcept { rendering_.store(rendering); }

private:
    struct Segment {
        std::size_t startSample; // ring position where the track starts
        int index;
        double offset;           // seconds into the track at that point
    };

    void decodeLoop();
    bool openTrackLocked(int index, double offset, std::unique_lock<std::mutex>& lock);
    void flushLocked(std::unique_lock<std::mutex>& lock);
    int nextIndexLocked(bool userAction);
    [[nodiscard]] std::size_t totalRead() const noexcept {
        return ring_.totalWritten() - ring_.availableToRead();
    }

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::vector<TrackInfo> queue_;
    int current_ = -1;
    std::atomic<State> state_{State::Stopped};
    Repeat repeat_ = Repeat::Off;
    bool shuffle_ = false;
    std::mt19937 random_{std::random_device{}()};
    std::string error_;

    // Commands for the decode thread.
    int requestedIndex_ = -1;
    std::optional<double> requestedSeek_;
    bool requestedStop_ = false;
    bool quit_ = false;

    // Decode thread state.
    std::unique_ptr<Decoder> decoder_;
    dsp::Resampler resampler_;
    dsp::ChannelMapper mapper_;
    std::vector<Segment> segments_; // guarded by mutex_
    bool endOfQueue_ = false;
    std::size_t endSample_ = 0;

    audio::SpscRingBuffer ring_;
    std::atomic<bool> flushRequested_{false};
    std::atomic<bool> rendering_{false};
    std::atomic<float> volume_{1.0f};
    float volumeDb_ = 0.0f;
    float currentGain_ = 1.0f; // render thread

    std::thread thread_;
};

// AudioStream that clocks the player at 48 kHz (10 ms blocks) and hands the
// blocks to the engine as a capture source.
class PlayerStream final : public backends::AudioStream {
public:
    PlayerStream(Player& player, backends::CaptureCallback callback);
    ~PlayerStream() override;
    bool start() override;
    void stop() override;
    [[nodiscard]] bool isRunning() const override { return running_.load(); }
    [[nodiscard]] backends::StreamFormat format() const override;
    [[nodiscard]] std::string lastError() const override { return {}; }

private:
    Player& player_;
    backends::CaptureCallback callback_;
    std::atomic<bool> running_{false};
    std::thread thread_;
};

[[nodiscard]] const char* toString(Player::State state);
[[nodiscard]] const char* toString(Player::Repeat repeat);

} // namespace eqx::media
