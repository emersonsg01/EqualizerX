#pragma once

// Acoustic latency measurement for output alignment (spec 5.3 "Sincronizado").
//
// Plays a short logarithmic sweep on one output while recording a microphone,
// then finds the sweep in the recording by FFT cross-correlation. The result
// includes everything the device adds (Bluetooth link, TV processing, speaker
// distance). Offsets common to every measurement (Windows buffers, microphone
// path) cancel out when outputs are compared with each other, which is all the
// alignment needs.

#include "eqx/backends/audio_backend.hpp"

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace eqx::audio {

// The probe signal: 300 Hz -> 6 kHz exponential sweep, 250 ms, -10 dBFS, faded edges.
[[nodiscard]] std::vector<float> makeProbeSweep(double sampleRate);

struct SignalMatch {
    double offsetSamples = 0.0; // start of the template inside the recording (sub-sample)
    double confidence = 0.0;    // correlation peak / median correlation level
};

// Finds `templ` in recording[searchFrom, searchTo) by cross-correlation.
// Returns nullopt when the peak is not clearly above the background. With pure
// noise the largest of ~10^5 correlation values sits ~6.5x above the median, so
// the threshold must be well above that.
[[nodiscard]] std::optional<SignalMatch> findSignal(std::span<const float> recording,
                                                    std::span<const float> templ, int searchFrom,
                                                    int searchTo, double minConfidence = 12.0);

struct ProbeResult {
    double latencyMs = 0.0; // relative value: compare between outputs
    double confidence = 0.0;
};

// Blocking (~2.5 s). Opens its own streams on `output` and `microphone`.
[[nodiscard]] std::optional<ProbeResult> probeOutputLatency(backends::AudioBackend& backend,
                                                            const backends::DeviceInfo& output,
                                                            const backends::DeviceInfo& microphone,
                                                            std::string& error);

} // namespace eqx::audio
