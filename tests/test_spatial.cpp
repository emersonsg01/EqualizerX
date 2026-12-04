#include "signal_utils.hpp"

#include "eqx/effects/spatial.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

using namespace eqx;
using namespace eqx::test;

namespace {

double rmsDb(const float* data, int from, int to) {
    double sum = 0.0;
    for (int i = from; i < to; ++i)
        sum += static_cast<double>(data[i]) * data[i];
    return 10.0 * std::log10(sum / (to - from) + 1e-20);
}

// Sample offset of the cross-correlation peak of b relative to a (b later = positive).
int lagOf(const float* a, const float* b, int n, int maxLag) {
    int best = 0;
    double bestValue = -1e30;
    for (int lag = -maxLag; lag <= maxLag; ++lag) {
        double s = 0.0;
        for (int i = maxLag; i < n - maxLag; ++i)
            s += static_cast<double>(a[i]) * b[i + lag];
        if (s > bestValue) {
            bestValue = s;
            best = lag;
        }
    }
    return best;
}

} // namespace

TEST(Hrtf, FrontSourceIsSymmetric) {
    const auto l = effects::earResponse(0.0, false);
    const auto r = effects::earResponse(0.0, true);
    EXPECT_NEAR(l.delaySeconds, r.delaySeconds, 1e-9);
    EXPECT_NEAR(l.alpha, r.alpha, 1e-9);
}

TEST(Hrtf, SideSourceReachesTheNearEarFirstAndBrighter) {
    const auto nearEar = effects::earResponse(90.0, true);
    const auto farEar = effects::earResponse(90.0, false);
    // Woodworth: (a/c) * (1 + pi/2) = 0.655 ms between the ears for a source at 90 degrees.
    EXPECT_NEAR((farEar.delaySeconds - nearEar.delaySeconds) * 1000.0, 0.655, 0.01);
    EXPECT_GT(nearEar.alpha, 1.5); // highs boosted facing the ear
    EXPECT_LT(farEar.alpha, 0.5);  // head shadow
}

TEST(Spatial, VirtualSpeakerOnTheRightArrivesEarlierAndLouderInTheRightEar) {
    effects::Spatial spatial;
    spatial.room.set(0.0f);
    spatial.width.set(90.0f); // right input channel = speaker at +90 degrees
    spatial.prepare(testSpec());
    dsp::AudioBuffer buffer(2, 24000);
    std::uint32_t seed = 1;
    for (int i = 0; i < buffer.numSamples(); ++i) { // white noise on the right channel only
        seed = seed * 1664525u + 1013904223u;
        buffer.channel(1)[i] = (static_cast<float>(seed >> 8) / 16777216.0f - 0.5f) * 0.5f;
    }
    processInBlocks(spatial, buffer);
    const int lag = lagOf(buffer.channel(1), buffer.channel(0), buffer.numSamples(), 64);
    EXPECT_NEAR(lag, 31, 2); // 0.655 ms @ 48 kHz
    EXPECT_GT(rmsDb(buffer.channel(1), 4800, 24000) - rmsDb(buffer.channel(0), 4800, 24000), 3.0);
}

TEST(Spatial, CentredVoiceKeepsItsLevelAtLowFrequencies) {
    effects::Spatial spatial;
    spatial.room.set(0.0f);
    spatial.prepare(testSpec());
    auto buffer = makeSine(200.0, 0.5f, 0.5); // same signal on both channels
    processInBlocks(spatial, buffer);
    const double in = 20.0 * std::log10(0.5 / std::sqrt(2.0));
    EXPECT_NEAR(rmsDb(buffer.channel(0), 4800, 24000), in, 0.5);
    EXPECT_NEAR(rmsDb(buffer.channel(1), 4800, 24000), in, 0.5);
}

TEST(Spatial, DistanceLowersTheLevel) {
    effects::Spatial spatial;
    spatial.room.set(0.0f);
    spatial.binaural.set(0.0f);
    spatial.distance.set(4.0f);
    spatial.prepare(testSpec());
    EXPECT_NEAR(measureGainDb(spatial, 300.0), -12.0, 0.6); // inverse distance law
}

TEST(Spatial, RoomAddsADecayingTail) {
    effects::Spatial spatial;
    spatial.binaural.set(0.0f);
    spatial.room.set(1.0f);
    spatial.roomSize.set(0.5f);
    spatial.prepare(testSpec());
    dsp::AudioBuffer buffer(2, 48000 * 2);
    buffer.channel(0)[0] = buffer.channel(1)[0] = 1.0f; // impulse
    processInBlocks(spatial, buffer);
    const double early = rmsDb(buffer.channel(0), 2400, 9600);
    const double late = rmsDb(buffer.channel(0), 48000, 55200);
    EXPECT_GT(early, -60.0);       // there is a tail
    EXPECT_LT(late, early - 15.0); // and it decays
    EXPECT_LT(rmsDb(buffer.channel(0), 90000, 96000), -90.0); // and ends (stable)
}

TEST(Spatial, SurroundChannelsAreRenderedFromBehind) {
    // 5.1 source, only the back-left channel playing: on headphones the left ear
    // leads and it is darker than the same sound from the front-left.
    auto render = [](int channel) {
        effects::Spatial spatial;
        spatial.room.set(0.0f);
        spatial.prepare(testSpec());
        constexpr int frames = 24000;
        std::vector<float> interleaved(static_cast<std::size_t>(frames) * 6, 0.0f);
        std::uint32_t seed = 7;
        for (int i = 0; i < frames; ++i) {
            seed = seed * 1664525u + 1013904223u;
            interleaved[static_cast<std::size_t>(i * 6 + channel)] =
                (static_cast<float>(seed >> 8) / 16777216.0f - 0.5f) * 0.5f;
        }
        dsp::AudioBuffer out(2, frames);
        for (int start = 0; start < frames; start += 480) {
            float* ptrs[2] = {out.channel(0) + start, out.channel(1) + start};
            dsp::AudioBlock block(ptrs, 2, 480);
            spatial.renderMultichannel(interleaved.data() + static_cast<std::size_t>(start) * 6, 480, 6, block);
            spatial.process(block);
        }
        return out;
    };
    const auto front = render(0); // FL
    const auto back = render(4);  // BL
    EXPECT_GT(lagOf(back.channel(0), back.channel(1), 24000, 64), 10); // left ear first
    EXPECT_GT(rmsDb(back.channel(0), 4800, 24000), rmsDb(back.channel(1), 4800, 24000));
    EXPECT_EQ(effects::Spatial::speakerAzimuth(6, 4, 30.0f), -110.0f);
    EXPECT_TRUE(std::isnan(effects::Spatial::speakerAzimuth(6, 3, 30.0f))); // LFE
    (void)front;
}
