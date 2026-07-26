#include "core/openrgb_client.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <cstring>

#pragma comment(lib, "ws2_32.lib")

namespace occam::openrgb {
namespace {

constexpr char kMagic[4] = {'O', 'R', 'G', 'B'};
constexpr std::size_t kHeaderSize = 16;

constexpr std::uint32_t kRequestControllerCount = 0;
constexpr std::uint32_t kRequestControllerData = 1;
constexpr std::uint32_t kRequestProtocolVersion = 40;
constexpr std::uint32_t kSetClientName = 50;
constexpr std::uint32_t kUpdateLeds = 1050;
constexpr std::uint32_t kSetCustomMode = 1100;
constexpr std::uint32_t kDeviceListUpdated = 100;

/// Winsock needs one process-wide startup. Tied to a static so the client can
/// be constructed anywhere without the caller thinking about it.
struct WinsockGuard
{
    WinsockGuard()
    {
        WSADATA data{};
        WSAStartup(MAKEWORD(2, 2), &data);
    }
    ~WinsockGuard() { WSACleanup(); }
};

void ensureWinsock()
{
    static WinsockGuard guard;
}

/// Sequential reader over a payload, bounds-checked so a malformed or
/// unexpected-version blob fails rather than reading past the end.
class Reader
{
public:
    Reader(const std::byte* data, std::size_t size) : data_(data), size_(size) {}

    bool ok() const { return ok_; }

    bool take(void* out, std::size_t count)
    {
        if (!ok_ || pos_ + count > size_)
        {
            ok_ = false;
            return false;
        }
        std::memcpy(out, data_ + pos_, count);
        pos_ += count;
        return true;
    }

    std::uint16_t u16() { std::uint16_t v = 0; take(&v, 2); return v; }
    std::uint32_t u32() { std::uint32_t v = 0; take(&v, 4); return v; }
    std::int32_t s32() { std::int32_t v = 0; take(&v, 4); return v; }

    std::string str()
    {
        const std::uint16_t length = u16();
        if (!ok_ || length == 0)
            return {};
        std::string value(length, '\0');
        if (!take(value.data(), length))
            return {};
        // Strings are NUL-terminated within their declared length.
        const std::size_t end = value.find('\0');
        if (end != std::string::npos)
            value.resize(end);
        return value;
    }

