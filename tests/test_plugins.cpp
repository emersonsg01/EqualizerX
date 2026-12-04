// VST3 plug-in hosting: scan, out-of-process processing, state, crash and hang
// isolation, engine integration and persistence. Uses the test effects in
// tests/plugins (gain / crash / hang).
#include "signal_utils.hpp"
#include "test_helpers.hpp"

#include "eqx/audio/audio_engine.hpp"
#include "eqx/plugins/plugin_protocol.hpp"
#include "eqx/plugins/plugin_slot.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <thread>

using namespace eqx;
using namespace eqx::test;
using namespace std::chrono_literals;

namespace {

const std::string kModule = EQX_TEST_PLUGIN_PATH;

std::string cidOf(const std::string& name) {
    std::string error;
    for (const auto& d : plugins::scanModule(kModule, error))
        if (d.name == name)
            return d.cid;
    return {};
}

// Processes `blocks` blocks of a 1 kHz sine at 0.5 and returns the gain (dB) of the last one.
double runBlocks(plugins::PluginSlot& slot, int blocks, int frames = kBlockSize) { // one plug-in call per block
    dsp::AudioBuffer buffer(2, frames);
    double phase = 0.0;
    double gainDb = 0.0;
    for (int b = 0; b < blocks; ++b) {
        for (int i = 0; i < frames; ++i) {
            const float s = 0.5f * static_cast<float>(std::sin(phase));
            phase += 2.0 * 3.14159265358979 * 1000.0 / 48000.0;
            buffer.channel(0)[i] = buffer.channel(1)[i] = s;
        }
        double in = 0.0;
        for (int i = 0; i < frames; ++i)
            in += static_cast<double>(buffer.channel(0)[i]) * buffer.channel(0)[i];
        slot.process(buffer.block());
        double out = 0.0;
        for (int i = 0; i < frames; ++i)
            out += static_cast<double>(buffer.channel(0)[i]) * buffer.channel(0)[i];
        gainDb = 10.0 * std::log10(out / in + 1e-24);
    }
    return gainDb;
}

// Gain plug-in state as the host serialises it: "EQX1", component (one float), no controller.
std::string gainState(float gain) {
    std::string bytes = "EQX1";
    auto u32 = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) bytes += static_cast<char>((v >> (8 * i)) & 0xFF); };
    u32(4);
    char raw[4];
    std::memcpy(raw, &gain, 4);
    bytes.append(raw, 4);
    u32(0);
    return plugins::protocol::base64Encode(bytes);
}

} // namespace

TEST(PluginProtocol, Base64RoundTrip) {
    for (std::string s : {std::string(), std::string("a"), std::string("ab"), std::string("abc"), std::string("\0\xff\x10", 3)}) {
        std::string back;
        ASSERT_TRUE(plugins::protocol::base64Decode(plugins::protocol::base64Encode(s), back));
        EXPECT_EQ(back, s);
    }
}

TEST(PluginHost, ScanListsTheEffectsOfAModule) {
    std::string error;
    const auto found = plugins::scanModule(kModule, error);
    EXPECT_TRUE(error.empty()) << error;
    ASSERT_EQ(found.size(), 3u);
    EXPECT_EQ(found[0].name, "EqualizerX Test Gain");
    EXPECT_EQ(found[0].vendor, "Tesseract Studio");
    EXPECT_FALSE(found[0].cid.empty());
}

TEST(PluginHost, BrokenModuleIsReportedNotFatal) {
    std::string error;
    const auto found = plugins::scanModule("C:/nao/existe.vst3", error);
    EXPECT_TRUE(found.empty());
    EXPECT_FALSE(error.empty());
}

TEST(PluginHost, ProcessesAudioInItsOwnProcess) {
    plugins::PluginSlot slot("plugin1");
    std::string error;
    ASSERT_TRUE(slot.load(kModule, cidOf("EqualizerX Test Gain"), error)) << error;
    slot.prepare(testSpec());
    EXPECT_NEAR(runBlocks(slot, 10), -6.02, 0.1);
    const auto info = slot.info();
    EXPECT_TRUE(info.running);
    EXPECT_EQ(info.name, "EqualizerX Test Gain");
    EXPECT_EQ(info.timeouts, 0u);
}

