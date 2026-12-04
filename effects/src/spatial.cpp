#include "eqx/effects/spatial.hpp"

#include "eqx/dsp/math.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace eqx::effects {
namespace {

constexpr double kHeadRadius = 0.0875; // m
constexpr double kSpeedOfSound = 343.0; // m/s
constexpr double kAlphaMin = 0.1;
constexpr double kThetaMinDeg = 150.0;
constexpr double kDegToRad = dsp::kPi / 180.0;
// Binaural sum of two speakers doubles a centred (mono) signal at low
// frequencies; halving keeps voices at the same level as without the effect.
constexpr float kBinauralGain = 0.5f;

} // namespace

// ------------------------------------------------------------------ HRTF model

EarResponse earResponse(double azimuthDeg, bool rightEar, double elevationDeg) noexcept {
    const double az = azimuthDeg * kDegToRad;
    const double el = elevationDeg * kDegToRad;
    // Direction cosine between the source and the ear axis (x = right).
    const double x = std::cos(el) * std::sin(az);
    const double cosIncidence = std::clamp(rightEar ? x : -x, -1.0, 1.0);
    const double incidence = std::acos(cosIncidence); // 0 = straight into the ear

    // Woodworth ITD, offset so the nearest possible arrival is 0.
    const double ac = kHeadRadius / kSpeedOfSound;
    const double delay = incidence < dsp::kPi / 2 ? -ac * std::cos(incidence)
                                                  : ac * (incidence - dsp::kPi / 2);
    const double alpha = (1.0 + kAlphaMin / 2.0) +
                         (1.0 - kAlphaMin / 2.0) * std::cos(incidence / (kThetaMinDeg * kDegToRad) * dsp::kPi);
    return {delay + ac, alpha};
}

void HrtfSource::prepare(double sampleRate) {
    sampleRate_ = sampleRate;
    first_ = true;
    azimuth_ = elevation_ = 1e9f;
    reset();
}

void HrtfSource::reset() noexcept {
    ring_.fill(0.0f);
    write_ = 0;
    for (Ear* e : {&left_, &right_}) {
        e->x1 = e->y1 = 0.0f;
        e->delay = e->targetDelay;
    }
    pinna_.reset();
    rear_.reset();
}

void HrtfSource::updateEar(Ear& ear, const EarResponse& r) noexcept {
    const double w0 = kSpeedOfSound / kHeadRadius;
    const double k = 2.0 * sampleRate_;
    const double norm = 2.0 * w0 + k;
    ear.b0 = static_cast<float>((2.0 * w0 + r.alpha * k) / norm);
    ear.b1 = static_cast<float>((2.0 * w0 - r.alpha * k) / norm);
    ear.a1 = static_cast<float>((2.0 * w0 - k) / norm);
    ear.targetDelay = static_cast<float>(r.delaySeconds * sampleRate_);
    if (first_)
        ear.delay = ear.targetDelay;
}

void HrtfSource::setPosition(float azimuthDeg, float elevationDeg) noexcept {
    if (std::abs(azimuthDeg - azimuth_) < 0.01f && std::abs(elevationDeg - elevation_) < 0.01f)
        return;
    azimuth_ = azimuthDeg;
    elevation_ = elevationDeg;
    updateEar(left_, earResponse(azimuthDeg, false, elevationDeg));
    updateEar(right_, earResponse(azimuthDeg, true, elevationDeg));

    // Pinna notch rising with elevation; high-shelf cut for sources behind.
    const double notchHz = std::min(6000.0 + 50.0 * (elevationDeg + 40.0), sampleRate_ * 0.45);
    pinna_.setCoefficients(dsp::BiquadCoefficients::peaking(sampleRate_, notchHz, 2.0, -8.0));
    const double behind = std::max(0.0, -std::cos(azimuthDeg * kDegToRad) * std::cos(elevationDeg * kDegToRad));
    rear_.setCoefficients(dsp::BiquadCoefficients::highShelf(sampleRate_, std::min(4000.0, sampleRate_ * 0.4),
                                                             dsp::kButterworthQ, -5.0 * behind));
    first_ = false;
}

float HrtfSource::readDelayed(float delay) const noexcept {
    // 3rd-order Lagrange interpolation; +1 so the taps (i-1 .. i+2) all exist.
    const float d = delay + 1.0f;
    const int i = static_cast<int>(d);
    const float f = d - static_cast<float>(i);
    const float h0 = -f * (f - 1.0f) * (f - 2.0f) / 6.0f;
    const float h1 = (f + 1.0f) * (f - 1.0f) * (f - 2.0f) / 2.0f;
    const float h2 = -(f + 1.0f) * f * (f - 2.0f) / 2.0f;
    const float h3 = (f + 1.0f) * f * (f - 1.0f) / 6.0f;
    const auto at = [&](int k) { return ring_[static_cast<std::size_t>((write_ - 1 - k + 2 * kRing) % kRing)]; };
    return h0 * at(i - 1) + h1 * at(i) + h2 * at(i + 1) + h3 * at(i + 2);
}

