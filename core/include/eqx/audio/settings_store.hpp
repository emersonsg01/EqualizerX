#pragma once

// Persistent settings of the audio service (spec section 14): one profile per
// device with every chain parameter, the master volume and the last route.
// Stored as JSON (human-readable, easy to back up or move between machines).

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace eqx::audio {

// A plug-in assigned to a chain slot ("plugin1", "plugin2").
struct SavedPlugin {
    std::string path;  // .vst3 module
    std::string cid;   // class id
    std::string name;
    std::string state; // base64 blob from the plug-in
};

struct DeviceProfile {
    std::string name;                         // last known friendly name
    std::map<std::string, float> parameters;  // "<processor>.<parameter>" -> value
    std::map<std::string, SavedPlugin> plugins; // slot id -> plug-in
};

// Named sound profile (spec 12.1 "Presets"): everything a device chain holds,
// applicable to any device.
struct Preset {
    std::map<std::string, float> parameters;
    std::map<std::string, SavedPlugin> plugins;
};

struct SavedRoute {
    std::string source;               // e.g. "system", "app:spotify.exe", "loopback:<id>"
    std::vector<std::string> outputs; // device ids
    bool active = false;              // was playing when last saved
};

struct Settings {
    static constexpr int kVersion = 1;
    float masterGainDb = 0.0f;
    bool masterMute = false;
    std::map<std::string, DeviceProfile> devices; // by device id
    SavedRoute route;
    std::map<std::string, Preset> presets; // name -> preset
};

// %LOCALAPPDATA%\Tesseract Studio\Tesseract Equalizer\settings.json on Windows,
// ~/Library/Application Support/... on macOS, $XDG_CONFIG_HOME (~/.config)/... on Linux.
[[nodiscard]] std::filesystem::path defaultSettingsPath();

// Writes atomically (temporary file + rename): a crash never leaves a broken file.
bool saveSettings(const Settings& settings, const std::filesystem::path& path, std::string& error);

// nullopt with an empty error when the file does not exist yet; nullopt with an
// error message when it is unreadable or corrupt (the caller keeps defaults).
[[nodiscard]] std::optional<Settings> loadSettings(const std::filesystem::path& path, std::string& error);

// Preset files (.eqxpreset, JSON) to share sound profiles between machines.
[[nodiscard]] std::string exportPreset(const std::string& name, const Preset& preset);
[[nodiscard]] std::optional<Preset> importPreset(const std::string& text, std::string& error);

} // namespace eqx::audio