TEST(PluginHost, MixBlendsDryAndProcessed) {
    plugins::PluginSlot slot("plugin1");
    std::string error;
    ASSERT_TRUE(slot.load(kModule, cidOf("EqualizerX Test Gain"), error)) << error;
    slot.mix.set(0.5f);
    slot.prepare(testSpec());
    EXPECT_NEAR(runBlocks(slot, 10), 20.0 * std::log10(0.75), 0.1);
}

TEST(PluginHost, StateIsRestored) {
    plugins::PluginSlot slot("plugin1");
    std::string error;
    ASSERT_TRUE(slot.load(kModule, cidOf("EqualizerX Test Gain"), error, gainState(0.25f))) << error;
    slot.prepare(testSpec());
    EXPECT_NEAR(runBlocks(slot, 10), -12.04, 0.1);
    const auto saved = slot.saveState();
    ASSERT_TRUE(saved.has_value());
    EXPECT_EQ(*saved, gainState(0.25f));
}

TEST(PluginHost, CrashingPluginNeverStopsTheAudio) {
    plugins::PluginSlot slot("plugin1");
    std::string error;
    ASSERT_TRUE(slot.load(kModule, cidOf("EqualizerX Test Crash"), error)) << error;
    slot.prepare(testSpec());
    EXPECT_NEAR(runBlocks(slot, 30), -6.02, 0.1) << "timeouts=" << slot.info().timeouts << " running=" << slot.info().running << " " << slot.info().error;  // working
    EXPECT_NEAR(runBlocks(slot, 20), 0.0, 0.01);   // crashed on block 40: dry signal goes on
    std::this_thread::sleep_for(100ms);
    slot.supervise(); // notices and restarts it
    const auto info = slot.info();
    EXPECT_EQ(info.crashes, 1u);
    EXPECT_TRUE(info.running) << info.error;
    EXPECT_NEAR(runBlocks(slot, 10), -6.02, 0.1); // back, with a fresh instance
}

TEST(PluginHost, HangingPluginIsBypassedThenRestarted) {
    plugins::PluginSlot slot("plugin1");
    std::string error;
    ASSERT_TRUE(slot.load(kModule, cidOf("EqualizerX Test Hang"), error)) << error;
    slot.prepare(testSpec());
    runBlocks(slot, 39);
    const auto start = std::chrono::steady_clock::now();
    EXPECT_NEAR(runBlocks(slot, 50), 0.0, 0.01); // hung on block 40: dry
    // Only the first stuck block waits for its deadline; the rest skip at once.
    EXPECT_LT(std::chrono::steady_clock::now() - start, 200ms);
    EXPECT_GE(slot.info().timeouts, 50u);

    slot.supervise();                   // remembers the heartbeat
    std::this_thread::sleep_for(3200ms); // no heartbeat for > 3 s
    slot.supervise();                   // kills it
    slot.supervise();                   // and restarts it
    EXPECT_TRUE(slot.info().running) << slot.info().error;
    EXPECT_NEAR(runBlocks(slot, 10), -6.02, 0.1);
}

TEST(PluginHost, EnginePersistsPluginsAndTheirState) {
    const auto file = std::filesystem::temp_directory_path() / (uniqueEndpoint() + "-plugins.json");
    std::string error;
    const std::string cid = cidOf("EqualizerX Test Gain");
    {
        audio::AudioEngine engine(backends::createNullBackend());
        ASSERT_TRUE(engine.enablePersistence(file, error)) << error;
        ASSERT_TRUE(engine.loadPlugin("0", "plugin2", kModule, cid, error)) << error;
        const auto status = engine.pluginStatus("0", error);
        ASSERT_TRUE(status.has_value());
        EXPECT_EQ((*status)[1].info.name, "EqualizerX Test Gain");
        ASSERT_TRUE(engine.savePreset("0", "Com plugin", error)) << error;
    }
    audio::AudioEngine engine(backends::createNullBackend());
    ASSERT_TRUE(engine.enablePersistence(file, error)) << error;
    const auto status = engine.pluginStatus("0", error);
    ASSERT_TRUE(status.has_value());
    EXPECT_FALSE((*status)[0].info.loaded);
    EXPECT_TRUE((*status)[1].info.loaded);
    EXPECT_EQ((*status)[1].info.cid, cid);

    // The preset brings the plug-in to another device.
    ASSERT_TRUE(engine.applyPreset("1", "Com plugin", error)) << error;
    EXPECT_TRUE((*engine.pluginStatus("1", error))[1].info.loaded);
    std::filesystem::remove(file);
}
