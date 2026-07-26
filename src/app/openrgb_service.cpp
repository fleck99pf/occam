#include "openrgb_service.hpp"

#include <windows.h>

namespace occam::openrgb_service {
namespace {

constexpr wchar_t kServiceName[] = L"OpenRGB";

/// Seconds to wait for a stop or start to complete. Generous: the service
/// enumerates USB hardware on startup, which is not instant.
constexpr int kTransitionTimeoutMs = 20000;

std::string lastErrorText(const char* what)
{
    const DWORD code = GetLastError();
    return std::string(what) + " failed (error " + std::to_string(code) + ")";
}

/// Poll until the service reaches `wanted`, or time out.
bool waitForState(SC_HANDLE service, DWORD wanted)
{
    const DWORD deadline = GetTickCount() + kTransitionTimeoutMs;
    SERVICE_STATUS status{};
    while (GetTickCount() < deadline)
    {
        if (!QueryServiceStatus(service, &status))
            return false;
        if (status.dwCurrentState == wanted)
            return true;
        Sleep(250);
    }
    return false;
}

}  // namespace

bool canControl()
{
    SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (manager == nullptr)
        return false;

    SC_HANDLE service = OpenServiceW(manager, kServiceName,
                                     SERVICE_QUERY_STATUS | SERVICE_START | SERVICE_STOP);
    const bool allowed = service != nullptr;
    if (service != nullptr)
        CloseServiceHandle(service);
    CloseServiceHandle(manager);
    return allowed;
}

bool restart(std::string& error)
{
    error.clear();

    SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (manager == nullptr)
    {
        error = lastErrorText("OpenSCManager");
        return false;
    }

    SC_HANDLE service = OpenServiceW(manager, kServiceName,
                                     SERVICE_QUERY_STATUS | SERVICE_START | SERVICE_STOP);
    if (service == nullptr)
    {
        error = lastErrorText("OpenService") + " -- not elevated?";
        CloseServiceHandle(manager);
        return false;
    }

    bool ok = false;
    SERVICE_STATUS status{};

    if (QueryServiceStatus(service, &status)
        && status.dwCurrentState != SERVICE_STOPPED)
    {
        if (!ControlService(service, SERVICE_CONTROL_STOP, &status))
        {
            error = lastErrorText("ControlService(STOP)");
        }
        else if (!waitForState(service, SERVICE_STOPPED))
        {
            error = "timed out waiting for the service to stop";
        }
    }

    if (error.empty())
    {
        if (!StartServiceW(service, 0, nullptr))
            error = lastErrorText("StartService");
        else if (!waitForState(service, SERVICE_RUNNING))
            error = "timed out waiting for the service to start";
        else
            ok = true;
    }

    CloseServiceHandle(service);
    CloseServiceHandle(manager);
    return ok;
}

}  // namespace occam::openrgb_service
