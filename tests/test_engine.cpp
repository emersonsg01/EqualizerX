#include "signal_utils.hpp"

#include "eqx/audio/audio_engine.hpp"
#include "eqx/audio/device_chain.hpp"
#include "eqx/audio/level_meter.hpp"
#include "eqx/audio/spsc_ring_buffer.hpp"
#include "eqx/effects/equalizer.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <thread>

using namespace std::chrono_literals;
using namespace eqx;
using namespace eqx::test;

// ----------------------------------------------------------------- Ring buffer

TEST(SpscRingBuffer, WrapsAroundAndPreservesOrder) {
    audio::SpscRingBuffer ring;
    ring.reset(8);
    ASSERT_EQ(ring.capacity(), 8u);

    float out[8];
    for (int round = 0; round < 5; ++round) {
        const float in[5] = {1.0f * round, 2, 3, 4, 5};
        ASSERT_EQ(ring.write(in, 5), 5u);
        ASSERT_EQ(ring.read(out, 5), 5u);
        for (int i = 0; i < 5; ++i)
            ASSERT_EQ(out[i], in[i]);
    }
}

TEST(SpscRingBuffer, WriteStopsWhenFull) {
    audio::SpscRingBuffer ring;
    ring.reset(4);
    const float in[6] = {1, 2, 3, 4, 5, 6};
    EXPECT_EQ(ring.write(in, 6), 4u);
    EXPECT_EQ(ring.availableToWrite(), 0u);
    EXPECT_EQ(ring.skip(2), 2u);
    EXPECT_EQ(ring.availableToRead(), 2u);
}

TEST(SpscRingBuffer, ConcurrentProducerConsumerKeepsEverySample) {
    audio::SpscRingBuffer ring;
    ring.reset(1024);
    constexpr int kTotal = 200000;

    std::thread producer([&] {
        float next = 0.0f;
        while (next < kTotal) {
            float chunk[64];
            int n = 0;
            while (n < 64 && next + static_cast<float>(n) < kTotal) {
                chunk[n] = next + static_cast<float>(n);
                ++n;
            }
            const auto written = ring.write(chunk, static_cast<std::size_t>(n));
            next += static_cast<float>(written);
        }
    });

    float expected = 0.0f;
    bool ordered = true;
    while (expected < kTotal) {
        float chunk[100];
        const auto n = ring.read(chunk, 100);
        for (std::size_t i = 0; i < n; ++i) {
            ordered = ordered && chunk[i] == expected;
            expected += 1.0f;
        }
    }
    producer.join();
    EXPECT_TRUE(ordered);
}

// ---------------------------------------------------------------------- Meter

TEST(LevelMeter, ReportsPeakAndFallsBack) {
    audio::LevelMeter meter;
    meter.prepare(kSampleRate, 2);
    auto loud = makeSine(1000.0, 0.5f, 0.1);
    meter.process(loud.block());
    EXPECT_NEAR(meter.peakDb(0), -6.02f, 0.05f);

    dsp::AudioBuffer silence(2, 48000); // 1 s -> falls 20 dB
    meter.process(silence.block());
    EXPECT_NEAR(meter.peakDb(1), -26.0f, 0.5f);
}

// ------------------------------------------------------------------ Equalizer

TEST(Equalizer, FlatIsTransparent) {
    effects::Equalizer eq;
    eq.prepare(testSpec());
    for (double f : {30.0, 250.0, 1000.0, 8000.0, 16000.0})
        EXPECT_NEAR(measureGainDb(eq, f), 0.0, 0.01) << f;
}

TEST(Equalizer, HasSixteenBandsWithFivePlusPreampParameters) {
    effects::Equalizer eq;
    EXPECT_EQ(eq.parameters().size(), 1u + 16u * 5u);
    ASSERT_NE(eq.findParameter("band16.gain"), nullptr);
    EXPECT_NEAR(effects::Equalizer::defaultFrequency(0), 25.0f, 0.01f);
    EXPECT_NEAR(effects::Equalizer::defaultFrequency(15), 18000.0f, 1.0f);
}

