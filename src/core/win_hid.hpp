#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace occam::hid {

/// One HID top-level collection, as Windows exposes it.
struct Collection
{
    std::wstring path;
    std::uint16_t vendorId = 0;
    std::uint16_t productId = 0;
    std::uint16_t usagePage = 0;
    std::uint16_t usage = 0;

    /// Feature buffer size *including* the leading report-id byte, so a device
    /// using 64-byte Razer frames reports 65. Read from the HID descriptor and
    /// never assumed -- hardcoding a size is what made the Leviathan look as
    /// though it had no control interface at all (docs/razer-protocol.md).
    std::size_t featureLength = 0;

    /// USB interface number parsed from the device path, or -1 when absent.
    int interfaceNumber = -1;
};

/// Enumerate HID collections matching a vendor and product id.
///
/// Filtering happens on the device path before any handle is opened, so devices
/// belonging to other processes are never touched.
std::vector<Collection> enumerate(std::uint16_t vendorId, std::uint16_t productId);

/// An owned HID device handle. Closes on destruction.
class Device
{
public:
    Device() = default;
    ~Device();

    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;
    Device(Device&& other) noexcept;
    Device& operator=(Device&& other) noexcept;

    bool open(const std::wstring& path);
    void close();
    bool isOpen() const { return handle_ != nullptr; }

    /// HidD_SetFeature. `data` must begin with the report-id byte.
    bool setFeature(const std::uint8_t* data, std::size_t size);

    /// HidD_GetFeature. `buffer` is filled including the leading report id.
    bool getFeature(std::uint8_t* buffer, std::size_t size);

    /// Result of the last failed call, for diagnostics.
    unsigned long lastError() const { return lastError_; }

private:
    void* handle_ = nullptr;
    unsigned long lastError_ = 0;
};

}  // namespace occam::hid
