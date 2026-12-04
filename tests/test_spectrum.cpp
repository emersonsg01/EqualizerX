#include "signal_utils.hpp"

#include "eqx/dsp/spectrum.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using namespace eqx;
using namespace eqx::test;

TEST(Spectrum, SineShowsUpInItsBandAtTheRightLevel) {
    dsp::SpectrumTap tap;
    tap.prepare(48000.0);
    auto buffer = makeSine(1000.0, 0.5f, 0.2); // -6 dB of full scale
    tap.push(buffer.block());
    const auto snap = tap.analyze();
    ASSERT_EQ(snap.bandHz.size(), 31u);
    const auto peak = std::max_element(snap.bandDb.begin(), snap.bandDb.end()) - snap.bandDb.begin();
    EXPECT_NEAR(snap.bandHz[static_cast<std::size_t>(peak)], 1000.0f, 1.0f);
    EXPECT_NEAR(snap.bandDb[static_cast<std::size_t>(peak)], -6.02f, 0.5f);
    EXPECT_LT(snap.bandDb.front(), -60.0f); // 20 Hz: nothing there
    EXPECT_NEAR(snap.rmsDb, -9.03f, 0.1f);  // RMS of a 0.5 sine
    EXPECT_EQ(snap.wave.size(), 256u);
    EXPECT_NEAR(*std::max_element(snap.wave.begin(), snap.wave.end()), 0.5f, 0.01f);
}

TEST(Spectrum, FftRoundTrip) {
    std::vector<std::complex<double>> x(64);
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = std::sin(0.3 * static_cast<double>(i));
    auto y = x;
    dsp::fft(y, false);
    dsp::fft(y, true);
    for (std::size_t i = 0; i < x.size(); ++i)
        EXPECT_NEAR(y[i].real(), x[i].real(), 1e-9);
}
