#include "test_helpers.hpp"

#include "eqx/audio/audio_engine.hpp"
#include "eqx/audio/settings_store.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace std::chrono_literals;
using namespace eqx;

namespace {

// A settings file in the temp folder, removed when the test ends.
struct TempSettings {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() / (eqx::test::uniqueEndpoint() + "-settings.json");
    ~TempSettings() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

} // namespace

TEST(SettingsStore, RoundTrip) {
    TempSettings file;
    audio::Settings s;
    s.masterGainDb = -7.5f;
    s.masterMute = true;
    s.devices["dev:1"].name = "Fone";
    s.devices["dev:1"].parameters["eq.band3.gain"] = 4.5f;
    s.route = {"app:spotify.exe", {"dev:1", "dev:2"}, true};

    std::string error;
    ASSERT_TRUE(audio::saveSettings(s, file.path, error)) << error;
    const auto loaded = audio::loadSettings(file.path, error);
    ASSERT_TRUE(loaded.has_value()) << error;
    EXPECT_FLOAT_EQ(loaded->masterGainDb, -7.5f);
    EXPECT_TRUE(loaded->masterMute);
    EXPECT_EQ(loaded->devices.at("dev:1").name, "Fone");
    EXPECT_FLOAT_EQ(loaded->devices.at("dev:1").parameters.at("eq.band3.gain"), 4.5f);
    EXPECT_EQ(loaded->route.source, "app:spotify.exe");
    EXPECT_EQ(loaded->route.outputs.size(), 2u);
    EXPECT_TRUE(loaded->route.active);
}

TEST(SettingsStore, MissingAndCorruptFiles) {
    TempSettings file;
    std::string error;
    EXPECT_FALSE(audio::loadSettings(file.path, error).has_value());
    EXPECT_TRUE(error.empty()); // first run: no file is not an error

    std::ofstream(file.path) << "{ isto nao e json";
    EXPECT_FALSE(audio::loadSettings(file.path, error).has_value());
    EXPECT_NE(error.find("corrompidas"), std::string::npos) << error;
}

TEST(EnginePersistence, EverythingComesBackAfterARestart) {
    TempSettings file;
    std::string error;
    {
        audio::AudioEngine engine(backends::createNullBackend());
        ASSERT_TRUE(engine.enablePersistence(file.path, error)) << error;
        ASSERT_TRUE(engine.setParameter("1", "eq.band3.gain", 6.0f, error)) << error;
        ASSERT_TRUE(engine.setParameter("1", "bass_boost.enabled", 1.0f, error)) << error;
        ASSERT_TRUE(engine.setParameter("0", "sync.delay", 120.0f, error)) << error;
        ASSERT_TRUE(engine.setParameter("0", "channels.ch2.gain", -9.0f, error)) << error;
        ASSERT_TRUE(engine.setParameter("master", "gain", -4.0f, error)) << error;
        ASSERT_TRUE(engine.startRoute("tone:440", {"0", "1"}, error)) << error;
    } // shutdown flushes the settings, route still marked as playing
    ASSERT_TRUE(std::filesystem::exists(file.path));

    audio::AudioEngine engine(backends::createNullBackend());
    ASSERT_TRUE(engine.enablePersistence(file.path, error)) << error;
    EXPECT_FLOAT_EQ(*engine.getParameter("1", "eq.band3.gain", error), 6.0f);
    EXPECT_FLOAT_EQ(*engine.getParameter("1", "bass_boost.enabled", error), 1.0f);
    EXPECT_FLOAT_EQ(*engine.getParameter("0", "sync.delay", error), 120.0f);
    EXPECT_FLOAT_EQ(*engine.getParameter("0", "channels.ch2.gain", error), -9.0f);
    EXPECT_FLOAT_EQ(*engine.getParameter("master", "gain", error), -4.0f);

    ASSERT_TRUE(engine.restoreSavedRoute(error)) << error;
    const auto status = engine.routeStatus();
    EXPECT_TRUE(status.active);
    EXPECT_EQ(status.source, "tone:440");
    ASSERT_EQ(status.outputs.size(), 2u);
    EXPECT_EQ(status.outputs[0].deviceId, "null:render:0");
}

TEST(EnginePersistence, RouteStoppedByTheUserDoesNotComeBack) {
    TempSettings file;
    std::string error;
    {
        audio::AudioEngine engine(backends::createNullBackend());
        ASSERT_TRUE(engine.enablePersistence(file.path, error));
        ASSERT_TRUE(engine.startRoute("tone:440", {"0"}, error)) << error;
        engine.stopRoute();
    }
    audio::AudioEngine engine(backends::createNullBackend());
    ASSERT_TRUE(engine.enablePersistence(file.path, error));
    EXPECT_FALSE(engine.restoreSavedRoute(error));
    EXPECT_FALSE(engine.routeStatus().active);
}

TEST(EnginePersistence, SyncClicksNeverReplaceTheSavedRoute) {
    TempSettings file;
    std::string error;
    {
        audio::AudioEngine engine(backends::createNullBackend());
        ASSERT_TRUE(engine.enablePersistence(file.path, error));
        ASSERT_TRUE(engine.startRoute("capture:default", {"0", "1"}, error)) << error;
        ASSERT_TRUE(engine.startRoute("click:60", {"1"}, error)) << error; // aligning by ear
    }
    audio::AudioEngine engine(backends::createNullBackend());
    ASSERT_TRUE(engine.enablePersistence(file.path, error));
    ASSERT_TRUE(engine.restoreSavedRoute(error)) << error;
    EXPECT_EQ(engine.routeStatus().source, "capture:default");
    EXPECT_EQ(engine.routeStatus().outputs.size(), 2u);
}

TEST(EnginePersistence, ChangesAreSavedShortlyWithoutWaitingForExit) {
    TempSettings file;
    std::string error;
    audio::AudioEngine engine(backends::createNullBackend());
    ASSERT_TRUE(engine.enablePersistence(file.path, error));
    ASSERT_TRUE(engine.setParameter("master", "gain", -11.0f, error));

    // Debounced save: ~1 s after the change (checked every 0.5 s).
    const auto deadline = std::chrono::steady_clock::now() + 4s;
    std::optional<audio::Settings> saved;
    while (std::chrono::steady_clock::now() < deadline) {
        saved = audio::loadSettings(file.path, error);
        if (saved && saved->masterGainDb == -11.0f)
            break;
        std::this_thread::sleep_for(100ms);
    }
    ASSERT_TRUE(saved.has_value());
    EXPECT_FLOAT_EQ(saved->masterGainDb, -11.0f);
}

TEST(Presets, FactoryPresetsAreCompleteAndApplyCleanly) {
    audio::AudioEngine engine(backends::createNullBackend());
    const auto names = engine.presetNames();
    ASSERT_GE(names.size(), 5u);
    std::string error;
    ASSERT_TRUE(engine.setParameter("0", "surround.enabled", 1.0f, error));
    ASSERT_TRUE(engine.applyPreset("0", "Graves reforçados", error)) << error;
    EXPECT_FLOAT_EQ(*engine.getParameter("0", "bass_boost.enabled", error), 1.0f);
    EXPECT_FLOAT_EQ(*engine.getParameter("0", "surround.enabled", error), 0.0f); // whole sound replaced
}

TEST(Presets, SaveApplyExportImportKeepDeviceSettingsApart) {
    TempSettings file;
    std::string error;
    audio::AudioEngine engine(backends::createNullBackend());
    ASSERT_TRUE(engine.enablePersistence(file.path, error));
    ASSERT_TRUE(engine.setParameter("0", "eq.band5.gain", 7.0f, error));
    ASSERT_TRUE(engine.setParameter("0", "output.gain", -10.0f, error));
    ASSERT_TRUE(engine.savePreset("0", "Meu som", error)) << error;

    ASSERT_TRUE(engine.setParameter("1", "output.gain", -3.0f, error));
    ASSERT_TRUE(engine.applyPreset("1", "Meu som", error)) << error;
    EXPECT_FLOAT_EQ(*engine.getParameter("1", "eq.band5.gain", error), 7.0f);
    EXPECT_FLOAT_EQ(*engine.getParameter("1", "output.gain", error), -3.0f); // volume is per device

    const auto text = engine.exportPreset("Meu som", error);
    ASSERT_TRUE(text.has_value()) << error;
    EXPECT_NE(text->find("EqualizerX preset"), std::string::npos);
    ASSERT_TRUE(engine.importPreset("Copia", *text, error)) << error;
    ASSERT_TRUE(engine.deletePreset("Meu som", error));
    const auto names = engine.presetNames();
    EXPECT_NE(std::find(names.begin(), names.end(), "Copia"), names.end());
    EXPECT_EQ(std::find(names.begin(), names.end(), "Meu som"), names.end());
    EXPECT_FALSE(engine.importPreset("x", "{ nao e preset", error));
}

TEST(EnginePersistence, RouteComesBackWithTheOutputsThatArePresent) {
    TempSettings file;
    std::string error;
    audio::Settings s;
    s.route = {"tone:440", {"null:render:0", "null:render:99"}, true}; // second one is switched off
    ASSERT_TRUE(audio::saveSettings(s, file.path, error)) << error;
    {
        audio::AudioEngine engine(backends::createNullBackend());
        ASSERT_TRUE(engine.enablePersistence(file.path, error));
        ASSERT_TRUE(engine.restoreSavedRoute(error)) << error;
        EXPECT_EQ(engine.routeStatus().outputs.size(), 1u);
    }
    const auto saved = audio::loadSettings(file.path, error);
    ASSERT_TRUE(saved.has_value());
    EXPECT_EQ(saved->route.outputs.size(), 2u); // the absent one is still remembered
}
