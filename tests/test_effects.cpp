#include "signal_utils.hpp"

#include "eqx/effects/bass_boost.hpp"
#include "eqx/effects/bass_enhancer.hpp"
#include "eqx/effects/loudness.hpp"
#include "eqx/effects/surround.hpp"
#include "eqx/effects/sync_delay.hpp"
#include "eqx/effects/treble_enhancer.hpp"

#include <gtest/gtest.h>

using namespace eqx;
using namespace eqx::test;

// ---------------------------------------------------------------- Bass Boost

TEST(BassBoost, LiftsLowsAndLeavesMidsAlone) {
    effects::BassBoost boost;
    boost.gain.set(9.0f);
    boost.frequency.set(100.0f);
    boost.prepare(testSpec());

    EXPECT_NEAR(measureGainDb(boost, 20.0), 9.0, 0.6);
    EXPECT_NEAR(measureGainDb(boost, 4000.0), 0.0, 0.1);
}

TEST(BassBoost, ZeroGainIsTransparent) {
    effects::BassBoost boost;
    boost.gain.set(0.0f);
    boost.prepare(testSpec());
    for (double f : {30.0, 100.0, 1000.0, 10000.0})
        EXPECT_NEAR(measureGainDb(boost, f), 0.0, 0.05) << f;
}

TEST(BassBoost, ParametersAreDiscoverableById) {
    effects::BassBoost boost;
    EXPECT_EQ(boost.id(), "bass_boost");
    ASSERT_NE(boost.findParameter("gain"), nullptr);
    boost.findParameter("gain")->set(100.0f); // clamped to range
    EXPECT_FLOAT_EQ(boost.gain.get(), 18.0f);
    EXPECT_EQ(boost.findParameter("nope"), nullptr);
}

// ------------------------------------------------------------- Bass Enhancer

TEST(BassEnhancer, AddsHarmonicsToLowNotes) {
    effects::BassEnhancer enhancer;
    enhancer.frequency.set(100.0f);
    enhancer.drive.set(0.8f);
    enhancer.mix.set(0.8f);
    enhancer.prepare(testSpec());

    // A 50 Hz note: what a small speaker cannot play. The enhancer must add
    // harmonics above the cutoff, where the speaker does play.
    auto buffer = makeSine(50.0, 0.5f);
    processInBlocks(enhancer, buffer);
    const auto t = tail(buffer);

    const double fundamental = toneAmplitude(t.data, t.n, 50.0);
    const double third = toneAmplitude(t.data, t.n, 150.0);
    const double fourth = toneAmplitude(t.data, t.n, 200.0);
    EXPECT_GT(third / fundamental, 0.05); // > -26 dB, input had none
    EXPECT_GT(fourth / fundamental, 0.05);
}

TEST(BassEnhancer, LeavesHighFrequenciesUntouched) {
    effects::BassEnhancer enhancer;
    enhancer.drive.set(1.0f);
    enhancer.mix.set(1.0f);
    enhancer.prepare(testSpec());

    auto buffer = makeSine(3000.0, 0.5f);
    processInBlocks(enhancer, buffer);
    const auto t = tail(buffer);
    EXPECT_NEAR(toDb(rms(t.data, t.n) / (0.5 / std::sqrt(2.0))), 0.0, 0.1);
    EXPECT_LT(toneAmplitude(t.data, t.n, 6000.0), 1e-3);
}

// ----------------------------------------------------------- Treble Enhancer

TEST(TrebleEnhancer, AddsHarmonicsToHighNotes) {
    effects::TrebleEnhancer enhancer;
    enhancer.frequency.set(3000.0f);
    enhancer.drive.set(0.8f);
    enhancer.mix.set(0.8f);
    enhancer.prepare(testSpec());

    auto buffer = makeSine(5000.0, 0.5f);
    processInBlocks(enhancer, buffer);
    const auto t = tail(buffer);

    const double fundamental = toneAmplitude(t.data, t.n, 5000.0);
    EXPECT_GT(toneAmplitude(t.data, t.n, 10000.0) / fundamental, 0.02);
    EXPECT_GT(toneAmplitude(t.data, t.n, 15000.0) / fundamental, 0.01);
}

