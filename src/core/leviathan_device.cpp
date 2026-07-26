#include "core/leviathan_device.hpp"

#include <cstring>

#include "core/win_hid.hpp"

namespace occam {
namespace {

// Razer frame layout (docs/razer-protocol.md). Offsets are into the frame,
// excluding the leading HID report-id byte.
constexpr std::size_t kStatus = 0;
constexpr std::size_t kTransactionId = 1;
constexpr std::size_t kDataSize = 5;
constexpr std::size_t kCommandClass = 6;
constexpr std::size_t kCommandId = 7;
constexpr std::size_t kArgs = 8;

constexpr std::uint8_t kLedClass = 0x0F;
constexpr std::uint8_t kLedFrameId = 0x03;
constexpr std::uint8_t kEffectId = 0x02;
constexpr std::uint8_t kEffectSpectrumCycle = 0x03;

/// Argument layout of an LED frame: two pad bytes, row, start column, stop
/// column, then one RGB triple per column.
constexpr std::size_t kArgRow = 2;
constexpr std::size_t kArgStartColumn = 3;
constexpr std::size_t kArgStopColumn = 4;
constexpr std::size_t kArgFirstColor = 5;

/// XOR of bytes 2 .. size-3, excluding status and transaction id at the front
/// and the crc and reserved bytes at the back.
std::uint8_t computeCrc(const std::uint8_t* frame, std::size_t size)
{
    std::uint8_t crc = 0;
    for (std::size_t i = 2; i + 2 < size; ++i)
        crc ^= frame[i];
    return crc;
}

}  // namespace

LeviathanDevice::LeviathanDevice() = default;

LeviathanDevice::~LeviathanDevice()
{
    disconnect();
}

bool LeviathanDevice::connect()
{
    disconnect();

    // The lighting interface is MI_04, not the vendor-defined MI_05 COL01,
    // which rejects HidD_GetFeature outright. Select on the descriptor's
    // feature-report size rather than trusting the interface number alone.
    for (const auto& collection : hid::enumerate(kVendorId, kProductId))
    {
        if (collection.featureLength != kReportSize + 1)
            continue;

        auto device = std::make_unique<hid::Device>();
        if (!device->open(collection.path))
            continue;

        device_ = std::move(device);
        return true;
    }
    return false;
}

void LeviathanDevice::disconnect()
{
    device_.reset();
}

bool LeviathanDevice::writeFrame()
{
    if (device_ == nullptr)
        return false;

    if (!device_->setFeature(buffer_.data(), buffer_.size()))
    {
        // Treat any write failure as the device having gone away. The engine
        // retries via connect() rather than giving up, so a KVM switch or a
        // soundbar powering down recovers on its own.
        disconnect();
        return false;
    }
    return true;
}

bool LeviathanDevice::sendRow(std::size_t row, std::span<const Rgb> colors)
{
    buffer_.fill(0);

    // buffer_[0] is the HID report id; the Razer frame starts at [1].
    std::uint8_t* frame = buffer_.data() + 1;

    // Advance the transaction id per frame, as Synapse does. The device does
    // not appear to check it, but a rolling counter is what the field means,
    // and it makes our traffic observable to the same tooling: the sniffer
    // counts writes by watching this byte change, so a fixed value makes a
    // busy device look idle.
    transactionId_ = static_cast<std::uint8_t>((transactionId_ + 1) & 0xFF);
    frame[kTransactionId] = transactionId_;
    frame[kCommandClass] = kLedClass;
    frame[kCommandId] = kLedFrameId;

    std::uint8_t* args = frame + kArgs;
    args[kArgRow] = static_cast<std::uint8_t>(row);
    args[kArgStartColumn] = 0;
    args[kArgStopColumn] = static_cast<std::uint8_t>(kColumns - 1);

    for (std::size_t column = 0; column < kColumns; ++column)
    {
        const Rgb color = colors[row * kColumns + column];
        std::uint8_t* texel = args + kArgFirstColor + column * 3;
        texel[0] = color.r;
        texel[1] = color.g;
        texel[2] = color.b;
    }

    // data_size counts the header bytes plus the colour block.
    frame[kDataSize] =
        static_cast<std::uint8_t>(kArgFirstColor + kColumns * 3);
    frame[kStatus] = 0x00;
    frame[kReportSize - 2] = computeCrc(frame, kReportSize);
    frame[kReportSize - 1] = 0x00;

    return writeFrame();
}

bool LeviathanDevice::present(std::span<const Rgb> colors)
{
    if (device_ == nullptr || colors.size() != kLedCount)
        return false;

    // One frame per row; the device addresses rows separately.
    for (std::size_t row = 0; row < kRows; ++row)
        if (!sendRow(row, colors))
            return false;
    return true;
}

void LeviathanDevice::releaseToHardware()
{
    if (device_ == nullptr)
        return;

    // Hand the soundbar back to its own spectrum-cycle animation rather than
    // leaving the lights frozen on whatever frame we wrote last.
    buffer_.fill(0);
    std::uint8_t* frame = buffer_.data() + 1;
    frame[kTransactionId] = transactionId_;
    frame[kDataSize] = 6;
    frame[kCommandClass] = kLedClass;
    frame[kCommandId] = kEffectId;

    std::uint8_t* args = frame + kArgs;
    args[0] = 0x01;
    args[1] = 0x00;
    args[2] = kEffectSpectrumCycle;

    frame[kReportSize - 2] = computeCrc(frame, kReportSize);
    writeFrame();
}

}  // namespace occam
