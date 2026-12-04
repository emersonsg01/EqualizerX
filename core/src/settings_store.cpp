#include "eqx/audio/settings_store.hpp"

#include <nlohmann/json.hpp>

#include <cstdlib>
#include <fstream>
#include <system_error>

namespace eqx::audio {
namespace {

using json = nlohmann::json;

std::filesystem::path env(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr && *value != '\0' ? std::filesystem::path(value) : std::filesystem::path();
}

json pluginsToJson(const std::map<std::string, SavedPlugin>& plugins) {
    json out = json::object();
    for (const auto& [slot, p] : plugins)
        out[slot] = {{"path", p.path}, {"cid", p.cid}, {"name", p.name}, {"state", p.state}};
    return out;
}

std::map<std::string, SavedPlugin> pluginsFromJson(const json& entry) {
    std::map<std::string, SavedPlugin> out;
    if (const auto plugins = entry.find("plugins"); plugins != entry.end() && plugins->is_object())
        for (const auto& [slot, p] : plugins->items())
            out[slot] = {p.value("path", std::string()), p.value("cid", std::string()),
                         p.value("name", std::string()), p.value("state", std::string())};
    return out;
}

json parametersToJson(const std::map<std::string, float>& parameters) {
    json params = json::object();
    for (const auto& [key, value] : parameters)
        params[key] = value;
    return params;
}

std::map<std::string, float> parametersFromJson(const json& entry) {
    std::map<std::string, float> out;
    if (const auto params = entry.find("parameters"); params != entry.end() && params->is_object())
        for (const auto& [key, value] : params->items())
            if (value.is_number())
                out[key] = value.get<float>();
    return out;
}

json presetToJson(const Preset& preset) {
    return {{"parameters", parametersToJson(preset.parameters)}, {"plugins", pluginsToJson(preset.plugins)}};
}

} // namespace

std::string exportPreset(const std::string& name, const Preset& preset) {
    json j = presetToJson(preset);
    j["format"] = "EqualizerX preset";
    j["version"] = Settings::kVersion;
    j["name"] = name;
    return j.dump(2);
}

std::optional<Preset> importPreset(const std::string& text, std::string& error) {
    try {
        const json j = json::parse(text);
        if (!j.is_object() || !j.contains("parameters")) {
            error = "o arquivo nao e um preset do EqualizerX";
            return std::nullopt;
        }
        return Preset{parametersFromJson(j), pluginsFromJson(j)};
    } catch (const std::exception& e) {
        error = std::string("preset invalido: ") + e.what();
        return std::nullopt;
    }
}

std::filesystem::path defaultSettingsPath() {
#ifdef _WIN32
    std::filesystem::path base = env("LOCALAPPDATA");
#elif defined(__APPLE__)
    std::filesystem::path base = env("HOME") / "Library" / "Application Support";
#else
    std::filesystem::path base = env("XDG_CONFIG_HOME");
    if (base.empty())
        base = env("HOME") / ".config";
#endif
    const auto folder = base / "Tesseract Studio" / "Tesseract Equalizer";
    // Settings of the versions named "EqualizerX": copied once, the old folder stays.
    const auto old = base / "Tesseract Studio" / "EqualizerX";
    std::error_code ec;
    if (!std::filesystem::exists(folder / "settings.json", ec) && std::filesystem::exists(old / "settings.json", ec)) {
        std::filesystem::create_directories(folder, ec);
        for (const char* name : {"settings.json", "remote.json"})
            if (std::filesystem::exists(old / name, ec))
                std::filesystem::copy_file(old / name, folder / name, std::filesystem::copy_options::skip_existing, ec);
    }
    return folder / "settings.json";
}

bool saveSettings(const Settings& settings, const std::filesystem::path& path, std::string& error) {
    json root;
    root["version"] = Settings::kVersion;
    root["master"] = {{"gain", settings.masterGainDb}, {"mute", settings.masterMute}};
    json devices = json::object();
    for (const auto& [id, profile] : settings.devices) {
        devices[id] = {{"name", profile.name},
                       {"parameters", parametersToJson(profile.parameters)},
                       {"plugins", pluginsToJson(profile.plugins)}};
    }
    root["devices"] = devices;
    json presets = json::object();
    for (const auto& [name, preset] : settings.presets)
        presets[name] = presetToJson(preset);
    root["presets"] = presets;
    root["route"] = {{"source", settings.route.source},
                     {"outputs", settings.route.outputs},
                     {"active", settings.route.active}};

    std::error_code ec;
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path(), ec);

    auto temporary = path;
    temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) {
            error = "nao foi possivel gravar " + temporary.string();
            return false;
        }
        out << root.dump(2);
        if (!out.good()) {
            error = "falha ao gravar " + temporary.string();
            return false;
        }
    }
    std::filesystem::rename(temporary, path, ec); // atomic replace on the same volume
    if (ec) {
        error = "nao foi possivel substituir " + path.string() + ": " + ec.message();
        return false;
    }
    return true;
}

std::optional<Settings> loadSettings(const std::filesystem::path& path, std::string& error) {
    error.clear();
    std::error_code ec;
    if (!std::filesystem::exists(path, ec))
        return std::nullopt;

    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "nao foi possivel ler " + path.string();
        return std::nullopt;
    }
    try {
        const json root = json::parse(in);
        Settings settings;
        if (const auto master = root.find("master"); master != root.end()) {
            settings.masterGainDb = master->value("gain", 0.0f);
            settings.masterMute = master->value("mute", false);
        }
        if (const auto devices = root.find("devices"); devices != root.end() && devices->is_object()) {
            for (const auto& [id, entry] : devices->items()) {
                DeviceProfile profile;
                profile.name = entry.value("name", std::string());
                profile.parameters = parametersFromJson(entry);
                profile.plugins = pluginsFromJson(entry);
                settings.devices[id] = std::move(profile);
            }
        }
        if (const auto presets = root.find("presets"); presets != root.end() && presets->is_object())
            for (const auto& [name, entry] : presets->items())
                settings.presets[name] = Preset{parametersFromJson(entry), pluginsFromJson(entry)};
        if (const auto route = root.find("route"); route != root.end() && route->is_object()) {
            settings.route.source = route->value("source", std::string());
            settings.route.outputs = route->value("outputs", std::vector<std::string>());
            settings.route.active = route->value("active", false);
        }
        return settings;
    } catch (const std::exception& e) {
        error = "configuracoes corrompidas em " + path.string() + ": " + e.what();
        return std::nullopt;
    }
}

} // namespace eqx::audio
