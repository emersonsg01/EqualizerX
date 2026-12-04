#include "signal_utils.hpp"

#include "eqx/dsp/channel_mapper.hpp"
#include "eqx/dsp/resampler.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

using eqx::dsp::ChannelMapper;
using eqx::dsp::Resampler;

namespace {

struct Converted {
    std::vector<float> samples; // mono
    double rate;
};

// Streams a mono sine through the resampler in blocks, like the engine does.
Converted convert(double inRate, double outRate, double freq, float amplitude = 0.5f,
                  double seconds = 1.0, int block = 480) {
    Resampler r;
    r.prepare(1, inRate, outRate, block);
    const int total = static_cast<int>(seconds * outRate);
    std::vector<float> out(static_cast<std::size_t>(total));
    std::vector<float> in;
    double phase = 0.0;
    const double inc = 2.0 * eqx::dsp::kPi * freq / inRate;
    for (int done = 0; done < total; done += block) {
        const int n = std::min(block, total - done);
        const int need = r.inputFramesNeeded(n);
        in.resize(static_cast<std::size_t>(need));
        for (auto& s : in) {
            s = amplitude * static_cast<float>(std::sin(phase));
            phase += inc;
        }
        r.process(in.data(), need, &out[static_cast<std::size_t>(done)], n);
    }
    return {out, outRate};
}

// Amplitude of `freq` over the second half (integer cycles chosen by the tests).
double amplitudeAt(const Converted& c, double freq) {
    const int half = static_cast<int>(c.samples.size() / 2);
    const int n = static_cast<int>(c.samples.size()) - half;
    const double w = 2.0 * eqx::dsp::kPi * freq / c.rate;
    double re = 0, im = 0;
    for (int i = 0; i < n; ++i) {
        re += c.samples[static_cast<std::size_t>(half + i)] * std::cos(w * i);
        im += c.samples[static_cast<std::size_t>(half + i)] * std::sin(w * i);
    }
    return 2.0 * std::sqrt(re * re + im * im) / n;
}

double rmsTail(const Converted& c) {
    const int half = static_cast<int>(c.samples.size() / 2);
    return eqx::test::rms(&c.samples[static_cast<std::size_t>(half)],
                          static_cast<int>(c.samples.size()) - half);
}

} // namespace

class ResamplerRates : public ::testing::TestWithParam<std::pair<double, double>> {};

TEST_P(ResamplerRates, PreservesToneFrequencyAndLevel) {
    const auto [in, out] = GetParam();
    const auto c = convert(in, out, 1000.0);
    // Same frequency at the new rate, level within 0.05 dB
    EXPECT_NEAR(eqx::test::toDb(amplitudeAt(c, 1000.0) / 0.5), 0.0, 0.05);
    // Everything that is not the 1 kHz tone (aliasing, imaging, noise) is very low.
    const double tone = amplitudeAt(c, 1000.0) / std::sqrt(2.0);
    const double residual = std::sqrt(std::max(0.0, rmsTail(c) * rmsTail(c) - tone * tone));
    EXPECT_LT(eqx::test::toDb(residual / tone), -80.0) << in << " -> " << out;
}

INSTANTIATE_TEST_SUITE_P(CommonRates, ResamplerRates,
                         ::testing::Values(std::pair{48000.0, 44100.0}, std::pair{44100.0, 48000.0},
                                           std::pair{48000.0, 96000.0}, std::pair{96000.0, 48000.0},
                                           std::pair{48000.0, 48000.0}, std::pair{44100.0, 192000.0}));

TEST(Resampler, FlatPassbandUpTo18kHz) {
    for (double f : {100.0, 5000.0, 12000.0, 18000.0}) {
        const auto c = convert(48000.0, 44100.0, f);
        EXPECT_NEAR(eqx::test::toDb(amplitudeAt(c, f) / 0.5), 0.0, 0.3) << f << " Hz";
    }
}