TEST(Equalizer, BandGainAppliesAtItsFrequency) {
    effects::Equalizer eq;
    eq.band(8).frequency.set(1000.0f);
    eq.band(8).gain.set(9.0f);
    eq.prepare(testSpec());

    EXPECT_NEAR(measureGainDb(eq, 1000.0), 9.0, 0.3);
    EXPECT_NEAR(eq.magnitudeDbAt(1000.0), 9.0, 0.3);
    EXPECT_NEAR(measureGainDb(eq, 30.0), 0.0, 0.1);
}

TEST(Equalizer, PreampAndFilterTypes) {
    effects::Equalizer eq;
    eq.preamp.set(-6.0f);
    eq.band(0).type.set(static_cast<float>(effects::Equalizer::FilterType::HighPass));
    eq.band(0).frequency.set(200.0f);
    eq.prepare(testSpec());

    EXPECT_NEAR(measureGainDb(eq, 2000.0), -6.0, 0.1);
    EXPECT_LT(measureGainDb(eq, 40.0), -30.0);
}

TEST(Equalizer, DisabledBandIsIgnored) {
    effects::Equalizer eq;
    eq.band(8).frequency.set(1000.0f);
    eq.band(8).gain.set(12.0f);
    eq.band(8).enabled.set(0.0f);
    eq.prepare(testSpec());
    EXPECT_NEAR(measureGainDb(eq, 1000.0), 0.0, 0.01);
}

// --------------------------------------------------------------- Device chain

TEST(DeviceChain, DefaultChainIsTransparent) {
    audio::DeviceChain chain;
    chain.prepare(testSpec());
    auto buffer = makeSine(1000.0, 0.5f);
    const auto original = makeSine(1000.0, 0.5f);
    chain.process(buffer.block());
    for (int i = 0; i < buffer.numSamples(); i += 101)
        ASSERT_NEAR(buffer.channel(0)[i], original.channel(0)[i], 1e-5f);
}

TEST(DeviceChain, ParametersAreAddressableByPath) {
    audio::DeviceChain chain;
    std::string error;

    EXPECT_TRUE(chain.setParameter("eq.band3.gain", 4.5f, error));
    EXPECT_FLOAT_EQ(*chain.getParameter("eq.band3.gain"), 4.5f);

    EXPECT_FLOAT_EQ(*chain.getParameter("bass_boost.enabled"), 0.0f);
    EXPECT_TRUE(chain.setParameter("bass_boost.enabled", 1.0f, error));
    EXPECT_FALSE(chain.bassBoost.isBypassed());

    EXPECT_FALSE(chain.setParameter("nope.gain", 1.0f, error));
    EXPECT_FALSE(chain.setParameter("eq.band99.gain", 1.0f, error));
    EXPECT_FALSE(chain.setParameter("eq", 1.0f, error));
    EXPECT_FALSE(error.empty());
}

TEST(DeviceChain, MuteSilencesOutput) {
    audio::DeviceChain chain;
    std::string error;
    ASSERT_TRUE(chain.setParameter("output.mute", 1.0f, error));
    chain.prepare(testSpec());
    auto buffer = makeSine(1000.0, 0.5f);
    chain.process(buffer.block());
    const auto t = tail(buffer);
    EXPECT_LT(rms(t.data, t.n), 1e-6);
}

// --------------------------------------------------------------------- Engine

namespace {

// Waits until every output has rendered at least `frames` frames.
bool waitForFrames(audio::AudioEngine& engine, std::uint64_t frames) {
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (std::chrono::steady_clock::now() < deadline) {
        const auto status = engine.routeStatus();
        bool done = status.active && !status.outputs.empty();
        for (const auto& o : status.outputs)
            done = done && o.frames >= frames;
        if (done)
            return true;
        std::this_thread::sleep_for(20ms);
    }
    return false;
}

} // namespace

TEST(AudioEngine, ListsBackendDevices) {
    audio::AudioEngine engine(backends::createNullBackend());
    EXPECT_EQ(engine.backendName(), "null");
    EXPECT_EQ(engine.devices().size(), 6u);
}

