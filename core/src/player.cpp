#include "eqx/media/player.hpp"

#include "eqx/common/log.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <avrt.h>
#include <timeapi.h>
#endif

namespace eqx::media {
namespace {

constexpr int kDecodeFrames = 1024;                    // output frames per decode step
constexpr std::size_t kRingSamples = 48000 * 2;        // ~1 s of stereo
constexpr int kStreamFrames = 480;                     // 10 ms blocks to the engine

} // namespace

const char* toString(Player::State state) {
    switch (state) {
    case Player::State::Playing: return "playing";
    case Player::State::Paused: return "paused";
    default: return "stopped";
    }
}

const char* toString(Player::Repeat repeat) {
    switch (repeat) {
    case Player::Repeat::All: return "all";
    case Player::Repeat::One: return "one";
    default: return "off";
    }
}

Player::Player() {
    ring_.reset(kRingSamples);
    thread_ = std::thread([this] { decodeLoop(); });
}

Player::~Player() {
    {
        std::lock_guard lock(mutex_);
        quit_ = true;
    }
    cv_.notify_all();
    thread_.join();
}

int Player::add(const std::filesystem::path& path, std::string& error) {
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    if (std::filesystem::is_directory(path, ec)) {
        for (auto it = std::filesystem::recursive_directory_iterator(
                 path, std::filesystem::directory_options::skip_permission_denied, ec);
             it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (ec)
                break;
            if (it->is_regular_file(ec) && isSupportedFile(it->path()))
                files.push_back(it->path());
        }
        std::sort(files.begin(), files.end());
    } else if (std::filesystem::is_regular_file(path, ec)) {
        files.push_back(path);
    } else {
        error = "arquivo ou pasta nao encontrado: " + toUtf8(path);
        return 0;
    }
    std::vector<TrackInfo> tracks;
    for (const auto& f : files) // tags read outside the lock (disk access)
        tracks.push_back(readTrackInfo(f));
    std::lock_guard lock(mutex_);
    queue_.insert(queue_.end(), tracks.begin(), tracks.end());
    if (current_ < 0 && !queue_.empty())
        current_ = 0;
    if (files.empty())
        error = "nenhum arquivo de audio suportado na pasta";
    return static_cast<int>(tracks.size());
}

void Player::clear() {
    std::lock_guard lock(mutex_);
    queue_.clear();
    current_ = -1;
    requestedStop_ = true;
    state_ = State::Stopped;
    cv_.notify_all();
}

bool Player::remove(int index) {
    std::lock_guard lock(mutex_);
    if (index < 0 || index >= static_cast<int>(queue_.size()))
        return false;
    queue_.erase(queue_.begin() + index);
    if (index == current_) {
        requestedStop_ = true;
        state_ = State::Stopped;
        current_ = queue_.empty() ? -1 : std::min(current_, static_cast<int>(queue_.size()) - 1);
    } else if (index < current_) {
        --current_;
        for (auto& s : segments_)
            if (s.index > index)
                --s.index;
    }
    cv_.notify_all();
    return true;
}

bool Player::play(int index) {
    std::lock_guard lock(mutex_);
    if (queue_.empty()) {
        error_ = "a fila esta vazia";
        return false;
    }
    if (index >= static_cast<int>(queue_.size()))
        return false;
    if (index < 0 && state_ == State::Paused) {
        state_ = State::Playing;
        return true;
    }
    if (index < 0 && state_ == State::Playing)
        return true;
    requestedIndex_ = index < 0 ? std::max(current_, 0) : index;
    state_ = State::Playing;
    error_.clear();
    cv_.notify_all();
    return true;
}

void Player::pause() {
    if (state_ == State::Playing)
        state_ = State::Paused;
}

void Player::stop() {
    std::lock_guard lock(mutex_);
    requestedStop_ = true;
    state_ = State::Stopped;
    cv_.notify_all();
}

bool Player::next() {
    std::lock_guard lock(mutex_);
    const int n = nextIndexLocked(true);
    if (n < 0)
        return false;
    requestedIndex_ = n;
    if (state_ == State::Stopped)
        state_ = State::Playing;
    cv_.notify_all();
    return true;
}

bool Player::previous() {
    std::unique_lock lock(mutex_);
    if (queue_.empty())
        return false;
    // Like most players: past 3 s, "previous" restarts the track.
    double position = 0.0;
    const auto read = totalRead();
    for (const auto& s : segments_)
        if (s.startSample <= read)
            position = s.offset + static_cast<double>(read - s.startSample) / kChannels / kRate;
    requestedIndex_ = position > 3.0 ? current_ : std::max(0, current_ - 1);
    if (state_ == State::Stopped)
        state_ = State::Playing;
    cv_.notify_all();
    return true;
}

bool Player::seek(double seconds) {
    std::lock_guard lock(mutex_);
    if (current_ < 0)
        return false;
    requestedSeek_ = std::max(0.0, seconds);
    cv_.notify_all();
    return true;
}

void Player::setVolumeDb(float db) {
    std::lock_guard lock(mutex_);
    volumeDb_ = std::clamp(db, -60.0f, 12.0f);
    volume_.store(std::pow(10.0f, volumeDb_ / 20.0f));
}

void Player::setRepeat(Repeat repeat) {
    std::lock_guard lock(mutex_);
    repeat_ = repeat;
}

void Player::setShuffle(bool shuffle) {
    std::lock_guard lock(mutex_);
    shuffle_ = shuffle;
}

Player::Status Player::status() const {
    std::lock_guard lock(mutex_);
    Status s;
    s.state = state_.load();
    s.index = current_;
    s.volumeDb = volumeDb_;
    s.repeat = repeat_;
    s.shuffle = shuffle_;
    s.queue = queue_;
    s.error = error_;
    const auto read = totalRead();
    for (const auto& seg : segments_) {
        if (seg.startSample > read)
            break;
        s.index = seg.index;
        s.position = seg.offset + static_cast<double>(read - seg.startSample) / kChannels / kRate;
    }
    if (s.index >= 0 && s.index < static_cast<int>(queue_.size())) {
        s.duration = queue_[static_cast<std::size_t>(s.index)].duration;
        if (s.duration > 0.0)
            s.position = std::min(s.position, s.duration);
    }
    if (s.state == State::Stopped)
        s.position = 0.0;
    return s;
}

int Player::nextIndexLocked(bool userAction) {
    const int count = static_cast<int>(queue_.size());
    if (count == 0)
        return -1;
    if (repeat_ == Repeat::One && !userAction)
        return current_;
    if (shuffle_ && count > 1) {
        std::uniform_int_distribution<int> pick(0, count - 2);
        const int n = pick(random_);
        return n >= current_ ? n + 1 : n;
    }
    if (current_ + 1 < count)
        return current_ + 1;
    return repeat_ == Repeat::Off && !userAction ? -1 : 0;
}

void Player::flushLocked(std::unique_lock<std::mutex>& lock) {
    if (rendering_.load()) {
        flushRequested_.store(true);
        lock.unlock();
        for (int i = 0; i < 200 && flushRequested_.load(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        lock.lock();
    }
    if (flushRequested_.exchange(false) || !rendering_.load())
        ring_.skip(ring_.availableToRead()); // reader idle: safe to drop here
    segments_.clear();
    endOfQueue_ = false;
}

bool Player::openTrackLocked(int index, double offset, std::unique_lock<std::mutex>& lock) {
    if (index < 0 || index >= static_cast<int>(queue_.size()))
        return false;
    const std::string path = queue_[static_cast<std::size_t>(index)].path;
    lock.unlock();
    std::string error;
    auto decoder = Decoder::open(fromUtf8(path), error);
    if (decoder && offset > 0.0)
        decoder->seek(offset);
    lock.lock();
    if (!decoder) {
        error_ = toUtf8(fromUtf8(path).filename()) + ": " + error;
        log::warn("Player: {}", error_);
        return false;
    }
    decoder_ = std::move(decoder);
    resampler_.prepare(decoder_->channels(), decoder_->sampleRate(), kRate, kDecodeFrames);
    mapper_.configure(decoder_->channels(), kChannels);
    current_ = index;
    segments_.push_back({ring_.totalWritten(), index, offset});
    return true;
}

void Player::decodeLoop() {
    std::vector<float> input, converted;
    dsp::AudioBuffer planar(kChannels, kDecodeFrames);
    std::vector<float> interleaved(static_cast<std::size_t>(kDecodeFrames) * kChannels);

    std::unique_lock lock(mutex_);
    while (!quit_) {
        // ---- Commands
        if (requestedStop_) {
            requestedStop_ = false;
            requestedIndex_ = -1;
            requestedSeek_.reset();
            decoder_.reset();
            flushLocked(lock);
        }
        if (requestedIndex_ >= 0) {
            const int index = requestedIndex_;
            requestedIndex_ = -1;
            requestedSeek_.reset();
            flushLocked(lock);
            decoder_.reset();
            if (!openTrackLocked(index, 0.0, lock)) {
                // Skip unreadable files.
                current_ = index;
                const int n = nextIndexLocked(false);
                if (n >= 0 && n != index)
                    requestedIndex_ = n;
                else
                    state_ = State::Stopped;
                continue;
            }
        }
        if (requestedSeek_) {
            const double target = *requestedSeek_;
            requestedSeek_.reset();
            const int index = current_;
            flushLocked(lock);
            decoder_.reset();
            if (!openTrackLocked(index, target, lock))
                state_ = State::Stopped;
            continue;
        }

        // End of the queue reached by the listener: stop.
        if (endOfQueue_ && totalRead() >= endSample_) {
            endOfQueue_ = false;
            segments_.clear();
            state_ = State::Stopped;
        }

        const bool canDecode = decoder_ && state_ != State::Stopped &&
                               ring_.availableToWrite() >= interleaved.size();
        if (!canDecode) {
            cv_.wait_for(lock, std::chrono::milliseconds(15));
            continue;
        }

        // ---- Decode one step (outside the lock: file I/O and DSP).
        Decoder* decoder = decoder_.get();
        const int channels = decoder->channels();
        const int needed = resampler_.inputFramesNeeded(kDecodeFrames);
        input.assign(static_cast<std::size_t>(needed) * channels, 0.0f);
        converted.resize(static_cast<std::size_t>(kDecodeFrames) * channels);
        const double rate = decoder->sampleRate();
        lock.unlock();
        const int got = decoder->read(input.data(), needed);
        resampler_.process(input.data(), needed, converted.data(), kDecodeFrames);
        // At the end of a file only keep the frames that carry audio (gapless).
        const int frames = got >= needed ? kDecodeFrames
                                         : std::clamp(static_cast<int>(std::lround(got * kRate / rate)), 0, kDecodeFrames);
        auto block = planar.block();
        mapper_.apply(converted.data(), frames, block);
        for (int i = 0; i < frames; ++i)
            for (int c = 0; c < kChannels; ++c)
                interleaved[static_cast<std::size_t>(i * kChannels + c)] = block.channel(c)[i];
        lock.lock();
        if (decoder != decoder_.get())
            continue; // a command replaced the track meanwhile
        ring_.write(interleaved.data(), static_cast<std::size_t>(frames) * kChannels);

        if (got < needed) { // track finished: continue with the next one, gapless
            decoder_.reset();
            const int n = nextIndexLocked(false);
            if (n < 0 || !openTrackLocked(n, 0.0, lock)) {
                endOfQueue_ = true;
                endSample_ = ring_.totalWritten();
            }
        }
    }
}

void Player::render(float* out, int frames) noexcept {
    const auto samples = static_cast<std::size_t>(frames) * kChannels;
    if (flushRequested_.load()) {
        ring_.skip(ring_.availableToRead());
        flushRequested_.store(false);
    }
    std::size_t got = 0;
    if (state_.load() == State::Playing)
        got = ring_.read(out, std::min(samples, ring_.availableToRead()));
    std::fill(out + got, out + samples, 0.0f);

    // Volume, ramped over the block (no zipper noise).
    const float target = volume_.load();
    const float step = (target - currentGain_) / static_cast<float>(std::max(frames, 1));
    for (int i = 0; i < frames; ++i) {
        currentGain_ += step;
        for (int c = 0; c < kChannels; ++c)
            out[i * kChannels + c] *= currentGain_;
    }
    currentGain_ = target;
    cv_.notify_one(); // room in the buffer
}

// ------------------------------------------------------------------ stream

PlayerStream::PlayerStream(Player& player, backends::CaptureCallback callback)
    : player_(player), callback_(std::move(callback)) {}

PlayerStream::~PlayerStream() { stop(); }

backends::StreamFormat PlayerStream::format() const {
    return {Player::kRate, Player::kChannels, kStreamFrames, kStreamFrames, kStreamFrames};
}

bool PlayerStream::start() {
    if (running_.exchange(true))
        return true;
    player_.setRendering(true);
    thread_ = std::thread([this] {
#ifdef _WIN32
        timeBeginPeriod(1);
        DWORD task = 0;
        HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
#endif
        dsp::AudioBuffer block(Player::kChannels, kStreamFrames);
        std::vector<float> interleaved(static_cast<std::size_t>(kStreamFrames) * Player::kChannels);
        const auto period = std::chrono::nanoseconds(static_cast<long long>(1e9 * kStreamFrames / Player::kRate));
        auto next = std::chrono::steady_clock::now();
        while (running_.load()) {
            player_.render(interleaved.data(), kStreamFrames);
            for (int i = 0; i < kStreamFrames; ++i)
                for (int c = 0; c < Player::kChannels; ++c)
                    block.channel(c)[i] = interleaved[static_cast<std::size_t>(i * Player::kChannels + c)];
            callback_(block.block());
            next += period;
            const auto now = std::chrono::steady_clock::now();
            if (next < now - period * 10)
                next = now; // after a long stall, do not burst
            std::this_thread::sleep_until(next);
        }
#ifdef _WIN32
        if (mmcss)
            AvRevertMmThreadCharacteristics(mmcss);
        timeEndPeriod(1);
#endif
    });
    return true;
}

void PlayerStream::stop() {
    if (!running_.exchange(false))
        return;
    if (thread_.joinable())
        thread_.join();
    player_.setRendering(false);
}

} // namespace eqx::media
