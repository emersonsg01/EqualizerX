#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

// Contract between the audio service (PluginSlot) and EqualizerXPluginHost.
//
// Every plug-in instance runs in its own host process (spec section 8: a
// crashing or hanging plug-in can never take the audio engine down). Audio is
// exchanged through a shared-memory block plus two auto-reset events:
//   service: write input, frames, ++requestSeq, signal "req", wait "done"
//   host:    process, doneSeq = requestSeq, signal "done"
// If the host misses the deadline the service plays the block dry and never
// blocks the device. Control commands (prepare, state, editor) go over a
// line-based named pipe, like the service's own IPC.
namespace eqx::plugins::protocol {

inline constexpr std::uint32_t kMagic = 0x50585145; // "EQXP"
inline constexpr std::uint32_t kVersion = 1;
inline constexpr int kMaxChannels = 8;
inline constexpr int kMaxFrames = 4096;

struct SharedBlock {
    std::uint32_t magic;
    std::uint32_t version;
    std::atomic<std::uint32_t> requestSeq;
    std::atomic<std::uint32_t> doneSeq;
    std::atomic<std::uint32_t> heartbeat; // host audio thread alive counter
    std::uint32_t frames;
    std::uint32_t channels;
    std::uint32_t latency; // plug-in latency in samples (host writes)
    float input[kMaxChannels * kMaxFrames];  // planar: channel * kMaxFrames + frame
    float output[kMaxChannels * kMaxFrames];
};
static_assert(std::atomic<std::uint32_t>::is_always_lock_free);

inline std::string mappingName(std::string_view instance) { return "Local\\EqxPlugin-" + std::string(instance) + "-shm"; }
inline std::string requestEventName(std::string_view instance) { return "Local\\EqxPlugin-" + std::string(instance) + "-req"; }
inline std::string doneEventName(std::string_view instance) { return "Local\\EqxPlugin-" + std::string(instance) + "-done"; }
inline std::string controlEndpoint(std::string_view instance) { return "EqualizerXPlugin-" + std::string(instance); }

// ---- base64 (plug-in state blobs travel as text over the pipe and in settings)

inline std::string base64Encode(std::string_view data) {
    static constexpr char kTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    std::size_t i = 0;
    for (; i + 2 < data.size(); i += 3) {
        const auto n = (std::uint32_t(std::uint8_t(data[i])) << 16) | (std::uint32_t(std::uint8_t(data[i + 1])) << 8) |
                       std::uint8_t(data[i + 2]);
        out += kTable[(n >> 18) & 63];
        out += kTable[(n >> 12) & 63];
        out += kTable[(n >> 6) & 63];
        out += kTable[n & 63];
    }
    if (i < data.size()) {
        std::uint32_t n = std::uint32_t(std::uint8_t(data[i])) << 16;
        if (i + 1 < data.size())
            n |= std::uint32_t(std::uint8_t(data[i + 1])) << 8;
        out += kTable[(n >> 18) & 63];
        out += kTable[(n >> 12) & 63];
        out += i + 1 < data.size() ? kTable[(n >> 6) & 63] : '=';
        out += '=';
    }
    return out;
}

inline bool base64Decode(std::string_view text, std::string& out) {
    auto value = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    out.clear();
    std::uint32_t buffer = 0;
    int bits = 0;
    for (char c : text) {
        if (c == '=')
            break;
        const int v = value(c);
        if (v < 0)
            return false;
        buffer = (buffer << 6) | static_cast<std::uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += static_cast<char>((buffer >> bits) & 0xFF);
        }
    }
    return true;
}

} // namespace eqx::plugins::protocol