TEST(AudioEngine, PlaysToneOnSeveralOutputsWithIndependentProcessing) {
    audio::AudioEngine engine(backends::createNullBackend());
    std::string error;
    ASSERT_TRUE(engine.setParameter("Output B", "output.gain", -20.0f, error)) << error;
    ASSERT_TRUE(engine.startRoute("tone:1000", {"default", "null:render:1"}, error)) << error;
    ASSERT_TRUE(waitForFrames(engine, 24000));

    const auto status = engine.routeStatus();
    ASSERT_EQ(status.outputs.size(), 2u);
    EXPECT_NEAR(status.outputs[0].peakDb[0], -12.0f, 0.5f); // tone at -12 dBFS
    EXPECT_NEAR(status.outputs[1].peakDb[0], -32.0f, 0.5f); // same tone, -20 dB on this device only
    engine.stopRoute();
    EXPECT_FALSE(engine.routeStatus().active);
}

TEST(AudioEngine, RoutesCaptureToOutputsWithoutDropouts) {
    audio::AudioEngine engine(backends::createNullBackend());
    std::string error;
    ASSERT_TRUE(engine.startRoute("capture:default", {"0", "1"}, error)) << error;
    ASSERT_TRUE(waitForFrames(engine, 96000)); // 2 s: lets the adaptive buffer settle

    // Timer jitter may cost a few underruns while the buffer adapts; after that the
    // stream must be (nearly) stable. The null devices run on the default Windows
    // timer (~15.6 ms resolution), far rougher than real event-driven WASAPI streams,
    // so one stray dropout under parallel test load is tolerated.
    const auto settled = engine.routeStatus();
    std::this_thread::sleep_for(1500ms);
    const auto later = engine.routeStatus();
    for (std::size_t i = 0; i < later.outputs.size(); ++i) {
        const auto& o = later.outputs[i];
        EXPECT_NEAR(o.peakDb[0], -6.0f, 0.5f) << o.deviceName; // capture sine at -6 dBFS
        EXPECT_LE(o.underruns, 8u) << o.deviceName;
        EXPECT_LE(o.underruns - settled.outputs[i].underruns, 1u) << o.deviceName << " still dropping";
        EXPECT_EQ(o.overruns, 0u) << o.deviceName;
        EXPECT_GT(o.bufferMs, 0.0);
        EXPECT_LE(o.bufferMs, 50.0 + 25.0);
    }
}

TEST(AudioEngine, ParameterChangesApplyWhileRunning) {
    audio::AudioEngine engine(backends::createNullBackend());
    std::string error;
    ASSERT_TRUE(engine.startRoute("tone:1000", {"0"}, error)) << error;
    ASSERT_TRUE(waitForFrames(engine, 4800));

    ASSERT_TRUE(engine.setParameter("0", "output.mute", 1.0f, error)) << error;
    std::this_thread::sleep_for(1500ms); // meter falls 20 dB/s from -12 dBFS
    EXPECT_LT(engine.routeStatus().outputs[0].peakDb[0], -35.0f);
}

TEST(AudioEngine, RejectsFeedbackLoop) {
    audio::AudioEngine engine(backends::createNullBackend());
    std::string error;
    EXPECT_FALSE(engine.startRoute("loopback:null:render:0", {"null:render:0"}, error));
    EXPECT_NE(error.find("realimentacao"), std::string::npos) << error;
    EXPECT_FALSE(engine.routeStatus().active);
}

