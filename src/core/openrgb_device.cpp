#include "core/openrgb_device.hpp"

#include <cstdio>
#include <utility>

#include "core/key_names.hpp"

namespace occam {

OpenRgbDevice::OpenRgbDevice(openrgb::Client& client,
                             openrgb::Controller controller, std::string id,
                             Sampling sampling, CanvasRegion region)
    : client_(&client),
      controller_(std::move(controller)),
      id_(std::move(id)),
      sampling_(sampling),
      region_(region)
{
    deviceName_ = controller_.name;
    deviceLocation_ = controller_.location;
    buildPositions();
    buildKeyMap();
    scratch_.resize(positions_.size());
}

void OpenRgbDevice::buildPositions()
{
    positions_.assign(controller_.ledCount, Position{0.5f, 0.5f});

    const openrgb::Zone* matrix = controller_.matrixZone();
    if (matrix != nullptr)
    {
        layout_ = Layout::Matrix;
        width_ = matrix->matrixWidth;
        height_ = matrix->matrixHeight;

        // The matrix maps grid positions to LED indices, and a keyboard grid is
        // mostly holes -- a 6x22 grid is not 132 keys. Walk the grid and place
        // only the cells that name a real LED, so effects address physical keys
        // by where they actually are.
        for (std::uint32_t row = 0; row < matrix->matrixHeight; ++row)
        {
            for (std::uint32_t col = 0; col < matrix->matrixWidth; ++col)
            {
                const std::size_t cell =
                    static_cast<std::size_t>(row) * matrix->matrixWidth + col;
                if (cell >= matrix->matrix.size())
                    continue;
                const std::uint32_t led = matrix->matrix[cell];
                if (led == 0xFFFFFFFFu || led >= positions_.size())
                    continue;

                // Sample at cell centres, so an LED in column 0 is not pinned
                // to the very edge of the region.
                const float fx = (static_cast<float>(col) + 0.5f)
                               / static_cast<float>(matrix->matrixWidth);
                const float fy = (static_cast<float>(row) + 0.5f)
                               / static_cast<float>(matrix->matrixHeight);
                positions_[led] = Position{
                    region_.x0 + fx * (region_.x1 - region_.x0),
                    region_.y0 + fy * (region_.y1 - region_.y0)};
            }
        }
        return;
    }

    // No matrix: zones with no meaningful geometry, like the mouse. Spread the
    // LEDs across the region so a positional effect still varies across them,
    // but nothing should depend on this being physically accurate.
    layout_ = Layout::Zones;
    width_ = positions_.size();
    height_ = 1;
    for (std::size_t i = 0; i < positions_.size(); ++i)
    {
        const float t = positions_.size() <= 1
                            ? 0.5f
                            : static_cast<float>(i)
                                  / static_cast<float>(positions_.size() - 1);
        positions_[i] = Position{
            region_.x0 + t * (region_.x1 - region_.x0),
            (region_.y0 + region_.y1) * 0.5f};
    }
}

void OpenRgbDevice::buildKeyMap()
{
    // 256 virtual-key codes; -1 for anything this keyboard does not have.
    keyToLed_.assign(256, -1);
    if (layout_ != Layout::Matrix)
        return;

    for (int vk = 0; vk < 256; ++vk)
    {
        const char* const* candidates = ledNamesForVirtualKey(vk);
        if (candidates == nullptr)
            continue;

        // Try each candidate spelling; the first that this keyboard actually
        // has wins. Naming is a property of the device's OpenRGB layout, not a
        // standard, so a single hardcoded name loses keys silently.
        for (const char* const* name = candidates; *name != nullptr; ++name)
        {
            bool found = false;
            for (std::size_t i = 0; i < controller_.ledNames.size(); ++i)
            {
                if (controller_.ledNames[i] == *name)
                {
                    keyToLed_[vk] = static_cast<int>(i);
                    found = true;
                    break;
                }
            }
            if (found)
                break;
        }
    }
}

bool OpenRgbDevice::keyPosition(int virtualKey, float& x, float& y) const
{
    if (virtualKey < 0 || virtualKey >= static_cast<int>(keyToLed_.size()))
        return false;
    const int led = keyToLed_[virtualKey];
    if (led < 0 || static_cast<std::size_t>(led) >= positions_.size())
        return false;
    x = positions_[static_cast<std::size_t>(led)].x;
    y = positions_[static_cast<std::size_t>(led)].y;
    return true;
}

void OpenRgbDevice::ledPosition(std::size_t index, float& x, float& y) const
{
    if (index >= positions_.size())
    {
        x = (region_.x0 + region_.x1) * 0.5f;
        y = (region_.y0 + region_.y1) * 0.5f;
        return;
    }
    x = positions_[index].x;
    y = positions_[index].y;
}

bool OpenRgbDevice::connect()
{
    available_ = false;
    if (client_ == nullptr)
        return false;

    if (!client_->isConnected() && !client_->reconnect())
        return false;

    // Re-resolve by identity rather than trusting the index we were constructed
    // with: OpenRGB's controller indices are positional and shift when it
    // re-enumerates.
    if (!client_->refresh())
        return false;

    const openrgb::Controller* found =
        client_->find(deviceName_, deviceLocation_);
    if (found == nullptr)
        return false;   // not listed right now; the engine retries later

    const bool layoutChanged = found->ledCount != controller_.ledCount;
    controller_ = *found;
    if (layoutChanged || positions_.size() != controller_.ledCount)
    {
        // A returning device is not assumed identical to the one that left.
        buildPositions();
        buildKeyMap();
        scratch_.resize(positions_.size());
    }

    // Direct mode is what an external animation engine needs; without it every
    // frame is a mode change the device may persist to flash. It must be re-set
    // after a reconnect, since the device came back in its hardware mode.
    client_->setCustomMode(controller_.index);
    available_ = true;
    return true;
}

bool OpenRgbDevice::revalidate()
{
    // A stale OpenRGB device is the dangerous case: writes to a controller the
    // server can no longer reach are accepted without error, so it reports
    // healthy while lighting nothing, and re-resolving the index cannot tell
    // the difference -- the entry is still listed, at the same index, with the
    // same location.
    //
    // Re-resolving is all we can safely do. Asking the server to re-detect
    // hardware would be the obvious next move and MUST NOT be attempted with
    // REQUEST_RESCAN_DEVICES (packet 140): sending it to the installed build
    // killed the OpenRGB service outright, taking keyboard and mouse lighting
    // with it until the service was restarted by hand. If a rescan turns out to
    // be genuinely necessary, drive it out of band -- restarting the service --
    // rather than from inside the render loop.
    available_ = false;
    return connect();
}

void OpenRgbDevice::disconnect()
{
    available_ = false;
}

bool OpenRgbDevice::present(std::span<const Rgb> colors)
{
    if (!available_ || client_ == nullptr || colors.size() != positions_.size())
        return false;

    scratch_.assign(colors.begin(), colors.end());
    if (!client_->updateLeds(controller_.index, scratch_))
    {
        // The server went away. Report unavailable so the engine can retry
        // rather than taking the other devices down with it.
        available_ = false;
        return false;
    }
    return true;
}

}  // namespace occam
