#include "eqx/effects/equalizer.hpp"

#include "eqx/dsp/math.hpp"

#include <cmath>
#include <format>
#include <string>

namespace eqx::effects {
namespace {

constexpr float kLowestHz = 25.0f;
constexpr float kHighestHz = 18000.0f;
constexpr float kDefaultQ = 1.41f;

struct BandIds {
    std::string gain, frequency, q, type, enabled;
};

// Parameter keeps string_views, so ids live in static storage.
const std::array<BandIds, Equalizer::kBands>& bandIds() {
    static const auto ids = [] {
        std::array<BandIds, Equalizer::kBands> result;
        for (int i = 0; i < Equalizer::kBands; ++i) {
            const auto prefix = std::format("band{}.", i + 1);
            result[static_cast<std::size_t>(i)] = {prefix + "gain", prefix + "frequency",
                                                    prefix + "q", prefix + "type",
                                                    prefix + "enabled"};
        }
        return result;
    }();
    return ids;
}

} // namespace

Equalizer::Band::Band(int index)
    : gain(bandIds()[static_cast<std::size_t>(index)].gain, "dB", -24.0f, 24.0f, 0.0f),
      frequency(bandIds()[static_cast<std::size_t>(index)].frequency, "Hz", 20.0f, 20000.0f,
                defaultFrequency(index)),
      q(bandIds()[static_cast<std::size_t>(index)].q, "", 0.1f, 10.0f, kDefaultQ),
      type(bandIds()[static_cast<std::size_t>(index)].type, "", 0.0f,
           static_cast<float>(kFilterTypeCount - 1), 0.0f),
      enabled(bandIds()[static_cast<std::size_t>(index)].enabled, "", 0.0f, 1.0f, 1.0f) {}

Equalizer::Equalizer() {
    params_.push_back(&preamp);
    for (int i = 0; i < kBands; ++i) {
        bands_[static_cast<std::size_t>(i)] = std::make_unique<Band>(i);
        Band& b = *bands_[static_cast<std::size_t>(i)];
        params_.insert(params_.end(), {&b.gain, &b.frequency, &b.q, &b.type, &b.enabled});
    }
}

float Equalizer::defaultFrequency(int index) noexcept {
    const float t = static_cast<float>(index) / static_cast<float>(kBands - 1);
    return kLowestHz * std::pow(kHighestHz / kLowestHz, t);
}

std::string_view Equalizer::filterTypeName(FilterType type) noexcept {
    switch (type) {
    case FilterType::Peaking: return "peaking";
    case FilterType::LowShelf: return "low_shelf";
    case FilterType::HighShelf: return "high_shelf";
    case FilterType::LowPass: return "low_pass";
    case FilterType::HighPass: return "high_pass";
    case FilterType::BandPass: return "band_pass";
    case FilterType::Notch: return "notch";
    case FilterType::AllPass: return "all_pass";
    }
    return "?";
}

bool Equalizer::isGainType(int type) noexcept {
    return type == static_cast<int>(FilterType::Peaking) ||
           type == static_cast<int>(FilterType::LowShelf) ||
           type == static_cast<int>(FilterType::HighShelf);
}

dsp::BiquadCoefficients Equalizer::design(int type, double sampleRate, double freq, double q,
                                          double gainDb) {
    using C = dsp::BiquadCoefficients;
    switch (static_cast<FilterType>(type)) {
    case FilterType::Peaking: return C::peaking(sampleRate, freq, q, gainDb);
    case FilterType::LowShelf: return C::lowShelf(sampleRate, freq, q, gainDb);
    case FilterType::HighShelf: return C::highShelf(sampleRate, freq, q, gainDb);
    case FilterType::LowPass: return C::lowPass(sampleRate, freq, q);
    case FilterType::HighPass: return C::highPass(sampleRate, freq, q);
    case FilterType::BandPass: return C::bandPass(sampleRate, freq, q);
    case FilterType::Notch: return C::notch(sampleRate, freq, q);
    case FilterType::AllPass: return C::allPass(sampleRate, freq, q);
    }
    return {};
}

double Equalizer::magnitudeDbAt(double freq) const {
    const double sampleRate = spec().sampleRate;
    double db = preamp.get();
    for (const auto& b : bands_) {
        if (b->enabled.get() < 0.5f)
            continue;
        const int type = static_cast<int>(std::lround(b->type.get()));
        db += design(type, sampleRate, b->frequency.get(), b->q.get(), b->gain.get())
                  .magnitudeDbAt(freq, sampleRate);
    }
    return db;
}

void Equalizer::onPrepare(const dsp::ProcessSpec& spec) {
    for (int i = 0; i < kBands; ++i)
        state_[static_cast<std::size_t>(i)].gain.reset(spec.sampleRate, 0.05,
                                                       band(i).gain.get());
    preampGain_.reset(spec.sampleRate, 0.05, dsp::dbToGain(preamp.get()));
}

void Equalizer::onReset() noexcept {
    for (auto& channel : filters_)
        for (auto& filter : channel)
            filter.reset();
    for (auto& s : state_) {
        s.gain.snapToTarget();
        s.dirty = true;
        s.type = -1;
    }
    preampGain_.snapToTarget();
}

void Equalizer::processBlock(dsp::AudioBlock& block) noexcept {
    const double sampleRate = spec().sampleRate;
    const int channels = block.numChannels();

    // Pick up parameter changes.
    for (int b = 0; b < kBands; ++b) {
        Band& params = band(b);
        BandState& s = state_[static_cast<std::size_t>(b)];
        s.gain.setTarget(params.gain.get());

        const float freq = params.frequency.get();
        const float q = params.q.get();
        const int type = static_cast<int>(std::lround(params.type.get()));
        const bool enabled = params.enabled.get() >= 0.5f;
        if (freq != s.frequency || q != s.q || type != s.type || enabled != s.enabled) {
            s.frequency = freq;
            s.q = q;
            s.type = type;
            s.enabled = enabled;
            s.dirty = true;
        }
    }
    preampGain_.setTarget(dsp::dbToGain(preamp.get()));

    const int n = block.numSamples();
    for (int start = 0; start < n; start += dsp::kControlInterval) {
        const int len = std::min(dsp::kControlInterval, n - start);

        for (int b = 0; b < kBands; ++b) {
            BandState& s = state_[static_cast<std::size_t>(b)];
            if (!s.dirty && !s.gain.isSmoothing())
                continue;

            const float gainDb = s.gain.skip(len);
            const bool identity = !s.enabled || (isGainType(s.type) && gainDb == 0.0f &&
                                                 !s.gain.isSmoothing());
            if (!identity) {
                const auto c = design(s.type, sampleRate, s.frequency, s.q, gainDb);
                for (int ch = 0; ch < channels; ++ch) {
                    auto& filter = filters_[static_cast<std::size_t>(ch)][static_cast<std::size_t>(b)];
                    if (s.identity)
                        filter.reset(); // re-entering the chain: clear stale state
                    filter.setCoefficients(c);
                }
            }
            s.identity = identity;
            s.dirty = false;
        }

        const float g0 = preampGain_.current();
        const float g1 = preampGain_.skip(len);

        for (int ch = 0; ch < channels; ++ch) {
            float* data = block.channel(ch) + start;
            if (g0 != 1.0f || g1 != 1.0f)
                for (int i = 0; i < len; ++i)
                    data[i] *= g0 + (g1 - g0) * static_cast<float>(i + 1) / static_cast<float>(len);
        }
        // Band by band over the chunk (cascade order unchanged); channel pairs together.
        for (int b = 0; b < kBands; ++b) {
            if (state_[static_cast<std::size_t>(b)].identity)
                continue;
            const auto band = static_cast<std::size_t>(b);
            int ch = 0;
            for (; ch + 1 < channels; ch += 2)
                dsp::Biquad::processStereo(filters_[static_cast<std::size_t>(ch)][band],
                                           filters_[static_cast<std::size_t>(ch + 1)][band],
                                           block.channel(ch) + start, block.channel(ch + 1) + start, len);
            if (ch < channels)
                filters_[static_cast<std::size_t>(ch)][band].processBlock(block.channel(ch) + start, len);
        }
    }
}

} // namespace eqx::effects