TEST(AudioEngine, FeedsDevicesWithDifferentRatesAndLayoutsAtOnce) {
    audio::AudioEngine engine(backends::createNullBackend());
    std::string error;
    // 48 kHz stereo source -> 48 kHz stereo, 44.1 kHz stereo and 96 kHz 5.1 simultaneously.
    ASSERT_TRUE(engine.startRoute("capture:default", {"null:render:0", "null:render:2", "null:render:3"},
                                  error))
        << error;
    ASSERT_TRUE(waitForFrames(engine, 88200)); // >= 1 s on the slowest device

    const auto status = engine.routeStatus();
    ASSERT_EQ(status.outputs.size(), 3u);
    for (const auto& o : status.outputs) {
        EXPECT_DOUBLE_EQ(o.sourceRate, 48000.0) << o.deviceName;
        EXPECT_NEAR(o.peakDb[0], -6.0f, 0.5f) << o.deviceName; // front left carries the -6 dBFS sine
        EXPECT_LE(o.underruns, 8u) << o.deviceName;
        EXPECT_EQ(o.overruns, 0u) << o.deviceName;
    }
    EXPECT_DOUBLE_EQ(status.outputs[1].sampleRate, 44100.0);
    EXPECT_DOUBLE_EQ(status.outputs[2].sampleRate, 96000.0);
    ASSERT_EQ(status.outputs[2].peakDb.size(), 6u);
    EXPECT_LT(status.outputs[2].peakDb[3], -100.0f); // LFE stays silent in the stereo upmix
    EXPECT_GT(status.outputs[2].peakDb[4], -20.0f);  // back left gets ambience
}

TEST(AudioEngine, ClickSourceAndSyncDelayForAligningOutputs) {
    audio::AudioEngine engine(backends::createNullBackend());
    std::string error;
    ASSERT_TRUE(engine.setParameter("1", "sync.delay", 120.0f, error)) << error;
    EXPECT_FALSE(engine.startRoute("click:5", {"0"}, error)); // out of range
    ASSERT_TRUE(engine.startRoute("click:120", {"0", "1"}, error)) << error;
    ASSERT_TRUE(waitForFrames(engine, 48000));

    const auto status = engine.routeStatus();
    ASSERT_EQ(status.outputs.size(), 2u);
    // Clicks peak at -6 dBFS; the meter falls 20 dB/s between beats.
    EXPECT_GT(status.outputs[0].peakDb[0], -25.0f);
    EXPECT_DOUBLE_EQ(status.outputs[1].syncDelayMs, 120.0);
    // The delayed output reports 120 ms more latency than the other one.
    EXPECT_NEAR(status.outputs[1].latencyMs - status.outputs[0].latencyMs, 120.0, 0.5);
}

namespace {
template <class Predicate>
bool waitUntil(Predicate predicate, std::chrono::milliseconds timeout); // defined below
} // namespace

TEST(AudioEngine, CorrectsClockDriftWithoutDropouts) {
    audio::AudioEngine engine(backends::createNullBackend());
    std::string error;
    // This device consumes 0.1 % faster than the source produces: without drift
    // correction it would run dry about twice per second. The converter must settle
    // at about -1000 ppm (read the source 0.1 % slower).
    ASSERT_TRUE(engine.startRoute("capture:default", {"null:render:4"}, error)) << error;
    // The loop settles in ~10 s by design (allow more under parallel test load):
    // require 2 s in a row inside the expected band, not just a pass through it.
    int inBand = 0;
    ASSERT_TRUE(waitUntil(
        [&] {
            const double ppm = engine.routeStatus().outputs[0].driftPpm;
            inBand = (ppm < -700.0 && ppm > -1400.0) ? inBand + 1 : 0;
            return inBand >= 100; // 100 polls x 20 ms
        },
        30s))
        << "drift correction did not settle, now " << engine.routeStatus().outputs[0].driftPpm << " ppm";

    const auto settled = engine.routeStatus().outputs[0];
    std::this_thread::sleep_for(3s);
    const auto later = engine.routeStatus().outputs[0];

    EXPECT_LT(later.driftPpm, -600.0) << "drift correction did not engage";
    EXPECT_GT(later.driftPpm, -1600.0) << "drift correction overshoots";
    EXPECT_LE(later.underruns - settled.underruns, 1u) << "still dropping after settling";
    EXPECT_NEAR(later.peakDb[0], -6.0f, 0.5f);
}

namespace {

template <class Predicate>
bool waitUntil(Predicate predicate, std::chrono::milliseconds timeout = 3000ms) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (predicate())
            return true;
        std::this_thread::sleep_for(20ms);
    }
    return false;
}

} // namespace