void HrtfSource::process(const float* in, float* left, float* right, int n, float gain) noexcept {
    const float stepL = (left_.targetDelay - left_.delay) / static_cast<float>(std::max(n, 1));
    const float stepR = (right_.targetDelay - right_.delay) / static_cast<float>(std::max(n, 1));
    for (int i = 0; i < n; ++i) {
        ring_[static_cast<std::size_t>(write_)] = rear_.process(pinna_.process(in[i]));
        write_ = (write_ + 1) % kRing;
        left_.delay += stepL;
        right_.delay += stepR;

        for (auto [ear, out] : {std::pair{&left_, left}, std::pair{&right_, right}}) {
            const float x = readDelayed(ear->delay);
            const float y = ear->b0 * x + ear->b1 * ear->x1 - ear->a1 * ear->y1;
            ear->x1 = x;
            ear->y1 = y;
            out[i] += y * gain;
        }
    }
    left_.delay = left_.targetDelay;
    right_.delay = right_.targetDelay;
}

// ------------------------------------------------------------------ Room

void Room::prepare(double sampleRate) {
    sampleRate_ = sampleRate;
    const double scale = sampleRate / 48000.0 * 1.6; // longest room
    for (std::size_t i = 0; i < lines_.size(); ++i)
        lines_[i].assign(static_cast<std::size_t>(kBaseLengths[i] * scale) + 2, 0.0f);
    setShape(0.4f, 0.5f);
    reset();
}

void Room::reset() noexcept {
    for (auto& l : lines_)
        std::fill(l.begin(), l.end(), 0.0f);
    position_.fill(0);
    lowpass_.fill(0.0f);
}

void Room::setShape(float size, float damping) noexcept {
    const double lengthScale = (0.3 + 1.3 * size) * sampleRate_ / 48000.0;
    const double rt60 = 0.25 + 2.5 * size; // seconds
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        const int len = std::clamp(static_cast<int>(kBaseLengths[i] * lengthScale), 1,
                                   static_cast<int>(lines_[i].size()) - 1);
        length_[i] = len;
        feedback_[i] = static_cast<float>(std::pow(10.0, -3.0 * len / (rt60 * sampleRate_)));
    }
    damping_ = 0.05f + 0.8f * damping;
}

void Room::process(float in, float& outLeft, float& outRight) noexcept {
    std::array<float, 4> taps{};
    for (std::size_t i = 0; i < 4; ++i) {
        const auto& line = lines_[i];
        const int size = static_cast<int>(line.size());
        const int read = (position_[i] - length_[i] + size) % size;
        // Damping: one-pole low-pass inside the loop (highs die faster, like walls).
        lowpass_[i] = taps[i] = (1.0f - damping_) * line[static_cast<std::size_t>(read)] + damping_ * lowpass_[i];
    }
    // Householder feedback matrix: lossless, maximally diffuse.
    const float half = 0.5f * (taps[0] + taps[1] + taps[2] + taps[3]);
    for (std::size_t i = 0; i < 4; ++i) {
        auto& line = lines_[i];
        line[static_cast<std::size_t>(position_[i])] = in * 0.35f + (taps[i] - half) * feedback_[i];
        position_[i] = (position_[i] + 1) % static_cast<int>(line.size());
    }
    outLeft = taps[0] - taps[2] + 0.5f * taps[1];
    outRight = taps[1] - taps[3] + 0.5f * taps[2];
}

// ------------------------------------------------------------------ Spatial

float Spatial::speakerAzimuth(int channels, int index, float frontWidth) noexcept {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    switch (index) {
    case 0: return channels == 1 ? 0.0f : -frontWidth;
    case 1: return frontWidth;
    default: break;
    }
    switch (channels) {
    case 3: return 0.0f; // FC
    case 4: return index == 2 ? -110.0f : 110.0f;
    case 6: {
        constexpr std::array<float, 4> a{0.0f, 0.0f, -110.0f, 110.0f};
        return index == 3 ? nan : a[static_cast<std::size_t>(index - 2)];
    }
    case 8: {
        constexpr std::array<float, 6> a{0.0f, 0.0f, -150.0f, 150.0f, -90.0f, 90.0f};
        return index == 3 ? nan : a[static_cast<std::size_t>(index - 2)];
    }
    default: return 0.0f;
    }
}

void Spatial::onPrepare(const dsp::ProcessSpec& spec) {
    maxBlock_ = std::max(spec.maxBlockSize, 1);
    scratch_.assign(static_cast<std::size_t>(maxBlock_) * 8, 0.0f);
    for (auto& s : stereoSources_)
        s.prepare(spec.sampleRate);
    for (auto& s : multiSources_)
        s.prepare(spec.sampleRate);
    room_.prepare(spec.sampleRate);
    distanceGain_.reset(spec.sampleRate, 0.05, 1.0f);
    wet_.reset(spec.sampleRate, 0.05, 0.0f);
    balanceSmoothed_.reset(spec.sampleRate, 0.05, 0.0f);
}

void Spatial::onReset() noexcept {
    for (auto& s : stereoSources_)
        s.reset();
    for (auto& s : multiSources_)
        s.reset();
    room_.reset();
    air_.fill(0.0f);
    renderedFrames_ = 0;
}