TEST(TrebleEnhancer, LeavesLowFrequenciesUntouched) {
    effects::TrebleEnhancer enhancer;
    enhancer.drive.set(1.0f);
    enhancer.mix.set(1.0f);
    enhancer.prepare(testSpec());
    EXPECT_NEAR(measureGainDb(enhancer, 200.0, 0.5f), 0.0, 0.1);
}

// ------------------------------------------------------------------ Loudness

TEST(Loudness, CompensationLiftsBassAndTrebleAtLowVolume) {
    effects::Loudness loudness;
    loudness.mode.set(effects::Loudness::Compensation);
    loudness.volume.set(-40.0f);
    loudness.prepare(testSpec());

    EXPECT_GT(measureGainDb(loudness, 30.0), 8.0);
    EXPECT_NEAR(measureGainDb(loudness, 1000.0), 0.0, 1.0);
    EXPECT_GT(measureGainDb(loudness, 18000.0), 3.0);
}

TEST(Loudness, CompensationIsFlatAtReferenceVolume) {
    effects::Loudness loudness;
    loudness.volume.set(0.0f);
    loudness.prepare(testSpec());
    for (double f : {30.0, 1000.0, 15000.0})
        EXPECT_NEAR(measureGainDb(loudness, f), 0.0, 0.05) << f;
}

TEST(Loudness, CompensationCurveGrowsAsVolumeDrops) {
    using L = effects::Loudness;
    EXPECT_FLOAT_EQ(L::compensationLowGainDb(0.0f, 1.0f), 0.0f);
    EXPECT_LT(L::compensationLowGainDb(-10.0f, 1.0f), L::compensationLowGainDb(-30.0f, 1.0f));
    EXPECT_LE(L::compensationLowGainDb(-60.0f, 1.0f), 15.0f);
    EXPECT_FLOAT_EQ(L::compensationHighGainDb(-30.0f, 0.0f), 0.0f);
}

TEST(Loudness, EqualizationRaisesQuietMaterial) {
    effects::Loudness loudness;
    loudness.mode.set(effects::Loudness::Equalization);
    loudness.maxGain.set(12.0f);
    loudness.prepare(testSpec());

    auto buffer = makeSine(1000.0, 0.01f, 8.0); // about -43 dBFS RMS
    processInBlocks(loudness, buffer);
    EXPECT_GT(loudness.currentLevelingGainDb(), 10.0f);

    const auto t = tail(buffer);
    EXPECT_GT(toDb(rms(t.data, t.n)), -34.0);
}

TEST(Loudness, EqualizationTamesLoudMaterialWithoutClipping) {
    effects::Loudness loudness;
    loudness.mode.set(effects::Loudness::Equalization);
    loudness.prepare(testSpec());

    auto buffer = makeSine(1000.0, 0.95f, 3.0);
    processInBlocks(loudness, buffer);
    EXPECT_LT(loudness.currentLevelingGainDb(), -6.0f);

    float peak = 0.0f;
    for (int i = 0; i < buffer.numSamples(); ++i)
        peak = std::max(peak, std::abs(buffer.channel(0)[i]));
    EXPECT_LT(peak, 1.0f);
}

TEST(Loudness, EqualizationDoesNotPumpUpSilence) {
    effects::Loudness loudness;
    loudness.mode.set(effects::Loudness::Equalization);
    loudness.prepare(testSpec());

    auto buffer = makeSine(1000.0, 0.0001f, 4.0); // -83 dBFS: noise floor
    processInBlocks(loudness, buffer);
    EXPECT_NEAR(loudness.currentLevelingGainDb(), 0.0f, 0.5f);
}

// ------------------------------------------------------------------ Surround

TEST(Surround, MonoContentPassesUnchanged) {
    effects::Surround surround;
    surround.width.set(2.0f);
    surround.depth.set(1.0f);
    surround.prepare(testSpec());

    auto buffer = makeSine(440.0, 0.5f);
    const auto original = makeSine(440.0, 0.5f);
    processInBlocks(surround, buffer);
    for (int i = 0; i < buffer.numSamples(); i += 97) {
        ASSERT_NEAR(buffer.channel(0)[i], original.channel(0)[i], 1e-6f);
        ASSERT_NEAR(buffer.channel(1)[i], original.channel(1)[i], 1e-6f);
    }
}

