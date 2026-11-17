#pragma once

#include <atomic>
#include <chrono>
#include <format>
#include <random>
#include <string>

namespace eqx::test {

// Endpoint names unique per test run, so tests never collide with a real
// EqualizerXService or with each other.
inline std::string uniqueEndpoint() {
    static const auto runId = std::random_device{}();
    static std::atomic<int> counter{0};
    return std::format("EqualizerX.Test.{}.{}", runId, counter.fetch_add(1));
}

} // namespace eqx::test
