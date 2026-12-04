#include "eqx/media/decoder.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <fstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propkey.h>
#include <propvarutil.h>
#include <shobjidl.h>
#include <wrl/client.h>
#endif

namespace eqx::media {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// ------------------------------------------------------------------ WAV

class WavDecoder final : public Decoder {
public:
    bool open(const std::filesystem::path& path, std::string& error) {
        in_.open(path, std::ios::binary);
        if (!in_) {
            error = "nao foi possivel abrir o arquivo";
            return false;
        }
        char riff[12];
        if (!in_.read(riff, 12) || std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(riff + 8, "WAVE", 4) != 0) {
            error = "nao e um arquivo WAV";
            return false;
        }
        bool haveFormat = false;
        while (in_) {
            char id[4];
            std::uint32_t size = 0;
            if (!in_.read(id, 4) || !in_.read(reinterpret_cast<char*>(&size), 4))
                break;
            if (std::memcmp(id, "fmt ", 4) == 0) {
                std::vector<char> fmt(size);
                in_.read(fmt.data(), size);
                std::uint16_t tag = 0, ch = 0, bits = 0;
                std::uint32_t rate = 0;
                std::memcpy(&tag, fmt.data(), 2);
                std::memcpy(&ch, fmt.data() + 2, 2);
                std::memcpy(&rate, fmt.data() + 4, 4);
                std::memcpy(&bits, fmt.data() + 14, 2);
                if (tag == 0xFFFE && size >= 26) // WAVE_FORMAT_EXTENSIBLE: real tag in the sub-format GUID
                    std::memcpy(&tag, fmt.data() + 24, 2);
                float_ = tag == 3;
                if ((tag != 1 && tag != 3) || ch == 0 || rate == 0 || (bits != 16 && bits != 24 && bits != 32)) {
                    error = "formato WAV nao suportado";
                    return false;
                }
                channels_ = ch;
                rate_ = rate;
                bytes_ = bits / 8;
                haveFormat = true;
            } else if (std::memcmp(id, "data", 4) == 0) {
                if (!haveFormat)
                    break;
                dataStart_ = in_.tellg();
                frames_ = size / (static_cast<std::uint32_t>(bytes_) * static_cast<std::uint32_t>(channels_));
                return true;
            } else {
                in_.seekg(size + (size & 1), std::ios::cur);
            }
        }
        error = "WAV sem dados de audio";
        return false;
    }

    double sampleRate() const override { return rate_; }
    int channels() const override { return channels_; }
    double durationSeconds() const override { return static_cast<double>(frames_) / rate_; }

    int read(float* out, int frames) override {
        const auto left = static_cast<std::int64_t>(frames_) - static_cast<std::int64_t>(position_);
        const int n = static_cast<int>(std::clamp<std::int64_t>(left, 0, frames));
        raw_.resize(static_cast<std::size_t>(n) * channels_ * bytes_);
        in_.read(raw_.data(), static_cast<std::streamsize>(raw_.size()));
        const auto got = static_cast<int>(in_.gcount() / (channels_ * bytes_));
        const auto* p = reinterpret_cast<const unsigned char*>(raw_.data());
        for (int i = 0; i < got * channels_; ++i, p += bytes_) {
            if (float_) {
                std::memcpy(&out[i], p, 4);
            } else if (bytes_ == 2) {
                out[i] = static_cast<std::int16_t>(p[0] | (p[1] << 8)) / 32768.0f;
            } else if (bytes_ == 3) {
                const std::int32_t v = (p[0] << 8) | (p[1] << 16) | (p[2] << 24);
                out[i] = static_cast<float>(v) / 2147483648.0f;
            } else {
                std::int32_t v;
                std::memcpy(&v, p, 4);
                out[i] = static_cast<float>(v) / 2147483648.0f;
            }
        }
        position_ += static_cast<std::uint64_t>(got);
        return got;
    }