TEST(AudioEngineRecovery, UnpluggedOutputDoesNotStopTheOthersAndComesBack) {
    auto control = std::make_shared<backends::NullDeviceControl>();
    audio::AudioEngine engine(backends::createNullBackend(control));
    std::string error;
    ASSERT_TRUE(engine.setParameter("1", "eq.band9.gain", 5.0f, error)) << error;
    ASSERT_TRUE(engine.startRoute("tone:1000", {"0", "1"}, error)) << error;
    ASSERT_TRUE(waitForFrames(engine, 4800));

    control->setConnected("null:render:1", false);
    ASSERT_TRUE(waitUntil([&] { return !engine.routeStatus().outputs[1].running; }));

    auto status = engine.routeStatus();
    EXPECT_TRUE(status.outputs[0].running);
    EXPECT_FALSE(status.outputs[1].error.empty());

    // Output A keeps playing while B is gone.
    const auto framesA = status.outputs[0].frames;
    std::this_thread::sleep_for(300ms);
    EXPECT_GT(engine.routeStatus().outputs[0].frames, framesA + 4800);

    // Re-plug: B is reopened with the settings it had.
    control->setConnected("null:render:1", true);
    ASSERT_TRUE(waitUntil([&] { return engine.routeStatus().outputs[1].running; }));
    const auto framesB = engine.routeStatus().outputs[1].frames;
    std::this_thread::sleep_for(300ms);
    status = engine.routeStatus();
    EXPECT_GT(status.outputs[1].frames, framesB + 4800);
    EXPECT_TRUE(status.outputs[1].error.empty());
    EXPECT_FLOAT_EQ(*engine.getParameter("1", "eq.band9.gain", error), 5.0f);
}

TEST(AudioEngineRecovery, UnpluggedSourceKeepsOutputsAliveAndResumes) {
    auto control = std::make_shared<backends::NullDeviceControl>();
    audio::AudioEngine engine(backends::createNullBackend(control));
    std::string error;
    ASSERT_TRUE(engine.startRoute("capture:default", {"0"}, error)) << error;
    ASSERT_TRUE(waitForFrames(engine, 9600));

    control->setConnected("null:capture:0", false);
    ASSERT_TRUE(waitUntil([&] { return !engine.routeStatus().sourceConnected; }));
    EXPECT_TRUE(engine.routeStatus().outputs[0].running);
    // Without input the output plays silence: meter falls well below the -6 dBFS signal.
    ASSERT_TRUE(waitUntil([&] { return engine.routeStatus().outputs[0].peakDb[0] < -20.0f; }));

    control->setConnected("null:capture:0", true);
    ASSERT_TRUE(waitUntil([&] { return engine.routeStatus().sourceConnected; }));
    ASSERT_TRUE(waitUntil([&] { return engine.routeStatus().outputs[0].peakDb[0] > -7.0f; }));
}

TEST(AudioEngineRecovery, DeviceMissingAtStartIsReported) {
    auto control = std::make_shared<backends::NullDeviceControl>();
    control->setConnected("null:render:1", false);
    audio::AudioEngine engine(backends::createNullBackend(control));
    std::string error;
    EXPECT_FALSE(engine.startRoute("tone:440", {"null:render:1"}, error));
    EXPECT_FALSE(error.empty());
}

TEST(AudioEngine, RejectsInvalidRequests) {
    audio::AudioEngine engine(backends::createNullBackend());
    std::string error;
    EXPECT_FALSE(engine.startRoute("tone:5", {"0"}, error));
    EXPECT_FALSE(engine.startRoute("radio:1", {"0"}, error));
    EXPECT_FALSE(engine.startRoute("tone:440", {}, error));
    EXPECT_FALSE(engine.startRoute("tone:440", {"0", "null:render:0"}, error)); // duplicate
    EXPECT_FALSE(engine.startRoute("tone:440", {"3"}, error)); // index 3 is a capture device
    EXPECT_FALSE(engine.startRoute("tone:440", {"Null"}, error)); // ambiguous name
    EXPECT_FALSE(engine.routeStatus().active);
}

