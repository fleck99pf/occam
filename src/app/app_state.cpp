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

    json::Value root;
    std::string error;
    if (!json::parse(buffer.str(), root, error) || !root.isObject())
        return state;  // corrupt state is not worth failing over

    state.profileId = root["profile"].asString();
    return state;
}

bool AppState::save() const
{
    const std::string file = path();
    if (file.empty())
        return false;

    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    if (!output)
        return false;

    output << "{\n    \"profile\": \"" << profileId << "\"\n}\n";
    return output.good();
}

}  // namespace occam