namespace {

dsp::AudioBuffer makeWideStereo() {
    auto buffer = makeSine(440.0, 0.4f);
    auto other = makeSine(660.0, 0.4f);
    for (int i = 0; i < buffer.numSamples(); ++i)
        buffer.channel(1)[i] = other.channel(1)[i];
    return buffer;
}

double sideRms(const dsp::AudioBuffer& b) {
    const int half = b.numSamples() / 2;
    double sum = 0.0;
    for (int i = half; i < b.numSamples(); ++i) {
        const double s = 0.5 * (b.channel(0)[i] - b.channel(1)[i]);
        sum += s * s;
    }
    return std::sqrt(sum / (b.numSamples() - half));
}

} // namespace

TEST(Surround, WidthControlsStereoImage) {
    const double originalSide = sideRms(makeWideStereo());

    effects::Surround narrow;
    narrow.width.set(0.0f);
    narrow.depth.set(0.0f);
    narrow.prepare(testSpec());
    auto collapsed = makeWideStereo();
    processInBlocks(narrow, collapsed);
    EXPECT_LT(sideRms(collapsed), 1e-4);

    effects::Surround wide;
    wide.width.set(2.0f);
    wide.depth.set(0.5f);
    wide.prepare(testSpec());
    auto widened = makeWideStereo();
    processInBlocks(wide, widened);
    EXPECT_GT(sideRms(widened), originalSide * 1.8);
}

TEST(Surround, NonStereoBlocksPassThrough) {
    effects::Surround surround;
    surround.prepare(testSpec(1));
    auto buffer = makeSine(440.0, 0.5f, 0.1, 1);
    const auto original = makeSine(440.0, 0.5f, 0.1, 1);
    processInBlocks(surround, buffer);
    for (int i = 0; i < buffer.numSamples(); ++i)
        ASSERT_EQ(buffer.channel(0)[i], original.channel(0)[i]);
}

// ---------------------------------------------------------------- Sync delay

namespace {

int firstNonZero(const dsp::AudioBuffer& b, int channel = 0) {
    for (int i = 0; i < b.numSamples(); ++i)
        if (std::abs(b.channel(channel)[i]) > 1e-3f)
            return i;
    return -1;
}

} // namespace

TEST(SyncDelay, ZeroDelayIsTransparent) {
    effects::SyncDelay delay;
    delay.prepare(testSpec());
    auto buffer = makeSine(440.0, 0.5f, 0.1);
    const auto original = makeSine(440.0, 0.5f, 0.1);
    processInBlocks(delay, buffer);
    for (int i = 0; i < buffer.numSamples(); ++i)
        ASSERT_EQ(buffer.channel(0)[i], original.channel(0)[i]);
}

TEST(SyncDelay, DelaysByTheRequestedTime) {
    effects::SyncDelay delay;
    delay.delay.set(25.0f); // 25 ms = 1200 samples at 48 kHz
    delay.prepare(testSpec());

    dsp::AudioBuffer impulse(2, 4800);
    impulse.channel(0)[100] = 1.0f;
    impulse.channel(1)[100] = 1.0f;
    processInBlocks(delay, impulse);
    EXPECT_EQ(firstNonZero(impulse, 0), 1300);
    EXPECT_EQ(firstNonZero(impulse, 1), 1300);
}

TEST(SyncDelay, ChangingTheDelayWhilePlayingDoesNotClick) {
    effects::SyncDelay delay;
    delay.prepare(testSpec());
    auto buffer = makeSine(200.0, 0.5f, 1.0);
    const auto all = buffer.block();
    for (int start = 0; start < all.numSamples(); start += kBlockSize) {
        if (start == 24000)
            delay.delay.set(300.0f); // jump while audio flows
        delay.process(all.slice(start, std::min(kBlockSize, all.numSamples() - start)));
    }
    // A 200 Hz, 0.5 sine moves at most ~0.013 per sample; a hard jump would be ~1.0.
    float maxStep = 0.0f;
    for (int i = 1; i < buffer.numSamples(); ++i)
        maxStep = std::max(maxStep, std::abs(buffer.channel(0)[i] - buffer.channel(0)[i - 1]));
    EXPECT_LT(maxStep, 0.05f);
}