    bool seek(double seconds) override {
        const auto frame = static_cast<std::uint64_t>(std::clamp(seconds, 0.0, durationSeconds()) * rate_);
        in_.clear();
        in_.seekg(dataStart_ + static_cast<std::streamoff>(frame * channels_ * bytes_));
        position_ = frame;
        return static_cast<bool>(in_);
    }

private:
    std::ifstream in_;
    std::streampos dataStart_{};
    std::vector<char> raw_;
    double rate_ = 0.0;
    int channels_ = 0;
    int bytes_ = 2;
    bool float_ = false;
    std::uint64_t frames_ = 0, position_ = 0;
};

#ifdef _WIN32

using Microsoft::WRL::ComPtr;

// COM per thread, Media Foundation once per process. Neither is torn down at
// thread exit: MFShutdown / CoUninitialize from a thread-local destructor run
// under the loader lock and can deadlock while MF's own threads exit.
void ensureMf() {
    thread_local const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    static const bool mf = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    (void)com;
    (void)mf;
}

class MfDecoder final : public Decoder {
public:
    bool open(const std::filesystem::path& path, std::string& error) {
        ensureMf();
        if (FAILED(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader_))) {
            error = "formato nao suportado pelo Windows (Media Foundation)";
            return false;
        }
        reader_->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        reader_->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);
        ComPtr<IMFMediaType> wanted;
        MFCreateMediaType(&wanted);
        wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        wanted->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
        if (FAILED(reader_->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr,
                                                wanted.Get()))) {
            error = "o arquivo nao tem audio decodificavel";
            return false;
        }
        ComPtr<IMFMediaType> actual;
        reader_->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &actual);
        UINT32 rate = 0, ch = 0;
        actual->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
        actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
        if (rate == 0 || ch == 0) {
            error = "formato de audio desconhecido";
            return false;
        }
        rate_ = rate;
        channels_ = static_cast<int>(ch);
        PROPVARIANT var;
        PropVariantInit(&var);
        if (SUCCEEDED(reader_->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE),
                                                        MF_PD_DURATION, &var))) {
            duration_ = static_cast<double>(var.uhVal.QuadPart) / 1e7;
            PropVariantClear(&var);
        }
        return true;
    }

    double sampleRate() const override { return rate_; }
    int channels() const override { return channels_; }
    double durationSeconds() const override { return duration_; }

    int read(float* out, int frames) override {
        int written = 0;
        while (written < frames) {
            if (pendingPos_ < pending_.size()) {
                const std::size_t want = static_cast<std::size_t>(frames - written) * channels_;
                const std::size_t take = std::min(want, pending_.size() - pendingPos_);
                std::memcpy(out + static_cast<std::size_t>(written) * channels_, pending_.data() + pendingPos_,
                            take * sizeof(float));
                pendingPos_ += take;
                written += static_cast<int>(take / channels_);
                continue;
            }
            if (ended_ || !fill())
                break;
        }
        return written;
    }

    bool seek(double seconds) override {
        PROPVARIANT var;
        InitPropVariantFromInt64(static_cast<LONGLONG>(std::max(0.0, seconds) * 1e7), &var);
        const bool ok = SUCCEEDED(reader_->SetCurrentPosition(GUID_NULL, var));
        PropVariantClear(&var);
        pending_.clear();
        pendingPos_ = 0;
        ended_ = false;
        return ok;
    }

private:
    bool fill() {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        if (FAILED(reader_->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags,
                                       nullptr, &sample)) ||
            (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
            ended_ = true;
            return false;
        }
        pending_.clear();
        pendingPos_ = 0;
        if (!sample)
            return true; // gap / format change: try again
        ComPtr<IMFMediaBuffer> buffer;
        if (FAILED(sample->ConvertToContiguousBuffer(&buffer)))
            return true;
        BYTE* data = nullptr;
        DWORD length = 0;
        if (SUCCEEDED(buffer->Lock(&data, nullptr, &length))) {
            pending_.assign(reinterpret_cast<float*>(data), reinterpret_cast<float*>(data) + length / sizeof(float));
            buffer->Unlock();
        }
        return true;
    }

    ComPtr<IMFSourceReader> reader_;
    std::vector<float> pending_;
    std::size_t pendingPos_ = 0;
    double rate_ = 0.0, duration_ = 0.0;
    int channels_ = 0;
    bool ended_ = false;
};

