#include "core/win_hid.hpp"

#include <windows.h>

#include <setupapi.h>

#include <algorithm>
#include <cwctype>

extern "C" {
// Declared by hand rather than including hidsdi.h, which is not present in
// every Windows SDK layout. These signatures are stable API.
typedef struct _HIDD_ATTRIBUTES
{
    ULONG Size;
    USHORT VendorID;
    USHORT ProductID;
    USHORT VersionNumber;
} HIDD_ATTRIBUTES;

typedef struct _HIDP_CAPS
{
    USHORT Usage;
    USHORT UsagePage;
    USHORT InputReportByteLength;
    USHORT OutputReportByteLength;
    USHORT FeatureReportByteLength;
    USHORT Reserved[17];
    USHORT NumberLinkCollectionNodes;
    USHORT NumberInputButtonCaps;
    USHORT NumberInputValueCaps;
    USHORT NumberInputDataIndices;
    USHORT NumberOutputButtonCaps;
    USHORT NumberOutputValueCaps;
    USHORT NumberOutputDataIndices;
    USHORT NumberFeatureButtonCaps;
    USHORT NumberFeatureValueCaps;
    USHORT NumberFeatureDataIndices;
} HIDP_CAPS;

using PHIDP_PREPARSED_DATA = void*;

void __stdcall HidD_GetHidGuid(LPGUID);
BOOLEAN __stdcall HidD_GetAttributes(HANDLE, HIDD_ATTRIBUTES*);
BOOLEAN __stdcall HidD_GetPreparsedData(HANDLE, PHIDP_PREPARSED_DATA*);
BOOLEAN __stdcall HidD_FreePreparsedData(PHIDP_PREPARSED_DATA);
LONG __stdcall HidP_GetCaps(PHIDP_PREPARSED_DATA, HIDP_CAPS*);
BOOLEAN __stdcall HidD_SetFeature(HANDLE, PVOID, ULONG);
BOOLEAN __stdcall HidD_GetFeature(HANDLE, PVOID, ULONG);
}

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")

