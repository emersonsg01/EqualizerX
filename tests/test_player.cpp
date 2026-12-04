// Media engine: WAV decoding, queue, gapless playback, seek and the "player"
// route source.
#include "test_helpers.hpp"

#include "eqx/audio/audio_engine.hpp"
#include "eqx/media/decoder.hpp"
#include "eqx/media/player.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace eqx;
using namespace std::chrono_literals;

namespace {

// Writes a 16-bit WAV with a sine at `hz` (amplitude 0.5).
std::filesystem::path writeWav(const std::string& name, int rate, int channels, double seconds, double hz) {
    const auto path = std::filesystem::temp_directory_path() / (test::uniqueEndpoint() + "-" + name + ".wav");
    const auto frames = static_cast<std::uint32_t>(rate * seconds);
    const std::uint32_t dataBytes = frames * channels * 2;
    std::ofstream out(path, std::ios::binary);
    auto u32 = [&](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](std::uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    out.write("RIFF", 4); u32(36 + dataBytes); out.write("WAVE", 4);
    out.write("fmt ", 4); u32(16); u16(1); u16(static_cast<std::uint16_t>(channels)); u32(static_cast<std::uint32_t>(rate));
    u32(static_cast<std::uint32_t>(rate * channels * 2)); u16(static_cast<std::uint16_t>(channels * 2)); u16(16);
    out.write("data", 4); u32(dataBytes);
    for (std::uint32_t i = 0; i < frames; ++i) {
        const auto s = static_cast<std::int16_t>(16384.0 * std::sin(2.0 * 3.14159265358979 * hz * i / rate));
        for (int c = 0; c < channels; ++c)
            u16(static_cast<std::uint16_t>(s));
    }
    return path;
}

struct TempFiles {
    std::vector<std::filesystem::path> paths;
    ~TempFiles() { for (auto& p : paths) { std::error_code ec; std::filesystem::remove(p, ec); } }
};

// Renders like the engine does, 10 ms at a time, returning peak of the last block.
float renderFor(media::Player& player, int blocks) {
    std::vector<float> buffer(480 * 2);
    float peak = 0.0f;
    for (int b = 0; b < blocks; ++b) {
        std::this_thread::sleep_for(2ms); // let the decoder keep up
        player.render(buffer.data(), 480);
        peak = 0.0f;
        for (float s : buffer)
            peak = std::max(peak, std::abs(s));
    }
    return peak;
}

} // namespace

TEST(Decoder, ReadsWav) {
    TempFiles files;
    files.paths.push_back(writeWav("a", 44100, 2, 0.5, 1000));
    std::string error;
    auto d = media::Decoder::open(files.paths[0], error);
    ASSERT_TRUE(d) << error;
    EXPECT_EQ(d->sampleRate(), 44100.0);
    EXPECT_EQ(d->channels(), 2);
    EXPECT_NEAR(d->durationSeconds(), 0.5, 0.001);
    std::vector<float> buf(44100 * 2);
    EXPECT_EQ(d->read(buf.data(), 44100), 22050); // only half a second
    float peak = 0.0f;
    for (float s : buf)
        peak = std::max(peak, std::abs(s));
    EXPECT_NEAR(peak, 0.5f, 0.01f);
    EXPECT_FALSE(media::Decoder::open("C:/nao/existe.mp3", error));
}

TEST(Player, PlaysTheQueueGaplesslyAndStopsAtTheEnd) {
    TempFiles files;
    files.paths.push_back(writeWav("one", 44100, 1, 0.3, 440));  // mono, other rate: converted
    files.paths.push_back(writeWav("two", 48000, 2, 0.3, 880));
    media::Player player;
    player.setRendering(true);
    std::string error;
    ASSERT_EQ(player.add(files.paths[0], error), 1);
    ASSERT_EQ(player.add(files.paths[1], error), 1);
    ASSERT_TRUE(player.play(0));
    EXPECT_NEAR(renderFor(player, 20), 0.5f, 0.05f);           // first track
    EXPECT_EQ(player.status().index, 0);
    EXPECT_NEAR(player.status().position, 0.2, 0.03);
    EXPECT_NEAR(renderFor(player, 20), 0.5f, 0.05f);           // second, no gap
    EXPECT_EQ(player.status().index, 1);
    renderFor(player, 40);                                     // past the end
    std::this_thread::sleep_for(50ms);
    EXPECT_EQ(player.status().state, media::Player::State::Stopped);
    EXPECT_EQ(renderFor(player, 2), 0.0f);
}

TEST(Player, SeekPauseAndVolume) {
    TempFiles files;
    files.paths.push_back(writeWav("long", 48000, 2, 3.0, 440));
    media::Player player;
    player.setRendering(true);
    std::string error;
    ASSERT_EQ(player.add(files.paths[0], error), 1);
    ASSERT_TRUE(player.play());
    renderFor(player, 5);
    ASSERT_TRUE(player.seek(2.0));
    renderFor(player, 10);
    EXPECT_NEAR(player.status().position, 2.1, 0.05);
    player.pause();
    EXPECT_EQ(renderFor(player, 3), 0.0f);
    const double pausedAt = player.status().position;
    renderFor(player, 5);
    EXPECT_NEAR(player.status().position, pausedAt, 1e-6);
    player.setVolumeDb(-6.0f);
    ASSERT_TRUE(player.play());
    EXPECT_NEAR(renderFor(player, 5), 0.25f, 0.02f);
}

TEST(Player, EngineSwitchesTheRouteToThePlayerAndBack) {
    TempFiles files;
    files.paths.push_back(writeWav("route", 48000, 2, 2.0, 440));
    audio::AudioEngine engine(backends::createNullBackend());
    std::string error;
    ASSERT_TRUE(engine.startRoute("tone:440", {"0", "1"}, error)) << error;
    ASSERT_EQ(engine.player().add(files.paths[0], error), 1);
    ASSERT_TRUE(engine.playerPlay(-1, error)) << error;
    auto status = engine.routeStatus();
    EXPECT_EQ(status.source, "player");
    EXPECT_EQ(status.outputs.size(), 2u); // same outputs
    std::this_thread::sleep_for(500ms);
    status = engine.routeStatus();
    EXPECT_GT(status.sourceFrames, 0u);
    ASSERT_FALSE(status.sourcePeakDb.empty());
    EXPECT_NEAR(status.sourcePeakDb[0], -6.0f, 1.0f);
    EXPECT_GT(engine.player().status().position, 0.2);

    ASSERT_TRUE(engine.playerRelease(error)) << error;
    EXPECT_EQ(engine.routeStatus().source, "tone:440");
}

// Real compressed files through Media Foundation: set EQX_TEST_MEDIA to an
// MP3/M4A/FLAC/MP4 path (UTF-8) to run it; skipped otherwise.
TEST(Decoder, DecodesARealCompressedFile) {
#ifdef _WIN32
    const wchar_t* env = _wgetenv(L"EQX_TEST_MEDIA"); // UTF-16: any file name
#else
    const char* env = std::getenv("EQX_TEST_MEDIA");
#endif
    if (env == nullptr || *env == 0)
        GTEST_SKIP() << "EQX_TEST_MEDIA nao definido";
    const std::filesystem::path path(env);
    std::string error;
    auto d = media::Decoder::open(path, error);
    ASSERT_TRUE(d) << error;
    EXPECT_GT(d->sampleRate(), 8000.0);
    EXPECT_GE(d->channels(), 1);
    EXPECT_GT(d->durationSeconds(), 1.0);
    std::vector<float> buf(static_cast<std::size_t>(d->sampleRate()) * d->channels() * 5);
    ASSERT_GT(d->read(buf.data(), static_cast<int>(d->sampleRate()) * 5), 0);
    float peak = 0.0f;
    for (float s : buf)
        peak = std::max(peak, std::abs(s));
    EXPECT_GT(peak, 0.01f);
    ASSERT_TRUE(d->seek(d->durationSeconds() / 2));
    EXPECT_GT(d->read(buf.data(), 4800), 0);
    const auto info = media::readTrackInfo(path);
    EXPECT_FALSE(info.title.empty());
    EXPECT_GT(info.duration, 1.0);
    std::printf("  %s | %s | %.1f s | %.0f Hz %d ch\n", info.title.c_str(), info.artist.c_str(), info.duration,
                d->sampleRate(), d->channels());
}
