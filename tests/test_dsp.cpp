#include "signal_utils.hpp"

#include "eqx/dsp/biquad.hpp"
#include "eqx/dsp/processor.hpp"
#include "eqx/dsp/smoothed_value.hpp"

#include <gtest/gtest.h>

using eqx::dsp::BiquadCoefficients;
using eqx::test::kSampleRate;

TEST(Biquad, LowPassPassesDcAndRejectsHighs) {
    const auto c = BiquadCoefficients::lowPass(kSampleRate, 1000.0, eqx::dsp::kButterworthQ);
    EXPECT_NEAR(c.magnitudeDbAt(10.0, kSampleRate), 0.0, 0.01);
    EXPECT_NEAR(c.magnitudeDbAt(1000.0, kSampleRate), -3.01, 0.05);
    EXPECT_LT(c.magnitudeDbAt(10000.0, kSampleRate), -35.0);
}

TEST(Biquad, PeakingHitsGainAtCenter) {
    const auto c = BiquadCoefficients::peaking(kSampleRate, 1000.0, 1.0, 6.0);
    EXPECT_NEAR(c.magnitudeDbAt(1000.0, kSampleRate), 6.0, 0.01);
    EXPECT_NEAR(c.magnitudeDbAt(20.0, kSampleRate), 0.0, 0.1);
}

TEST(Biquad, ShelvesReachTheirGain) {
    const auto low = BiquadCoefficients::lowShelf(kSampleRate, 100.0, 0.707, 9.0);
    EXPECT_NEAR(low.magnitudeDbAt(10.0, kSampleRate), 9.0, 0.2);
    EXPECT_NEAR(low.magnitudeDbAt(5000.0, kSampleRate), 0.0, 0.05);

    const auto high = BiquadCoefficients::highShelf(kSampleRate, 8000.0, 0.707, -6.0);
    EXPECT_NEAR(high.magnitudeDbAt(22000.0, kSampleRate), -6.0, 0.3);
    EXPECT_NEAR(high.magnitudeDbAt(100.0, kSampleRate), 0.0, 0.05);
}

TEST(Biquad, AllPassIsFlat) {
    const auto c = BiquadCoefficients::allPass(kSampleRate, 500.0, eqx::dsp::kButterworthQ);
    for (double f : {20.0, 200.0, 500.0, 2000.0, 15000.0})
        EXPECT_NEAR(c.magnitudeDbAt(f, kSampleRate), 0.0, 1e-6) << f;
}

TEST(Biquad, TimeDomainMatchesFrequencyResponse) {
    eqx::dsp::Biquad filter;
    const auto c = BiquadCoefficients::peaking(kSampleRate, 1000.0, 1.0, -12.0);
    filter.setCoefficients(c);

    auto buffer = eqx::test::makeSine(1000.0, 0.5f, 1.0, 1);
    float* data = buffer.channel(0);
    for (int i = 0; i < buffer.numSamples(); ++i)
        data[i] = filter.process(data[i]);

    const auto t = eqx::test::tail(buffer);
    EXPECT_NEAR(eqx::test::toDb(eqx::test::rms(t.data, t.n) / (0.5 / std::sqrt(2.0))), -12.0, 0.05);
}

TEST(SmoothedValue, RampsLinearlyToTarget) {
    eqx::dsp::SmoothedValue v;
    v.reset(1000.0, 0.01, 0.0f); // 10-sample ramp
    v.setTarget(1.0f);
    EXPECT_TRUE(v.isSmoothing());
    EXPECT_NEAR(v.skip(5), 0.5f, 1e-6);
    EXPECT_NEAR(v.skip(100), 1.0f, 1e-6);
    EXPECT_FALSE(v.isSmoothing());
}

namespace {

class Invert final : public eqx::dsp::Processor {
public:
    std::string_view id() const noexcept override { return "invert"; }

protected:
    void processBlock(eqx::dsp::AudioBlock& block) noexcept override {
        for (int c = 0; c < block.numChannels(); ++c)
            for (int i = 0; i < block.numSamples(); ++i)
                block.channel(c)[i] = -block.channel(c)[i];
    }
};

} // namespace

TEST(Processor, BypassedProcessorLeavesAudioUntouched) {
    Invert p;
    p.setBypassed(true);
    p.prepare(eqx::test::testSpec());

    auto buffer = eqx::test::makeSine(440.0, 0.5f, 0.1);
    const auto original = eqx::test::makeSine(440.0, 0.5f, 0.1);
    eqx::test::processInBlocks(p, buffer);
    for (int i = 0; i < buffer.numSamples(); ++i)
        ASSERT_EQ(buffer.channel(0)[i], original.channel(0)[i]);
}

TEST(Processor, BypassToggleCrossfadesWithoutJumps) {
    Invert p;
    p.prepare(eqx::test::testSpec());
    p.setBypassed(true); // takes effect on the next block, fading out

    auto buffer = eqx::test::makeSine(100.0, 0.5f, 0.05);
    eqx::test::processInBlocks(p, buffer);

    // Max sample-to-sample step of a 100 Hz, 0.5 sine is ~0.0065; a hard switch
    // between -x and x would jump by up to 1.0.
    const float* d = buffer.channel(0);
    float maxStep = 0.0f;
    for (int i = 1; i < buffer.numSamples(); ++i)
        maxStep = std::max(maxStep, std::abs(d[i] - d[i - 1]));
    EXPECT_LT(maxStep, 0.02f);
}

TEST(Processor, SplitsBlocksLargerThanMaxBlockSize) {
    Invert p;
    p.prepare({kSampleRate, 64, 2});
    auto buffer = eqx::test::makeSine(440.0, 0.5f, 0.01);
    const auto original = eqx::test::makeSine(440.0, 0.5f, 0.01);
    p.process(buffer.block()); // 480 samples > 64
    for (int i = 0; i < buffer.numSamples(); ++i)
        ASSERT_EQ(buffer.channel(1)[i], -original.channel(1)[i]);
}