    void skip(std::size_t count)
    {
        if (pos_ + count > size_)
            ok_ = false;
        else
            pos_ += count;
    }

private:
    const std::byte* data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t pos_ = 0;
    bool ok_ = true;
};

}  // namespace

bool Controller::hasDirectMode() const
{
    for (const auto& mode : modeNames)
        if (mode == "Direct" || mode == "direct")
            return true;
    return false;
}

const Zone* Controller::matrixZone() const
{
    for (const auto& zone : zones)
        if (zone.isMatrix())
            return &zone;
    return nullptr;
}

Client::~Client()
{
    disconnect();
}

bool Client::connect(const std::string& host, std::uint16_t port)
{
    ensureWinsock();
    disconnect();
    host_ = host;
    port_ = port;

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    addrinfo* results = nullptr;
    const std::string service = std::to_string(port);
    if (getaddrinfo(host.c_str(), service.c_str(), &hints, &results) != 0)
    {
        lastError_ = "could not resolve " + host;
        return false;
    }

    SOCKET sock = INVALID_SOCKET;
    for (addrinfo* it = results; it != nullptr; it = it->ai_next)
    {
        sock = ::socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (sock == INVALID_SOCKET)
            continue;
        if (::connect(sock, it->ai_addr, static_cast<int>(it->ai_addrlen)) == 0)
            break;
        closesocket(sock);
        sock = INVALID_SOCKET;
    }
    freeaddrinfo(results);

    if (sock == INVALID_SOCKET)
    {
        lastError_ = "could not connect to " + host + ":" + service
                   + " -- is the OpenRGB service running with its SDK server enabled?";
        return false;
    }

    socket_ = static_cast<unsigned long long>(sock);

    const char* name = "occam";
    if (!sendPacket(0, kSetClientName, name, static_cast<std::uint32_t>(std::strlen(name) + 1)))
    {
        disconnect();
        return false;
    }

    if (!negotiateVersion())
    {
        disconnect();
        return false;
    }
    return true;
}

bool Client::reconnect()
{
    if (host_.empty())
        return false;
    return connect(host_, port_);
}

bool Client::refresh()
{
    return listControllers(controllers_);
}

const Controller* Client::find(const std::string& name,
                               const std::string& location) const
{
    const Controller* byName = nullptr;
    for (const Controller& controller : controllers_)
    {
        if (controller.name != name)
            continue;
        if (!location.empty() && controller.location == location)
            return &controller;   // exact match, same port
        if (byName == nullptr)
            byName = &controller;
    }
    return byName;
}

void Client::disconnect()
{
    if (socket_ != ~0ull)
    {
        closesocket(static_cast<SOCKET>(socket_));
        socket_ = ~0ull;
    }
    protocolVersion_ = 0;
}

bool Client::negotiateVersion()
{
    const std::uint32_t requested = kProtocolVersion;
    if (!sendPacket(0, kRequestProtocolVersion, &requested, sizeof(requested)))
        return false;

    std::uint32_t device = 0;
    std::uint32_t packetId = 0;
    std::vector<std::byte> payload;
    if (!recvPacket(device, packetId, payload) || packetId != kRequestProtocolVersion
        || payload.size() < 4)
    {
        lastError_ = "server did not answer the protocol version request";
        return false;
    }

    std::uint32_t server = 0;
    std::memcpy(&server, payload.data(), 4);

    if (server < kProtocolVersion)
    {
        lastError_ = "server speaks protocol " + std::to_string(server)
                   + ", this client needs " + std::to_string(kProtocolVersion)
                   + ". Refusing rather than degrading: the controller-data "
                     "layout is version-dependent, so an older server would be "
                     "parsed as garbage.";
        return false;
    }

    protocolVersion_ = kProtocolVersion;
    return true;
}

bool Client::sendPacket(std::uint32_t device, std::uint32_t packetId,
                        const void* payload, std::uint32_t size)
{
    if (socket_ == ~0ull)
        return false;

    std::byte header[kHeaderSize];
    std::memcpy(header, kMagic, 4);
    std::memcpy(header + 4, &device, 4);
    std::memcpy(header + 8, &packetId, 4);
    std::memcpy(header + 12, &size, 4);

    scratch_.assign(header, header + kHeaderSize);
    if (payload != nullptr && size > 0)
    {
        const auto* bytes = static_cast<const std::byte*>(payload);
        scratch_.insert(scratch_.end(), bytes, bytes + size);
    }

    std::size_t sent = 0;
    while (sent < scratch_.size())
    {
        const int n = ::send(static_cast<SOCKET>(socket_),
                             reinterpret_cast<const char*>(scratch_.data()) + sent,
                             static_cast<int>(scratch_.size() - sent), 0);
        if (n <= 0)
        {
            lastError_ = "send failed";
            disconnect();
            return false;
        }
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

bool Client::recvExact(void* buffer, std::size_t size)
{
    auto* out = static_cast<char*>(buffer);
    std::size_t got = 0;
    while (got < size)
    {
        const int n = ::recv(static_cast<SOCKET>(socket_), out + got,
                             static_cast<int>(size - got), 0);
        if (n <= 0)
        {
            lastError_ = "connection closed by the server";
            disconnect();
            return false;
        }
        got += static_cast<std::size_t>(n);
    }
    return true;
}

bool Client::recvPacket(std::uint32_t& device, std::uint32_t& packetId,
                        std::vector<std::byte>& payload)
{
    if (socket_ == ~0ull)
        return false;

    std::byte header[kHeaderSize];
    if (!recvExact(header, kHeaderSize))
        return false;
    if (std::memcmp(header, kMagic, 4) != 0)
    {
        lastError_ = "bad packet magic";
        disconnect();
        return false;
    }

    std::uint32_t size = 0;
    std::memcpy(&device, header + 4, 4);
    std::memcpy(&packetId, header + 8, 4);
    std::memcpy(&size, header + 12, 4);

    payload.assign(size, std::byte{});
    if (size > 0 && !recvExact(payload.data(), size))
        return false;

    // The server pushes DEVICE_LIST_UPDATED unprompted whenever its hardware
    // list changes. Left in the stream it would be mistaken for the reply to
    // whatever we asked next, desynchronising every subsequent exchange, so
    // discard it here and read on.
    if (packetId == kDeviceListUpdated)
        return recvPacket(device, packetId, payload);

    return true;
}

bool Client::listControllers(std::vector<Controller>& out)
{
    out.clear();
    if (!sendPacket(0, kRequestControllerCount, nullptr, 0))
        return false;

    std::uint32_t device = 0;
    std::uint32_t packetId = 0;
    std::vector<std::byte> payload;
    if (!recvPacket(device, packetId, payload) || packetId != kRequestControllerCount
        || payload.size() < 4)
    {
        lastError_ = "unexpected reply to the controller count request";
        return false;
    }

    std::uint32_t count = 0;
    std::memcpy(&count, payload.data(), 4);

    for (std::uint32_t i = 0; i < count; ++i)
    {
        const std::uint32_t version = kProtocolVersion;
        if (!sendPacket(i, kRequestControllerData, &version, sizeof(version)))
            return false;
        if (!recvPacket(device, packetId, payload) || packetId != kRequestControllerData)
        {
            lastError_ = "unexpected reply to the controller data request";
            return false;
        }

        Reader r(payload.data(), payload.size());
        Controller controller;
        controller.index = i;
        r.u32();  // total size, already known from the header
        controller.type = r.s32();
        controller.name = r.str();
        controller.vendor = r.str();
        controller.description = r.str();
        r.str();  // version
        controller.serial = r.str();
        controller.location = r.str();

        const std::uint16_t modeCount = r.u16();
        controller.activeMode = r.s32();
        for (std::uint16_t m = 0; m < modeCount && r.ok(); ++m)
        {
            controller.modeNames.push_back(r.str());
            r.skip(4 + 4 + 4 + 4);      // value, flags, speed_min, speed_max
            r.skip(4 + 4);              // brightness_min, brightness_max (>= v3)
            r.skip(4 + 4 + 4);          // colors_min, colors_max, speed
            r.skip(4);                  // brightness (>= v3)
            r.skip(4 + 4);              // direction, color_mode
            const std::uint16_t modeColors = r.u16();
            r.skip(static_cast<std::size_t>(modeColors) * 4);
        }

        const std::uint16_t zoneCount = r.u16();
        for (std::uint16_t z = 0; z < zoneCount && r.ok(); ++z)
        {
            Zone zone;
            zone.name = r.str();
            zone.type = r.s32();
            r.u32();  // leds_min
            r.u32();  // leds_max
            zone.ledCount = r.u32();

            const std::uint16_t matrixLength = r.u16();
            if (matrixLength > 0)
            {
                zone.matrixHeight = r.u32();
                zone.matrixWidth = r.u32();
                const std::size_t cells =
                    static_cast<std::size_t>(zone.matrixWidth) * zone.matrixHeight;
                zone.matrix.resize(cells);
                for (std::size_t c = 0; c < cells && r.ok(); ++c)
                    zone.matrix[c] = r.u32();
            }

            // Per-zone segments, protocol 4 and later.
            const std::uint16_t segmentCount = r.u16();
            for (std::uint16_t s = 0; s < segmentCount && r.ok(); ++s)
            {
                r.str();
                r.skip(4 + 4 + 4);  // type, start_idx, leds_count
            }

            controller.zones.push_back(std::move(zone));
        }

        const std::uint16_t ledCount = r.u16();
        controller.ledNames.reserve(ledCount);
        for (std::uint16_t l = 0; l < ledCount && r.ok(); ++l)
        {
            controller.ledNames.push_back(r.str());
            r.skip(4);  // led value
        }
        controller.ledCount = ledCount;

        if (!r.ok())
        {
            lastError_ = "controller data for '" + controller.name
                       + "' did not parse -- protocol mismatch?";
            return false;
        }

        out.push_back(std::move(controller));
    }
    return true;
}

bool Client::setCustomMode(std::uint32_t index)
{
    return sendPacket(index, kSetCustomMode, nullptr, 0);
}

bool Client::updateLeds(std::uint32_t index, const std::vector<Rgb>& colors)
{
    // Payload: total size, colour count, then one u32 per colour in 0x00BBGGRR.
    const std::uint32_t count = static_cast<std::uint32_t>(colors.size());
    const std::uint32_t size =
        static_cast<std::uint32_t>(sizeof(std::uint32_t) + sizeof(std::uint16_t)
                                   + count * sizeof(std::uint32_t));

    std::vector<std::byte> payload(size);
    std::byte* p = payload.data();
    std::memcpy(p, &size, 4);
    p += 4;
    const std::uint16_t count16 = static_cast<std::uint16_t>(count);
    std::memcpy(p, &count16, 2);
    p += 2;

    for (const Rgb& color : colors)
    {
        const std::uint32_t packed = static_cast<std::uint32_t>(color.r)
                                   | (static_cast<std::uint32_t>(color.g) << 8)
                                   | (static_cast<std::uint32_t>(color.b) << 16);
        std::memcpy(p, &packed, 4);
        p += 4;
    }

    return sendPacket(index, kUpdateLeds, payload.data(), size);
}

}  // namespace occam::openrgb
