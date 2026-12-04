#pragma once

#include "eqx/dsp/processor.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace eqx::plugins {

// Where TesseractEqualizerPluginHost lives (default: next to the running executable).
void setHostExecutable(std::filesystem::path path);
[[nodiscard]] std::filesystem::path hostExecutable();

// One plug-in insert in a device chain. The plug-in itself runs in a separate
// EqualizerXPluginHost process (isolation); this processor ships each block to
// it and back within a deadline. Missed deadline, hang or crash: the block
// plays dry, the problem is counted and supervise() restarts the host with the
// last known state.
class PluginSlot final : public dsp::Processor {
public:
    struct Info {
        bool loaded = false;   // a plug-in is assigned to this slot
        bool running = false;  // its host is up and processing
        std::string path, cid, name, vendor;
        std::string error;     // last load / crash problem
        int latency = 0;       // samples
        std::uint64_t timeouts = 0;
        std::uint32_t crashes = 0;
    };

    dsp::Parameter mix{"mix", "", 0.0f, 1.0f, 1.0f};

    explicit PluginSlot(std::string id);
    ~PluginSlot() override;

    [[nodiscard]] std::string_view id() const noexcept override { return id_; }
    [[nodiscard]] std::span<dsp::Parameter* const> parameters() noexcept override { return params_; }

    // Non-audio threads. cid empty = first effect in the module. state = base64
    // blob from saveState() (optional).
    bool load(const std::string& path, const std::string& cid, std::string& error,
              const std::string& state = {});
    void unload();
    bool openEditor(std::string& error);
    // Asks the host for the plug-in state (base64); falls back to the last known one.
    [[nodiscard]] std::optional<std::string> saveState();
    [[nodiscard]] Info info() const;
    // Called periodically by the engine supervisor: detects a dead host and
    // restarts it (with backoff).
    void supervise();

protected:
    void onPrepare(const dsp::ProcessSpec& spec) override;
    void processBlock(dsp::AudioBlock& block) noexcept override;

private:
    struct Impl;
    std::string id_;
    std::array<dsp::Parameter*, 1> params_{&mix};
    std::unique_ptr<Impl> impl_;
};

// ---- discovery

struct PluginDescription {
    std::string path;     // module (.vst3)
    std::string cid;      // class id (hex)
    std::string name;
    std::string vendor;
    std::string version;
    std::string category; // VST3 sub-categories, e.g. "Fx|EQ"
};

// Default VST3 folders of this platform (e.g. C:\Program Files\Common Files\VST3).
[[nodiscard]] std::vector<std::filesystem::path> defaultPluginFolders();
// Finds .vst3 modules under `folders` and lists their effects. Each module is
// inspected by the host in its own process, so a broken plug-in cannot crash
// the scan. errors receives one line per module that failed.
[[nodiscard]] std::vector<PluginDescription> scanPlugins(const std::vector<std::filesystem::path>& folders,
                                                         std::vector<std::string>& errors);
// Lists the effects of one module (also runs in the host).
[[nodiscard]] std::vector<PluginDescription> scanModule(const std::filesystem::path& module, std::string& error);

} // namespace eqx::plugins
