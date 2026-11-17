#include "signal_utils.hpp"

#include "eqx/effects/crossover.hpp"

#include <gtest/gtest.h>

#include <vector>

using namespace eqx;
using namespace eqx::test;

namespace {

struct Split {
    std::vector<dsp::AudioBuffer> bands;
};

Split runCrossover(effects::Crossover& crossover, double freq, float amplitude = 0.5f) {
    crossover.reset();
    auto input = makeSine(freq, amplitude);

    Split result;
    const int bands = crossover.numBands();
    for (int b = 0; b < bands; ++b)
        result.bands.emplace_back(input.numChannels(), input.numSamples());

    std::vector<dsp::AudioBlock> outputs;
    const dsp::AudioBlock in = input.block();
    for (int start = 0; start < in.numSamples(); start += kBlockSize) {
        const int len = std::min(kBlockSize, in.numSamples() - start);
        outputs.clear();
        for (auto& band : result.bands)
            outputs.push_back(band.block().slice(start, len));
        crossover.process(in.slice(start, len), outputs);
    }
    return result;
}

double bandGainDb(const Split& split, int band, float amplitude = 0.5f) {
    const auto t = tail(split.bands[static_cast<std::size_t>(band)]);
    return toDb(rms(t.data, t.n) / (amplitude / std::sqrt(2.0)));
}

double sumGainDb(const Split& split, float amplitude = 0.5f) {
    const auto& first = split.bands.front();
    const int half = first.numSamples() / 2;
    const int n = first.numSamples() - half;
    std::vector<float> sum(static_cast<std::size_t>(n), 0.0f);
    for (const auto& band : split.bands)
        for (int i = 0; i < n; ++i)
            sum[static_cast<std::size_t>(i)] += band.channel(0)[half + i];
    return toDb(rms(sum.data(), n) / (amplitude / std::sqrt(2.0)));
}

} // namespace

class CrossoverBands : public ::testing::TestWithParam<int> {};

TEST_P(CrossoverBands, SumOfBandsIsFlat) {
    effects::Crossover crossover;
    crossover.bands.set(static_cast<float>(GetParam()));
    crossover.frequency1.set(150.0f);
    crossover.frequency2.set(1500.0f);
    crossover.frequency3.set(6000.0f);
    crossover.prepare(testSpec());

    for (double f : {40.0, 150.0, 400.0, 1500.0, 3000.0, 6000.0, 12000.0}) {
        const auto split = runCrossover(crossover, f);
        ASSERT_EQ(static_cast<int>(split.bands.size()), GetParam());
        EXPECT_NEAR(sumGainDb(split), 0.0, 0.05) << GetParam() << " bands @ " << f << " Hz";
    }
}

INSTANTIATE_TEST_SUITE_P(TwoToFour, CrossoverBands, ::testing::Values(2, 3, 4));

TEST(Crossover, TwoWaySplitsAtCrossoverFrequency) {
    effects::Crossover crossover;
    crossover.frequency1.set(200.0f);
    crossover.prepare(testSpec());

    // Linkwitz-Riley: both bands are -6 dB at the crossover point.
    const auto atCrossover = runCrossover(crossover, 200.0);
    EXPECT_NEAR(bandGainDb(atCrossover, 0), -6.02, 0.15);
    EXPECT_NEAR(bandGainDb(atCrossover, 1), -6.02, 0.15);

    // 24 dB/oct: two octaves away the other band is about -48 dB.
    const auto low = runCrossover(crossover, 50.0);
    EXPECT_NEAR(bandGainDb(low, 0), 0.0, 0.1);
    EXPECT_LT(bandGainDb(low, 1), -40.0);

    const auto high = runCrossover(crossover, 800.0);
    EXPECT_LT(bandGainDb(high, 0), -40.0);
    EXPECT_NEAR(bandGainDb(high, 1), 0.0, 0.1);
}

TEST(Crossover, ThreeWayRoutesMidBand) {
    effects::Crossover crossover;
    crossover.bands.set(3.0f);
    crossover.frequency1.set(100.0f);
    crossover.frequency2.set(3000.0f);
    crossover.prepare(testSpec());

    const auto mid = runCrossover(crossover, 600.0);
    EXPECT_LT(bandGainDb(mid, 0), -30.0);
    EXPECT_NEAR(bandGainDb(mid, 1), 0.0, 0.5);
    EXPECT_LT(bandGainDb(mid, 2), -30.0);
}

TEST(Crossover, UnsortedFrequenciesAreOrdered) {
    effects::Crossover crossover;
    crossover.bands.set(3.0f);
    crossover.frequency1.set(4000.0f);
    crossover.frequency2.set(250.0f);
    crossover.prepare(testSpec());

    EXPECT_FLOAT_EQ(crossover.splitFrequency(0), 250.0f);
    EXPECT_FLOAT_EQ(crossover.splitFrequency(1), 4000.0f);
}

TEST(Crossover, OutputZeroMayAliasInput) {
    effects::Crossover crossover;
    crossover.frequency1.set(200.0f);
    crossover.prepare(testSpec());

    auto buffer = makeSine(50.0, 0.5f);
    dsp::AudioBuffer high(2, buffer.numSamples());
    const dsp::AudioBlock outputs[] = {buffer.block(), high.block()};
    crossover.process(buffer.block(), outputs);

    const auto t = tail(buffer);
    EXPECT_NEAR(toDb(rms(t.data, t.n) / (0.5 / std::sqrt(2.0))), 0.0, 0.1);
}
