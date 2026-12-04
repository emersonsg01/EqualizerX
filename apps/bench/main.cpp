// eqx_bench - performance measurements (spec Phase 09).
//
//   eqx_bench                 DSP cost per 10 ms block, per effect and for the whole chain
//   eqx_bench --soak <min>    long run of the engine (null audio backend, 3 outputs):
//                             underruns, drift and memory every 10 s
//
// Build it in Release; Debug numbers are 10-30x slower and meaningless.
#include "eqx/audio/audio_engine.hpp"
#include "eqx/audio/device_chain.hpp"
#include "eqx/dsp/resampler.hpp"
#include "eqx/effects/spatial.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

using namespace eqx;
using Clock = std::chrono::steady_clock;

namespace {

constexpr double kRate = 48000.0;
constexpr int kFrames = 480; // 10 ms

double workingSetMb() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc{};
    GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc));
    return static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
#else
    return 0.0;
#endif
}

void fillNoise(dsp::AudioBuffer& b, std::uint32_t& seed) {
    for (int c = 0; c < b.numChannels(); ++c)
        for (int i = 0; i < b.numSamples(); ++i) {
            seed = seed * 1664525u + 1013904223u;
            b.channel(c)[i] = (static_cast<float>(seed >> 8) / 16777216.0f - 0.5f) * 0.5f;
        }
}

// Runs `process` on 10 ms stereo blocks; prints microseconds per block and
// how much of the 10 ms real-time budget it uses.
void measure(const char* name, int channels, const std::function<void(dsp::AudioBlock)>& process) {
    dsp::AudioBuffer buffer(channels, kFrames);
    std::uint32_t seed = 1;
    for (int i = 0; i < 200; ++i) { // warm up
        fillNoise(buffer, seed);
        process(buffer.block());
    }
    constexpr int blocks = 6000; // 60 s of audio
    double total = 0.0;
    for (int i = 0; i < blocks; ++i) {
        fillNoise(buffer, seed);
        const auto t0 = Clock::now();
        process(buffer.block());
        total += std::chrono::duration<double, std::micro>(Clock::now() - t0).count();
    }
    const double perBlock = total / blocks;
    std::printf("  %-34s %8.1f us/bloco  %6.2f%% do tempo real  (%5.0fx)\n", name, perBlock,
                perBlock / 100.0, 10000.0 / perBlock);
}

void dspBenchmarks() {
    std::printf("Custo de DSP por bloco de 10 ms (48 kHz, estereo):\n");
    auto chainWith = [](std::vector<std::pair<std::string, float>> params) {
        auto chain = std::make_shared<audio::DeviceChain>();
        std::string ignored;
        for (const auto& [p, v] : params)
            chain->setParameter(p, v, ignored);
        chain->prepare({kRate, kFrames, 2});
        return chain;
    };
    struct Case {
        const char* name;
        std::vector<std::pair<std::string, float>> params;
    };
    std::vector<std::pair<std::string, float>> eq16;
    for (int b = 1; b <= 16; ++b)
        eq16.emplace_back("eq.band" + std::to_string(b) + ".gain", (b % 2 ? 3.0f : -3.0f));
    std::vector<std::pair<std::string, float>> everything = eq16;
    for (const char* e : {"bass_boost", "bass_enhancer", "treble_enhancer", "loudness", "surround", "spatial",
                          "compressor", "limiter"})
        everything.emplace_back(std::string(e) + ".enabled", 1.0f);

    const std::vector<Case> cases = {
        {"cadeia padrao (transparente)", {}},
        {"EQ 16 bandas ativas", eq16},
        {"bass boost", {{"bass_boost.enabled", 1}}},
        {"intensificador de graves", {{"bass_enhancer.enabled", 1}}},
        {"intensificador de agudos", {{"treble_enhancer.enabled", 1}}},
        {"loudness", {{"loudness.enabled", 1}}},
        {"surround", {{"surround.enabled", 1}}},
        {"espacial (binaural + sala)", {{"spatial.enabled", 1}}},
        {"compressor", {{"compressor.enabled", 1}}},
        {"limitador", {{"limiter.enabled", 1}}},
        {"TUDO ligado + EQ 16 bandas", everything},
    };
    for (const auto& c : cases) {
        auto chain = chainWith(c.params);
        measure(c.name, 2, [&](dsp::AudioBlock b) { chain->process(b, 1.0f); });
    }

    // Sample-rate conversion (per output with a different rate) and 5.1 binaural.
    dsp::Resampler resampler;
    resampler.prepare(2, 44100.0, kRate, kFrames);
    std::vector<float> in(static_cast<std::size_t>(resampler.maxInputFrames(kFrames)) * 2, 0.1f);
    std::vector<float> out(static_cast<std::size_t>(kFrames) * 2);
    measure("conversao 44,1 -> 48 kHz (ASRC)", 2, [&](dsp::AudioBlock) {
        resampler.process(in.data(), resampler.inputFramesNeeded(kFrames), out.data(), kFrames);
    });
    effects::Spatial spatial;
    spatial.prepare({kRate, kFrames, 2});
    std::vector<float> surround51(static_cast<std::size_t>(kFrames) * 6, 0.1f);
    measure("5.1 -> fones binaural", 2, [&](dsp::AudioBlock b) {
        spatial.renderMultichannel(surround51.data(), kFrames, 6, b);
        spatial.process(b);
    });
}

int soak(int minutes) {
    std::printf("Teste prolongado: %d min, motor com backend nulo, tom -> 3 saidas (48k, 44.1k, 48k+drift)\n", minutes);
    audio::AudioEngine engine(backends::createNullBackend());
    std::string error;
    for (const char* p : {"eq.band4.gain", "eq.band12.gain"})
        engine.setParameter("all", p, 4.0f, error);
    engine.setParameter("all", "compressor.enabled", 1.0f, error);
    engine.setParameter("all", "spatial.enabled", 1.0f, error);
    if (!engine.startRoute("capture:default", {"0", "2", "4"}, error)) {
        std::fprintf(stderr, "erro: %s\n", error.c_str());
        return 1;
    }
    const auto start = Clock::now();
    const double startMem = workingSetMb();
    bool ok = true;
    while (Clock::now() - start < std::chrono::minutes(minutes)) {
        std::this_thread::sleep_for(std::chrono::seconds(10));
        const auto st = engine.routeStatus();
        const double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
        std::printf("  %6.0f s | mem %6.1f MB", elapsed, workingSetMb());
        for (const auto& o : st.outputs) {
            std::printf(" | %s: falhas=%llu drift=%+.0fppm", o.deviceName.c_str(),
                        static_cast<unsigned long long>(o.underruns), o.driftPpm);
            ok = ok && o.running;
        }
        std::printf("\n");
        std::fflush(stdout);
    }
    const auto st = engine.routeStatus();
    std::uint64_t underruns = 0;
    for (const auto& o : st.outputs)
        underruns += o.underruns;
    const double growth = workingSetMb() - startMem;
    std::printf("Resultado: %s | falhas totais=%llu | memoria %+.1f MB\n", ok ? "saidas ativas" : "SAIDA PAROU",
                static_cast<unsigned long long>(underruns), growth);
    return ok && growth < 20.0 ? 0 : 2;
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], "--soak") == 0)
            return soak(std::max(1, std::atoi(argv[i + 1])));
#ifndef NDEBUG
    std::printf("AVISO: build Debug - os numeros nao representam o desempenho real.\n\n");
#endif
    dspBenchmarks();
    return 0;
}