namespace occam::hid {
namespace {

constexpr LONG kHidpStatusSuccess = 0x00110000;

std::wstring toLower(std::wstring value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return value;
}

/// Parse a four-hex-digit field such as "vid_1532" out of a device path.
bool parseHexField(const std::wstring& path, const wchar_t* prefix,
                   std::size_t digits, unsigned& out)
{
    const std::size_t at = path.find(prefix);
    if (at == std::wstring::npos)
        return false;

    const std::size_t start = at + std::wcslen(prefix);
    if (start + digits > path.size())
        return false;

    unsigned value = 0;
    for (std::size_t i = 0; i < digits; ++i)
    {
        const wchar_t c = path[start + i];
        unsigned digit = 0;
        if (c >= L'0' && c <= L'9')      digit = static_cast<unsigned>(c - L'0');
        else if (c >= L'a' && c <= L'f') digit = static_cast<unsigned>(c - L'a') + 10;
        else if (c >= L'A' && c <= L'F') digit = static_cast<unsigned>(c - L'A') + 10;
        else return false;
        value = value * 16 + digit;
    }
    out = value;
    return true;
}

HANDLE openPath(const std::wstring& path, DWORD access)
{
    return CreateFileW(path.c_str(), access,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                       OPEN_EXISTING, 0, nullptr);
}

}  // namespace

std::vector<Collection> enumerate(std::uint16_t vendorId, std::uint16_t productId)
{
    std::vector<Collection> found;

    GUID hidGuid{};
    HidD_GetHidGuid(&hidGuid);

    HDEVINFO info = SetupDiGetClassDevsW(&hidGuid, nullptr, nullptr,
                                         DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (info == INVALID_HANDLE_VALUE)
        return found;

    SP_DEVICE_INTERFACE_DATA iface{};
    iface.cbSize = sizeof(iface);

    for (DWORD index = 0;
         SetupDiEnumDeviceInterfaces(info, nullptr, &hidGuid, index, &iface);
         ++index)
    {
        DWORD required = 0;
        SetupDiGetDeviceInterfaceDetailW(info, &iface, nullptr, 0, &required, nullptr);
        if (required == 0)
            continue;

        std::vector<std::byte> storage(required);
        auto* detail =
            reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(storage.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(info, &iface, detail, required,
                                              nullptr, nullptr))
            continue;

        const std::wstring path = detail->DevicePath;
        const std::wstring lower = toLower(path);

        // Match on the path before opening anything, so unrelated devices --
        // possibly held exclusively by other processes -- are never touched.
        unsigned pathVid = 0;
        unsigned pathPid = 0;
        if (!parseHexField(lower, L"vid_", 4, pathVid) ||
            !parseHexField(lower, L"pid_", 4, pathPid))
            continue;
        if (pathVid != vendorId || pathPid != productId)
            continue;

        Collection collection;
        collection.path = path;
        collection.vendorId = static_cast<std::uint16_t>(pathVid);
        collection.productId = static_cast<std::uint16_t>(pathPid);

        unsigned mi = 0;
        if (parseHexField(lower, L"mi_", 2, mi))
            collection.interfaceNumber = static_cast<int>(mi);

        // Capabilities need a handle, but not a writable one -- query-only
        // access still answers even when something else holds the device.
        HANDLE handle = openPath(path, GENERIC_READ | GENERIC_WRITE);
        if (handle == INVALID_HANDLE_VALUE)
            handle = openPath(path, 0);
        if (handle == INVALID_HANDLE_VALUE)
            continue;

        PHIDP_PREPARSED_DATA preparsed = nullptr;
        if (HidD_GetPreparsedData(handle, &preparsed))
        {
            HIDP_CAPS caps{};
            if (HidP_GetCaps(preparsed, &caps) == kHidpStatusSuccess)
            {
                collection.usagePage = caps.UsagePage;
                collection.usage = caps.Usage;
                collection.featureLength = caps.FeatureReportByteLength;
            }
            HidD_FreePreparsedData(preparsed);
        }
        CloseHandle(handle);

        found.push_back(std::move(collection));
    }

    SetupDiDestroyDeviceInfoList(info);
    return found;
}

Device::~Device()
{
    close();
}

Device::Device(Device&& other) noexcept
    : handle_(other.handle_), lastError_(other.lastError_)
{
    other.handle_ = nullptr;
}

Device& Device::operator=(Device&& other) noexcept
{
    if (this != &other)
    {
        close();
        handle_ = other.handle_;
        lastError_ = other.lastError_;
        other.handle_ = nullptr;
    }
    return *this;
}

bool Device::open(const std::wstring& path)
{
    close();
    HANDLE handle = openPath(path, GENERIC_READ | GENERIC_WRITE);
    if (handle == INVALID_HANDLE_VALUE)
    {
        lastError_ = GetLastError();
        return false;
    }
    handle_ = handle;
    lastError_ = 0;
    return true;
}

void Device::close()
{
    if (handle_ != nullptr)
    {
        CloseHandle(handle_);
        handle_ = nullptr;
    }
}

bool Device::setFeature(const std::uint8_t* data, std::size_t size)
{
    if (handle_ == nullptr)
        return false;
    if (!HidD_SetFeature(handle_, const_cast<std::uint8_t*>(data),
                         static_cast<ULONG>(size)))
    {
        lastError_ = GetLastError();
        return false;
    }
    return true;
}

bool Device::getFeature(std::uint8_t* buffer, std::size_t size)
{
    if (handle_ == nullptr)
        return false;
    if (!HidD_GetFeature(handle_, buffer, static_cast<ULONG>(size)))
    {
        lastError_ = GetLastError();
        return false;
    }
    return true;
}

}  // namespace occam::hid
