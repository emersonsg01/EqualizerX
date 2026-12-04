#include "eqx/audio/audio_engine.hpp"
#include "eqx/audio/latency_probe.hpp"

#include <gtest/gtest.h>

#include <random>
#include <vector>

using eqx::audio::findSignal;
using eqx::audio::makeProbeSweep;

namespace {

constexpr double kRate = 48000.0;

// Recording with background noise and the sweep placed at `offset`, scaled by `gain`.
std::vector<float> makeRecording(int length, int offset, float gain, float noise, unsigned seed = 7) {
    std::vector<float> rec(static_cast<std::size_t>(length));
    std::mt19937 rng(seed);
    std::normal_distribution<float> dist(0.0f, noise);
    for (auto& s : rec)
        s = dist(rng);
    const auto sweep = makeProbeSweep(kRate);
    for (std::size_t i = 0; i < sweep.size() && offset + static_cast<int>(i) < length; ++i)
        rec[static_cast<std::size_t>(offset) + i] += gain * sweep[i];
    return rec;
}

} // namespace

TEST(LatencyProbe, SweepCoversTheExpectedBand) {
    const auto sweep = makeProbeSweep(kRate);
    EXPECT_EQ(sweep.size(), 12000u); // 250 ms
    float peak = 0.0f;
    for (float s : sweep)
        peak = std::max(peak, std::abs(s));
    EXPECT_NEAR(peak, 0.32f, 0.01f);
    EXPECT_NEAR(sweep.front(), 0.0f, 1e-6f); // faded in
}

TEST(LatencyProbe, FindsTheSweepAtTheRightSample) {
    const auto rec = makeRecording(96000, 31234, 0.2f, 0.01f);
    const auto match = findSignal(rec, makeProbeSweep(kRate), 0, 80000);
    ASSERT_TRUE(match.has_value());
    EXPECT_NEAR(match->offsetSamples, 31234.0, 1.0);
    EXPECT_GT(match->confidence, 20.0);
}

TEST(LatencyProbe, WorksWithQuietSignalInNoiseAndInvertedPolarity) {
    // Sweep 10x quieter than the noise floor's RMS times 3, and phase-inverted
    // (speakers or microphones wired with opposite polarity).
    const auto rec = makeRecording(96000, 20000, -0.03f, 0.03f, 11);
    const auto match = findSignal(rec, makeProbeSweep(kRate), 0, 80000);
    ASSERT_TRUE(match.has_value());
    EXPECT_NEAR(match->offsetSamples, 20000.0, 2.0);
}

TEST(LatencyProbe, ReportsNothingWhenTheSweepIsAbsent) {
    const auto rec = makeRecording(96000, 0, 0.0f, 0.05f, 3);
    EXPECT_FALSE(findSignal(rec, makeProbeSweep(kRate), 0, 80000).has_value());
}

TEST(LatencyProbe, RespectsTheSearchWindow) {
    const auto rec = makeRecording(96000, 50000, 0.2f, 0.01f);
    const auto match = findSignal(rec, makeProbeSweep(kRate), 40000, 60000);
    ASSERT_TRUE(match.has_value());
    EXPECT_NEAR(match->offsetSamples, 50000.0, 1.0);
}

TEST(LatencyProbe, EngineRefusesDuringARouteAndFailsCleanlyWithoutSignal) {
    eqx::audio::AudioEngine engine(eqx::backends::createNullBackend());
    std::string error;

    ASSERT_TRUE(engine.startRoute("tone:440", {"0"}, error)) << error;
    EXPECT_FALSE(engine.measureLatency("0", "default", error).has_value());
    EXPECT_NE(error.find("pare a rota"), std::string::npos) << error;
    engine.stopRoute();

    // The null microphone only produces a 1 kHz tone, never the probe sweep:
    // the measurement must report that instead of returning a bogus number.
    error.clear();
    EXPECT_FALSE(engine.measureLatency("0", "default", error).has_value());
    EXPECT_NE(error.find("nao captou"), std::string::npos) << error;
}
