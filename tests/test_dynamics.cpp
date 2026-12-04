#include "signal_utils.hpp"

#include "eqx/effects/dynamics.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using namespace eqx;
using namespace eqx::test;

namespace {

float peakAfter(const dsp::AudioBuffer& b, int from) {
    float peak = 0.0f;
    for (int c = 0; c < b.numChannels(); ++c)
        for (int i = from; i < b.numSamples(); ++i)
            peak = std::max(peak, std::abs(b.channel(c)[i]));
    return peak;
}

} // namespace

TEST(Compressor, StaticCurve) {
    // Below threshold: nothing. Above: (1/ratio - 1) * excess.
    EXPECT_FLOAT_EQ(effects::Compressor::gainReductionDb(-30.0f, -20.0f, 4.0f, 0.0f), 0.0f);
    EXPECT_NEAR(effects::Compressor::gainReductionDb(-8.0f, -20.0f, 4.0f, 0.0f), -9.0f, 1e-4);
    // Soft knee: continuous at both knee edges.
    EXPECT_NEAR(effects::Compressor::gainReductionDb(-23.0f, -20.0f, 4.0f, 6.0f), 0.0f, 1e-4);
    EXPECT_NEAR(effects::Compressor::gainReductionDb(-17.0f, -20.0f, 4.0f, 6.0f), -2.25f, 1e-4);
}

TEST(Compressor, ReducesLoudSignalsByTheRatio) {
    effects::Compressor comp;
    comp.threshold.set(-20.0f);
    comp.ratio.set(4.0f);
    comp.knee.set(0.0f);
    comp.attack.set(1.0f);
    comp.prepare(testSpec());
    auto buffer = makeSine(1000.0, 0.5f, 1.0); // peak -6 dBFS: 14 dB over
    processInBlocks(comp, buffer);
    const float out = peakAfter(buffer, buffer.numSamples() / 2);
    // Expected peak about -6 - 10.5 = -16.5 dBFS (peak detector ripple allowed).
    EXPECT_NEAR(20.0f * std::log10(out), -16.5f, 1.0f);
}

TEST(Compressor, QuietSignalsPassUntouched) {
    effects::Compressor comp;
    comp.threshold.set(-10.0f);
    comp.knee.set(0.0f);
    comp.prepare(testSpec());
    EXPECT_NEAR(measureGainDb(comp, 1000.0, 0.05f), 0.0, 0.05);
}

TEST(Limiter, OutputNeverExceedsTheCeiling) {
    effects::Limiter limiter;
    limiter.ceiling.set(-3.0f);
    limiter.prepare(testSpec());
    auto buffer = makeSine(200.0, 2.0f, 0.5); // +6 dBFS, way over
    // Sharp transients on top.
    for (int i = 1000; i < buffer.numSamples(); i += 3001)
        buffer.channel(1)[i] = 4.0f;
    processInBlocks(limiter, buffer);
    const float ceiling = dsp::dbToGain(-3.0f);
    EXPECT_LE(peakAfter(buffer, 0), ceiling + 1e-6f);
    EXPECT_GT(peakAfter(buffer, buffer.numSamples() / 2), ceiling * 0.9f); // still loud
}

TEST(Limiter, SignalsBelowTheCeilingOnlyGetDelayed) {
    effects::Limiter limiter;
    limiter.ceiling.set(-1.0f);
    limiter.prepare(testSpec());
    const int delay = limiter.latencySamples();
    EXPECT_EQ(delay, 72); // 1.5 ms @ 48 kHz
    auto buffer = makeSine(440.0, 0.5f, 0.2);
    const auto original = makeSine(440.0, 0.5f, 0.2);
    processInBlocks(limiter, buffer);
    for (int i = delay; i < buffer.numSamples(); ++i)
        ASSERT_NEAR(buffer.channel(0)[i], original.channel(0)[i - delay], 1e-6f) << i;
}

TEST(Limiter, CatchesThePeakBeforeItArrives) {
    // Without look-ahead the first sample of a sudden peak would clip; here the
    // gain is already down so even the clamp safety net barely acts.
    effects::Limiter limiter;
    limiter.ceiling.set(-6.0f);
    limiter.prepare(testSpec(1));
    dsp::AudioBuffer buffer(1, 4800);
    for (int i = 2400; i < 4800; ++i)
        buffer.channel(0)[i] = 1.0f; // step from silence to 0 dBFS
    processInBlocks(limiter, buffer);
    const float ceiling = dsp::dbToGain(-6.0f);
    const int delay = limiter.latencySamples();
    for (int i = 2400 + delay; i < 2400 + delay + 50; ++i)
        EXPECT_NEAR(buffer.channel(0)[i], ceiling, 1e-3f) << i;
}
