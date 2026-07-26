#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "core/color.hpp"

namespace occam::openrgb {

/// Protocol version this client understands.
///
/// Requested explicitly and refused if the server offers less, rather than
/// degrading silently: the controller-data blob's layout changes between
/// versions, so a mismatched parser reads garbage instead of failing cleanly
/// (CLAUDE.md, Open questions).
constexpr std::uint32_t kProtocolVersion = 4;

constexpr std::uint16_t kDefaultPort = 6742;

struct Zone
{
    std::string name;
    std::int32_t type = 0;
    std::uint32_t ledCount = 0;
    std::uint32_t matrixWidth = 0;
    std::uint32_t matrixHeight = 0;

    /// Row-major matrix of LED indices, `matrixWidth * matrixHeight` entries.
    /// 0xFFFFFFFF marks a grid position with no physical LED -- keyboards are
    /// full of these, since a 6x22 grid is not a full 132 keys.
    std::vector<std::uint32_t> matrix;

    bool isMatrix() const { return matrixWidth > 0 && matrixHeight > 0; }
};

struct Controller
{
    std::uint32_t index = 0;
    std::int32_t type = 0;
    std::string name;
    std::string vendor;
    std::string description;
    std::string location;
    std::string serial;
    std::vector<std::string> modeNames;
    std::int32_t activeMode = -1;
    std::vector<Zone> zones;

    /// Per-LED names, e.g. "Key: A". These are how a keypress is mapped to a
    /// physical LED: the matrix gives geometry, the names give identity.
    std::vector<std::string> ledNames;
    std::uint32_t ledCount = 0;

    bool hasDirectMode() const;

    /// The zone with a matrix, if any. Used to place LEDs on the canvas.
    const Zone* matrixZone() const;
};

/// A client for the OpenRGB SDK server.
///
/// Only the calls the controller needs: enumerate once at startup, then push
/// frames. Deliberately blocking and single-threaded; the engine owns it from
/// one thread.
class Client
{
public:
    Client() = default;
    ~Client();

    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    bool connect(const std::string& host, std::uint16_t port);

    /// Reconnect to the host and port last passed to connect().
    bool reconnect();

    void disconnect();
    bool isConnected() const { return socket_ != ~0ull; }

    std::uint32_t protocolVersion() const { return protocolVersion_; }
    const std::string& lastError() const { return lastError_; }

    /// Read every controller the server knows about.
    bool listControllers(std::vector<Controller>& out);

    /// Re-read the controller list into the client's own cache.
    ///
    /// Necessary after any device change: OpenRGB re-enumerates when hardware
    /// comes or goes, and controller *indices* are positional, so a cached one
    /// silently starts addressing a different device.
    bool refresh();

    const std::vector<Controller>& controllers() const { return controllers_; }

    /// Find a controller by name, preferring an exact location match.
    ///
    /// Name alone is the practical identity here -- location is stable when the
    /// device returns to the same port, but a KVM switch may not guarantee that,
    /// so it refines the match rather than gating it.
    const Controller* find(const std::string& name,
                           const std::string& location) const;

    /// Switch a controller to its direct/custom mode, which is what an external
    /// animation engine needs -- otherwise each frame is a mode change the
    /// device may persist to flash.
    bool setCustomMode(std::uint32_t index);

    /// Push a full frame. `colors` must have exactly the controller's LED count.
    bool updateLeds(std::uint32_t index, const std::vector<Rgb>& colors);

private:
    bool sendPacket(std::uint32_t device, std::uint32_t packetId,
                    const void* payload, std::uint32_t size);
    bool recvExact(void* buffer, std::size_t size);
    bool recvPacket(std::uint32_t& device, std::uint32_t& packetId,
                    std::vector<std::byte>& payload);
    bool negotiateVersion();

    unsigned long long socket_ = ~0ull;
    std::string host_;
    std::uint16_t port_ = kDefaultPort;
    std::vector<Controller> controllers_;
    std::uint32_t protocolVersion_ = 0;
    std::string lastError_;
    std::vector<std::byte> scratch_;
};

}  // namespace occam::openrgb
