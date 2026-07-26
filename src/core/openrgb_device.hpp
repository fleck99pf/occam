#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/device.hpp"
#include "core/openrgb_client.hpp"

namespace occam {

/// A device driven through the OpenRGB SDK server.
///
/// Used for the keyboard and mouse. This is not a preference: Windows denies
/// write access to the Ornata's control interface because it treats those
/// collections as the system keyboard, and OpenRGB reaches it only because its
/// service runs as LocalSystem. Our controller runs in the user session, so
/// there is no direct-HID alternative (docs/environment.md).
///
/// The client is shared between devices -- one TCP connection serves all of
/// them -- so this holds a non-owning pointer and the engine owns the client.
class OpenRgbDevice final : public IRgbDevice
{
public:
    OpenRgbDevice(openrgb::Client& client, openrgb::Controller controller,
                  std::string id, Sampling sampling, CanvasRegion region);

    const std::string& id() const override { return id_; }
    const std::string& name() const override { return controller_.name; }
    std::size_t ledCount() const override { return positions_.size(); }
    Layout layout() const override { return layout_; }
    Sampling sampling() const override { return sampling_; }
    CanvasRegion region() const override { return region_; }
    std::size_t width() const override { return width_; }
    std::size_t height() const override { return height_; }

    void ledPosition(std::size_t index, float& x, float& y) const override;
    bool keyPosition(int virtualKey, float& x, float& y) const override;

    bool available() const override { return available_; }
    bool connect() override;
    bool revalidate() override;
    void disconnect() override;
    bool present(std::span<const Rgb> colors) override;

    std::uint32_t controllerIndex() const { return controller_.index; }
    bool hasDirectMode() const { return controller_.hasDirectMode(); }

private:
    void buildPositions();
    void buildKeyMap();

    /// Stable identity, captured once. Controller indices are positional and
    /// shift when OpenRGB re-enumerates, so they cannot be an identity.
    std::string deviceName_;
    std::string deviceLocation_;

    openrgb::Client* client_ = nullptr;
    openrgb::Controller controller_;
    std::string id_;
    Sampling sampling_ = Sampling::Point;
    CanvasRegion region_;
    Layout layout_ = Layout::Zones;
    std::size_t width_ = 0;
    std::size_t height_ = 0;
    bool available_ = false;

    /// Canvas coordinate per LED, built once at construction.
    struct Position { float x; float y; };
    std::vector<Position> positions_;

    /// LED index per virtual-key code, built once from OpenRGB's LED names.
    /// -1 means the keyboard has no such key.
    std::vector<int> keyToLed_;

    /// Reused across frames so the hot path does not allocate.
    std::vector<Rgb> scratch_;
};

}  // namespace occam
