#include "eqx/backends/audio_backend.hpp"

namespace eqx::backends {

#ifdef _WIN32
std::unique_ptr<AudioBackend> createWasapiBackend(); // wasapi_backend.cpp
#endif

std::unique_ptr<AudioBackend> createSystemBackend() {
#ifdef _WIN32
    return createWasapiBackend();
#else
    // Core Audio (macOS) and PipeWire (Linux) backends arrive in phase 03.
    return createNullBackend();
#endif
}

} // namespace eqx::backends