void Spatial::renderMultichannel(const float* interleaved, int frames, int channels,
                                 const dsp::AudioBlock& stereo) noexcept {
    if (stereo.numChannels() < 2 || scratch_.empty())
        return;
    channels = std::clamp(channels, 1, 8);
    const float az = azimuth.get();
    const float el = elevation.get();
    const float w = width.get();
    float* outL = stereo.channel(0);
    float* outR = stereo.channel(1);
    std::fill(outL, outL + frames, 0.0f);
    std::fill(outR, outR + frames, 0.0f);

    for (int c = 0; c < channels; ++c) {
        const float a = speakerAzimuth(channels, c, w);
        if (!std::isnan(a))
            multiSources_[static_cast<std::size_t>(c)].setPosition(std::remainder(a + az, 360.0f), el);
    }
    for (int start = 0; start < frames; start += maxBlock_) {
        const int n = std::min(maxBlock_, frames - start);
        float* plane = scratch_.data();
        for (int c = 0; c < channels; ++c) {
            for (int i = 0; i < n; ++i)
                plane[i] = interleaved[static_cast<std::size_t>((start + i) * channels + c)];
            const float a = speakerAzimuth(channels, c, w);
            if (std::isnan(a)) { // LFE: not localised, both ears
                for (int i = 0; i < n; ++i) {
                    outL[start + i] += plane[i] * 0.7071f * kBinauralGain;
                    outR[start + i] += plane[i] * 0.7071f * kBinauralGain;
                }
            } else {
                multiSources_[static_cast<std::size_t>(c)].process(plane, outL + start, outR + start, n,
                                                                    kBinauralGain);
            }
        }
    }
    for (int c = 2; c < stereo.numChannels(); ++c)
        std::fill(stereo.channel(c), stereo.channel(c) + frames, 0.0f);
    renderedFrames_ = frames;
}

void Spatial::processBlock(dsp::AudioBlock& block) noexcept {
    const int n = block.numSamples();
    const int channels = block.numChannels();
    if (channels == 0 || scratch_.empty())
        return;

    // 1. Binaural virtual speakers (stereo pair only, unless already rendered from
    //    a multichannel source).
    const bool alreadyRendered = renderedFrames_ > 0;
    renderedFrames_ = std::max(0, renderedFrames_ - n);
    if (channels == 2 && !alreadyRendered && binaural.get() >= 0.5f) {
        const float az = azimuth.get();
        const float el = elevation.get();
        const float w = width.get();
        stereoSources_[0].setPosition(std::remainder(az - w, 360.0f), el);
        stereoSources_[1].setPosition(std::remainder(az + w, 360.0f), el);
        float* inL = scratch_.data();
        float* inR = inL + maxBlock_;
        std::copy(block.channel(0), block.channel(0) + n, inL);
        std::copy(block.channel(1), block.channel(1) + n, inR);
        std::fill(block.channel(0), block.channel(0) + n, 0.0f);
        std::fill(block.channel(1), block.channel(1) + n, 0.0f);
        stereoSources_[0].process(inL, block.channel(0), block.channel(1), n, kBinauralGain);
        stereoSources_[1].process(inR, block.channel(0), block.channel(1), n, kBinauralGain);
    }

    // 2. Distance (level + air absorption), room and balance.
    const float d = distance.get();
    distanceGain_.setTarget(std::clamp(1.0f / d, 0.05f, 1.41f));
    const double airHz = 20000.0 / (1.0 + 0.25 * std::max(0.0f, d - 1.0f));
    airCoef_ = d <= 1.0f ? 0.0f
                         : static_cast<float>(std::exp(-2.0 * dsp::kPi * std::min(airHz, spec().sampleRate * 0.45) /
                                                       spec().sampleRate));
    wet_.setTarget(room.get() * std::min(1.5f, 0.5f + d / 6.0f));
    balanceSmoothed_.setTarget(balance.get());
    room_.setShape(roomSize.get(), damping.get());

    const int stereoChannels = std::min(channels, 2);
    for (int i = 0; i < n; ++i) {
        const float g = distanceGain_.next();
        const float wet = wet_.next();
        const float bal = balanceSmoothed_.next();
        float mono = 0.0f;
        for (int c = 0; c < stereoChannels; ++c) {
            float& s = block.channel(c)[i];
            mono += s;
            air_[static_cast<std::size_t>(c)] = s + airCoef_ * (air_[static_cast<std::size_t>(c)] - s);
            s = air_[static_cast<std::size_t>(c)] * g;
        }
        float roomL = 0.0f, roomR = 0.0f;
        room_.process(mono / static_cast<float>(stereoChannels), roomL, roomR);
        if (stereoChannels == 2) {
            block.channel(0)[i] = (block.channel(0)[i] + roomL * wet) * std::min(1.0f, 1.0f - bal);
            block.channel(1)[i] = (block.channel(1)[i] + roomR * wet) * std::min(1.0f, 1.0f + bal);
        } else {
            block.channel(0)[i] += 0.5f * (roomL + roomR) * wet;
        }
    }
}

} // namespace eqx::effects