std::string narrow(const wchar_t* w) {
    if (!w)
        return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(std::max(n - 1, 0)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr);
    return out;
}

#endif

} // namespace

std::string toUtf8(const std::filesystem::path& path) {
    const auto u8 = path.u8string();
    return {u8.begin(), u8.end()};
}

std::filesystem::path fromUtf8(std::string_view text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

std::unique_ptr<Decoder> Decoder::open(const std::filesystem::path& path, std::string& error) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) {
        error = "arquivo nao encontrado";
        return nullptr;
    }
    if (lower(toUtf8(path.extension())) == ".wav") {
        auto wav = std::make_unique<WavDecoder>();
        std::string wavError;
        if (wav->open(path, wavError))
            return wav;
        error = wavError;
    }
#ifdef _WIN32
    auto mf = std::make_unique<MfDecoder>();
    error.clear();
    if (mf->open(path, error))
        return mf;
#else
    if (error.empty())
        error = "nesta plataforma o player ainda so le WAV";
#endif
    return nullptr;
}

TrackInfo readTrackInfo(const std::filesystem::path& path) {
    TrackInfo info;
    info.path = toUtf8(path);
    info.title = toUtf8(path.stem());
#ifdef _WIN32
    ensureMf();
    ComPtr<IPropertyStore> store;
    if (SUCCEEDED(SHGetPropertyStoreFromParsingName(path.c_str(), nullptr, GPS_DEFAULT, IID_PPV_ARGS(&store)))) {
        auto text = [&](const PROPERTYKEY& key) {
            PROPVARIANT v;
            PropVariantInit(&v);
            std::string out;
            if (SUCCEEDED(store->GetValue(key, &v))) {
                if (v.vt == VT_LPWSTR)
                    out = narrow(v.pwszVal);
                else if (v.vt == (VT_VECTOR | VT_LPWSTR) && v.calpwstr.cElems > 0)
                    out = narrow(v.calpwstr.pElems[0]);
            }
            PropVariantClear(&v);
            return out;
        };
        if (auto t = text(PKEY_Title); !t.empty())
            info.title = t;
        info.artist = text(PKEY_Music_Artist);
        info.album = text(PKEY_Music_AlbumTitle);
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(store->GetValue(PKEY_Media_Duration, &v)) && v.vt == VT_UI8)
            info.duration = static_cast<double>(v.uhVal.QuadPart) / 1e7;
        PropVariantClear(&v);
    }
#endif
    if (info.duration <= 0.0) {
        std::string error;
        if (auto d = Decoder::open(path, error))
            info.duration = d->durationSeconds();
    }
    return info;
}

const std::vector<std::string>& supportedExtensions() {
#ifdef _WIN32
    static const std::vector<std::string> list{".mp3", ".m4a", ".aac", ".flac", ".wav", ".wma", ".alac",
                                               ".mp4", ".m4v", ".mov", ".wmv", ".3gp", ".ac3", ".ec3",
                                               ".opus", ".ogg", ".mkv", ".webm", ".avi", ".mpg", ".mpeg"};
#else
    static const std::vector<std::string> list{".wav"};
#endif
    return list;
}

bool isSupportedFile(const std::filesystem::path& path) {
    const auto ext = lower(toUtf8(path.extension()));
    const auto& list = supportedExtensions();
    return std::find(list.begin(), list.end(), ext) != list.end();
}

} // namespace eqx::media