TEST(Resampler, RejectsContentAboveTheNewNyquist) {
    // 23 kHz exists at 48 kHz but not at 44.1 kHz: it must not fold back as an alias.
    const auto c = convert(48000.0, 44100.0, 23000.0);
    EXPECT_LT(eqx::test::toDb(rmsTail(c) / (0.5 / std::sqrt(2.0))), -70.0);
}

TEST(Resampler, RateAdjustChangesConsumption) {
    Resampler r;
    r.prepare(2, 48000.0, 48000.0, 480);
    std::vector<float> in(4000 * 2, 0.0f), out(480 * 2);
    // The first call also fills the kernel's look-ahead; measure after it.
    r.process(in.data(), r.inputFramesNeeded(480), out.data(), 480);
    long nominal = 0, faster = 0;
    for (int i = 0; i < 100; ++i) {
        const int need = r.inputFramesNeeded(480);
        nominal += need;
        r.process(in.data(), need, out.data(), 480);
    }
    r.setRateAdjust(1.001);
    for (int i = 0; i < 100; ++i) {
        const int need = r.inputFramesNeeded(480);
        faster += need;
        r.process(in.data(), need, out.data(), 480);
    }
    EXPECT_NEAR(nominal, 48000, 40);
    EXPECT_NEAR(faster - nominal, 48, 3); // +0.1 % of 48000 frames
}

TEST(ChannelMapper, StereoToMonoAverages) {
    ChannelMapper m;
    m.configure(2, 1);
    EXPECT_FLOAT_EQ(m.gain(0, 0), 0.5f);
    EXPECT_FLOAT_EQ(m.gain(0, 1), 0.5f);
}

TEST(ChannelMapper, MonoFeedsEverySpeakerExceptLfe) {
    ChannelMapper m;
    m.configure(1, 6);
    for (int d : {0, 1, 2, 4, 5})
        EXPECT_FLOAT_EQ(m.gain(d, 0), 1.0f) << d;
    EXPECT_FLOAT_EQ(m.gain(3, 0), 0.0f); // LFE
}

TEST(ChannelMapper, StereoToSurroundKeepsFrontsAndFillsTheRest) {
    ChannelMapper m;
    m.configure(2, 6); // FL FR FC LFE BL BR
    EXPECT_FLOAT_EQ(m.gain(0, 0), 1.0f);
    EXPECT_FLOAT_EQ(m.gain(0, 1), 0.0f);
    EXPECT_FLOAT_EQ(m.gain(1, 1), 1.0f);
    EXPECT_GT(m.gain(2, 0), 0.0f);  // centre from both
    EXPECT_FLOAT_EQ(m.gain(3, 0), 0.0f); // LFE silent
    EXPECT_GT(m.gain(4, 0), 0.0f);  // back left from left
    EXPECT_FLOAT_EQ(m.gain(4, 1), 0.0f);
}

TEST(ChannelMapper, SurroundToStereoUsesItuDownmix) {
    ChannelMapper m;
    m.configure(6, 2);
    EXPECT_FLOAT_EQ(m.gain(0, 0), 1.0f);              // FL -> L
    EXPECT_NEAR(m.gain(0, 2), 0.7071f, 1e-4f);        // FC -> L at -3 dB
    EXPECT_FLOAT_EQ(m.gain(0, 3), 0.0f);              // LFE dropped
    EXPECT_NEAR(m.gain(0, 4), 0.7071f, 1e-4f);        // BL -> L at -3 dB
    EXPECT_FLOAT_EQ(m.gain(0, 5), 0.0f);              // BR not in L
}

TEST(ChannelMapper, AppliesMatrixToAudio) {
    ChannelMapper m;
    m.configure(2, 1);
    const float interleaved[] = {1.0f, 0.0f, 0.5f, 0.5f};
    eqx::dsp::AudioBuffer out(1, 2);
    m.apply(interleaved, 2, out.block());
    EXPECT_FLOAT_EQ(out.channel(0)[0], 0.5f);
    EXPECT_FLOAT_EQ(out.channel(0)[1], 0.5f);
}