// ---------------------------------------------------------------- Mixer

TEST(Mixer, ChannelGainsAreIndependentPerChannel) {
    audio::DeviceChain chain;
    std::string error;
    ASSERT_TRUE(chain.setParameter("channels.ch2.gain", -20.0f, error)) << error;
    chain.prepare(testSpec());
    auto buffer = makeSine(1000.0, 0.5f);
    chain.process(buffer.block());
    EXPECT_NEAR(chain.meter().peakDb(0), -6.0f, 0.2f);  // left untouched
    EXPECT_NEAR(chain.meter().peakDb(1), -26.0f, 0.2f); // right -20 dB

    ASSERT_TRUE(chain.setParameter("channels.ch1.mute", 1.0f, error)) << error;
    auto again = makeSine(1000.0, 0.5f);
    chain.process(again.block());
    const auto t = tail(again, 0);
    EXPECT_LT(rms(t.data, t.n), 1e-6);
}

TEST(Mixer, MasterVolumeAppliesToEveryOutput) {
    audio::AudioEngine engine(backends::createNullBackend());
    std::string error;
    ASSERT_TRUE(engine.setParameter("master", "gain", -10.0f, error)) << error;
    ASSERT_TRUE(engine.setParameter("1", "output.gain", -6.0f, error)) << error;
    ASSERT_TRUE(engine.startRoute("tone:1000", {"0", "1"}, error)) << error;
    ASSERT_TRUE(waitForFrames(engine, 24000));

    auto status = engine.routeStatus();
    EXPECT_NEAR(status.masterGainDb, -10.0f, 1e-3f);
    EXPECT_NEAR(status.outputs[0].peakDb[0], -22.0f, 0.5f); // tone -12, master -10
    EXPECT_NEAR(status.outputs[1].peakDb[0], -28.0f, 0.5f); // plus its own -6
    EXPECT_FLOAT_EQ(status.outputs[1].outputGainDb, -6.0f);
    ASSERT_EQ(status.outputs[0].channelGainDb.size(), 2u);

    ASSERT_TRUE(engine.setParameter("master", "mute", 1.0f, error));
    EXPECT_FLOAT_EQ(*engine.getParameter("master", "mute", error), 1.0f);
    std::this_thread::sleep_for(1500ms);
    EXPECT_LT(engine.routeStatus().outputs[0].peakDb[0], -45.0f);
    EXPECT_FALSE(engine.setParameter("master", "nope", 1.0f, error));
}

// ------------------------------------------------------- Program sources

TEST(ProgramSources, SystemAndApplicationCapture) {
    audio::AudioEngine engine(backends::createNullBackend());
    std::string error;

    const auto apps = engine.applications();
    ASSERT_EQ(apps.size(), 2u);
    EXPECT_EQ(apps[0].processName, "NullPlayer.exe");

    // All system audio
    ASSERT_TRUE(engine.startRoute("system", {"0"}, error)) << error;
    ASSERT_TRUE(waitForFrames(engine, 48000));
    auto status = engine.routeStatus();
    EXPECT_EQ(status.sourceName, "Sistema (todos os programas)");
    EXPECT_NEAR(status.outputs[0].peakDb[0], -6.0f, 0.5f);

    // One program, by executable name (case-insensitive) and by window title
    ASSERT_TRUE(engine.startRoute("app:nullplayer.exe", {"0"}, error)) << error;
    EXPECT_EQ(engine.routeStatus().sourceName, "NullPlayer.exe - Null Player - Musica");
    ASSERT_TRUE(engine.startRoute("app:Editor", {"0"}, error)) << error;
    ASSERT_TRUE(waitForFrames(engine, 24000));
    EXPECT_LT(engine.routeStatus().outputs[0].peakDb[0], -100.0f); // the editor is silent

    EXPECT_FALSE(engine.startRoute("app:naoexiste.exe", {"0"}, error));
    EXPECT_NE(error.find("nao encontrado"), std::string::npos) << error;
}
