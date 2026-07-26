#include "core/config.hpp"

#include <cstdlib>
#include <fstream>
#include <sstream>

#include "core/json.hpp"

namespace occam {
namespace {

Participation readParticipation(const json::Value& v, Participation fallback)
{
    Participation p = fallback;
    if (v.contains("ambient"))
        p.ambient = v["ambient"].asBool(fallback.ambient);
    if (v.contains("reactive"))
        p.reactive = v["reactive"].asBool(fallback.reactive);
    return p;
}

const char* effectName(AmbientEffect effect)
{
    return effect == AmbientEffect::Breathing ? "breathing" : "rainbow";
}

bool readEffect(const std::string& name, AmbientEffect& out)
{
    if (name == "rainbow")   { out = AmbientEffect::Rainbow;   return true; }
    if (name == "breathing") { out = AmbientEffect::Breathing; return true; }
    return false;
}

}  // namespace

const DeviceConfig* Config::find(const std::string& id) const
{
    for (const auto& device : devices)
        if (device.id == id)
            return &device;
    return nullptr;
}

Config Config::defaults()
{
    Config config;

    // Defaults mirror the hardware inventory table in CLAUDE.md.
    DeviceConfig ornata;
    ornata.id = "ornata_v2";
    ornata.participation = {true, true};

    DeviceConfig basilisk;
    basilisk.id = "basilisk_v3";
    basilisk.participation = {true, false};

    DeviceConfig leviathan;
    leviathan.id = "leviathan_pro";
    leviathan.participation = {true, true};

    config.devices = {ornata, basilisk, leviathan};
    return config;
}

bool parseConfig(const std::string& text, Config& out, std::string& error)
{
    json::Value root;
    if (!json::parse(text, root, error))
        return false;
    if (!root.isObject())
    {
        error = "top level of the config must be an object";
        return false;
    }

    Config config = Config::defaults();

    if (root.contains("tick_hz"))
    {
        config.tickHz = static_cast<int>(root["tick_hz"].asNumber(config.tickHz));
        if (config.tickHz < 1 || config.tickHz > 240)
        {
            error = "tick_hz must be between 1 and 240";
            return false;
        }
    }
    if (root.contains("brightness"))
        config.brightness = static_cast<float>(root["brightness"].asNumber(1.0));
    if (root.contains("ambient_period"))
        config.ambientPeriod =
            static_cast<float>(root["ambient_period"].asNumber(config.ambientPeriod));
    if (config.ambientPeriod <= 0.0f)
    {
        error = "ambient_period must be greater than zero";
        return false;
    }
    if (root.contains("ambient") &&
        !readEffect(root["ambient"].asString(), config.ambient))
    {
        error = "unknown ambient effect '" + root["ambient"].asString()
              + "' (expected 'rainbow' or 'breathing')";
        return false;
    }

    const json::Value& server = root["openrgb"];
    if (server.isObject())
    {
        if (server.contains("host"))
            config.openRgbHost = server["host"].asString(config.openRgbHost);
        if (server.contains("port"))
            config.openRgbPort =
                static_cast<std::uint16_t>(server["port"].asNumber(config.openRgbPort));
    }

    // Devices are merged onto the defaults rather than replacing them, so a
    // config that mentions one device does not silently disable the others.
    const json::Value& devices = root["devices"];
    if (devices.isObject())
    {
        for (const auto& [id, settings] : devices.members())
        {
            DeviceConfig* existing = nullptr;
            for (auto& device : config.devices)
                if (device.id == id)
                    existing = &device;

            if (existing == nullptr)
            {
                config.devices.push_back(DeviceConfig{});
                existing = &config.devices.back();
                existing->id = id;
            }

            if (!settings.isObject())
            {
                error = "device '" + id + "' must map to an object";
                return false;
            }
            existing->participation =
                readParticipation(settings, existing->participation);
            if (settings.contains("enabled"))
                existing->enabled = settings["enabled"].asBool(true);
            if (settings.contains("max_fps"))
                existing->maxFps = static_cast<int>(settings["max_fps"].asNumber(0));
            if (settings.contains("brightness"))
                existing->brightness =
                    static_cast<float>(settings["brightness"].asNumber(1.0));
        }
    }

    out = std::move(config);
    return true;
}

std::string defaultConfigPath()
{
    // Deliberately not using the Windows headers here: config.cpp is otherwise
    // platform-free, and the environment variable is all that is needed.
    const char* programData = std::getenv("ProgramData");
    if (programData == nullptr)
        return {};
    return std::string(programData) + "\\occam\\config.json";
}

bool loadConfig(const std::string& path, Config& out, std::string& error,
                bool* usedDefaults)
{
    if (usedDefaults != nullptr)
        *usedDefaults = false;

    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        // Not an error: a fresh install should run without a config file.
        out = Config::defaults();
        if (usedDefaults != nullptr)
            *usedDefaults = true;
        return true;
    }

    std::ostringstream buffer;
    buffer << file.rdbuf();
    if (!parseConfig(buffer.str(), out, error))
    {
        error = path + ": " + error;
        return false;
    }
    return true;
}

std::string toJson(const Config& config)
{
    std::ostringstream out;
    out << "{\n";
    out << "    \"tick_hz\": " << config.tickHz << ",\n";
    out << "    \"ambient\": \"" << effectName(config.ambient) << "\",\n";
    out << "    \"ambient_period\": " << config.ambientPeriod << ",\n";
    out << "    \"brightness\": " << config.brightness << ",\n";
    out << "    \"openrgb\": { \"host\": \"" << config.openRgbHost
        << "\", \"port\": " << config.openRgbPort << " },\n";
    out << "    \"devices\": {\n";

    for (std::size_t i = 0; i < config.devices.size(); ++i)
    {
        const DeviceConfig& device = config.devices[i];
        out << "        \"" << device.id << "\": { "
            << "\"ambient\": " << (device.participation.ambient ? "true" : "false")
            << ", \"reactive\": " << (device.participation.reactive ? "true" : "false")
            << ", \"enabled\": " << (device.enabled ? "true" : "false");
        if (device.maxFps > 0)
            out << ", \"max_fps\": " << device.maxFps;
        if (device.brightness != 1.0f)
            out << ", \"brightness\": " << device.brightness;
        out << " }" << (i + 1 < config.devices.size() ? "," : "") << "\n";
    }

    out << "    }\n}\n";
    return out.str();
}

}  // namespace occam
