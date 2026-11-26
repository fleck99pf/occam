#include "app_state.hpp"

#include <windows.h>

#include <fstream>
#include <sstream>

#include "core/json.hpp"

namespace occam {
namespace {

std::string narrow(const std::wstring& wide)
{
    if (wide.empty())
        return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(),
                                         static_cast<int>(wide.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()),
                        out.data(), size, nullptr, nullptr);
    return out;
}

}  // namespace

std::string AppState::path()
{
    wchar_t buffer[MAX_PATH]{};
    const DWORD length =
        GetEnvironmentVariableW(L"APPDATA", buffer, static_cast<DWORD>(MAX_PATH));
    if (length == 0 || length >= MAX_PATH)
        return {};

    std::wstring directory = std::wstring(buffer, length) + L"\\occam";
    // Fine if it already exists; only a real failure matters.
    if (!CreateDirectoryW(directory.c_str(), nullptr)
        && GetLastError() != ERROR_ALREADY_EXISTS)
        return {};

    return narrow(directory + L"\\state.json");
}

AppState AppState::load()
{
    AppState state;

    const std::string file = path();
    if (file.empty())
        return state;

    std::ifstream input(file, std::ios::binary);
    if (!input)
        return state;  // first run

    std::ostringstream buffer;
    buffer << input.rdbuf();
    return parse(buffer.str());
}

AppState AppState::parse(const std::string& text)
{
    AppState state;

    json::Value root;
    std::string error;
    if (!json::parse(text, root, error) || !root.isObject())
        return state;  // corrupt state is not worth failing over

    state.profileId = root["profile"].asString();

    // Kept raw: which ids are real profiles is the menu's business, not this
    // file's. Non-strings are skipped rather than failing the whole load.
    for (const json::Value& item : root["pinned"].items())
        if (item.type() == json::Value::Type::String)
            state.pinned.push_back(item.asString());
    return state;
}

std::string AppState::serialize() const
{
    // Ids are plain ASCII identifiers chosen in profiles.cpp, so no escaping.
    std::string out = "{\n    \"profile\": \"" + profileId + "\",\n    \"pinned\": [";
    for (std::size_t i = 0; i < pinned.size(); ++i)
    {
        if (i != 0)
            out += ", ";
        out += "\"" + pinned[i] + "\"";
    }
    out += "]\n}\n";
    return out;
}

bool AppState::save() const
{
    const std::string file = path();
    if (file.empty())
        return false;

    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    if (!output)
        return false;

    output << serialize();
    return output.good();
}

}  // namespace occam
