#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <vector>

namespace eqx::audio {

// Lock-free single-producer / single-consumer ring buffer of float samples.
// Bridges two audio threads (e.g. a capture device and a render device).
// reset() allocates and must not run concurrently with read/write.
class SpscRingBuffer {
public:
    void reset(std::size_t minCapacity) {
        std::size_t capacity = 1;
        while (capacity < minCapacity)
            capacity <<= 1;
        buffer_.assign(capacity, 0.0f);
        mask_ = capacity - 1;
        writePos_.store(0);
        readPos_.store(0);
    }

    [[nodiscard]] std::size_t capacity() const noexcept { return buffer_.size(); }

    [[nodiscard]] std::size_t availableToRead() const noexcept {
        return writePos_.load(std::memory_order_acquire) - readPos_.load(std::memory_order_relaxed);
    }

    // Monotonic count of samples ever written (lets the consumer see producer activity).
    [[nodiscard]] std::size_t totalWritten() const noexcept {
        return writePos_.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::size_t availableToWrite() const noexcept {
        return buffer_.size() -
               (writePos_.load(std::memory_order_relaxed) - readPos_.load(std::memory_order_acquire));
    }

    // Producer side. Writes as much as fits; returns the number written.
    std::size_t write(const float* data, std::size_t count) noexcept {
        const std::size_t w = writePos_.load(std::memory_order_relaxed);
        count = std::min(count, availableToWrite());
        for (std::size_t i = 0; i < count; ++i)
            buffer_[(w + i) & mask_] = data[i];
        writePos_.store(w + count, std::memory_order_release);
        return count;
    }

    // Consumer side. Reads up to count samples; returns the number read.
    std::size_t read(float* dest, std::size_t count) noexcept {
        const std::size_t r = readPos_.load(std::memory_order_relaxed);
        count = std::min(count, availableToRead());
        for (std::size_t i = 0; i < count; ++i)
            dest[i] = buffer_[(r + i) & mask_];
        readPos_.store(r + count, std::memory_order_release);
        return count;
    }

    // Consumer side. Discards up to count samples.
    std::size_t skip(std::size_t count) noexcept {
        const std::size_t r = readPos_.load(std::memory_order_relaxed);
        count = std::min(count, availableToRead());
        readPos_.store(r + count, std::memory_order_release);
        return count;
    }

private:
    std::vector<float> buffer_;
    std::size_t mask_ = 0;
    alignas(64) std::atomic<std::size_t> writePos_{0};
    alignas(64) std::atomic<std::size_t> readPos_{0};
};

} // namespace eqx::audio
