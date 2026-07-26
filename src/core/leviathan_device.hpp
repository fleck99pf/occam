#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>

#include "core/device.hpp"
#include "core/win_hid.hpp"

namespace occam {

/// The Leviathan V2 Pro, driven directly over HID.
///
/// Protocol decoded in docs/razer-protocol.md: 64-byte Razer frames on the
/// MI_04 collection, command class 0x0F id 0x03, two rows of 15 RGB LEDs
/// addressed one row per frame. Unlike the keyboard and mouse this device is
/// ours alone -- OpenRGB has no support for it.
///
/// Optically it is a diffuse background glow, not a display, so it samples the
/// canvas as a horizontal wash (CLAUDE.md, Phase 2 design).
class LeviathanDevice final : public IRgbDevice
{
public:
    static constexpr std::uint16_t kVendorId = 0x1532;
    static constexpr std::uint16_t kProductId = 0x0548;
    static constexpr std::size_t kRows = 2;
    static constexpr std::size_t kColumns = 15;
    static constexpr std::size_t kLedCount = kRows * kColumns;

    /// Frame size excluding the leading HID report-id byte.
    static constexpr std::size_t kReportSize = 64;

    LeviathanDevice();
    ~LeviathanDevice() override;

    LeviathanDevice(const LeviathanDevice&) = delete;
    LeviathanDevice& operator=(const LeviathanDevice&) = delete;

    const std::string& id() const override { return id_; }
    const std::string& name() const override { return name_; }
    std::size_t ledCount() const override { return kLedCount; }
    Layout layout() const override { return Layout::Strip; }
    Sampling sampling() const override { return Sampling::HorizontalWash; }

    CanvasRegion region() const override
    {
        // Sits behind and above the keyboard. washHeight is generous because
        // its glow is not confined to the strip of canvas directly behind it.
        return CanvasRegion{0.0f, 0.0f, 1.0f, 0.25f, 0.55f};
    }

    std::size_t width() const override { return kColumns; }
    std::size_t height() const override { return kRows; }

    bool available() const override { return device_ != nullptr; }
    bool connect() override;
    void disconnect() override;
    bool present(std::span<const Rgb> colors) override;

    /// Hand the soundbar back to its own spectrum-cycle animation.
    void releaseToHardware() override;

private:
    bool writeFrame();
    bool sendRow(std::size_t row, std::span<const Rgb> colors);

    std::string id_ = "leviathan_pro";
    std::string name_ = "Razer Leviathan V2 Pro";
    std::unique_ptr<hid::Device> device_;
    std::uint8_t transactionId_ = 0x1F;

    /// Reused across frames; the animation hot path must not allocate
    /// (CLAUDE.md, Efficiency guardrails).
    std::array<std::uint8_t, kReportSize + 1> buffer_{};
};

}  // namespace occam
