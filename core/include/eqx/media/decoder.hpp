#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace eqx::media {

// Audio file decoder (spec section 11, Media Engine). Produces interleaved
// float samples at the file's own rate and channel count.
//  - WAV (PCM 16/24/32-bit, float) is decoded everywhere by our own reader;
//  - on Windows every other format goes through Media Foundation, which ships
//    with the system: MP3, AAC/M4A, ALAC, FLAC, WMA, plus the audio track of
//    MP4/MOV/WMV videos (Opus/Vorbis when the Web Media Extensions are installed).
class Decoder {
public:
    virtual ~Decoder() = default;

    [[nodiscard]] static std::unique_ptr<Decoder> open(const std::filesystem::path& path, std::string& error);

    [[nodiscard]] virtual double sampleRate() const = 0;
    [[nodiscard]] virtual int channels() const = 0;
    [[nodiscard]] virtual double durationSeconds() const = 0; // 0 if unknown
    // Fills up to `frames` frames; returns fewer only at the end of the file.
    virtual int read(float* interleaved, int frames) = 0;
    virtual bool seek(double seconds) = 0;
};

struct TrackInfo {
    std::string path;
    std::string title;
    std::string artist;
    std::string album;
    double duration = 0.0; // seconds
};

// Title/artist/album/duration from the file's tags (Windows property system;
// elsewhere just the file name). Never fails: falls back to the file name.
[[nodiscard]] TrackInfo readTrackInfo(const std::filesystem::path& path);

// Paths travel as UTF-8 text (IPC, JSON); these convert without the Windows
// ANSI code page getting in the way (accents, Asian names, emoji).
[[nodiscard]] std::string toUtf8(const std::filesystem::path& path);
[[nodiscard]] std::filesystem::path fromUtf8(std::string_view text);

// File extensions the player lists when adding a folder.
[[nodiscard]] const std::vector<std::string>& supportedExtensions();
[[nodiscard]] bool isSupportedFile(const std::filesystem::path& path);

} // namespace eqx::media
