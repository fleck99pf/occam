#include "core/engine.hpp"

#include <algorithm>
#include <cmath>

namespace occam {
namespace {

/// Tick rate used when the active effect cannot change on its own.
///
/// Not zero, because the loop still needs to notice a profile switch or a
/// device coming back. Four times a second is imperceptible as latency and
/// costs essentially nothing over a working day.
constexpr int kIdleTickHz = 4;

/// How many times a frame is written before a device counts as settled.
///
/// Two, not one. A static effect renders once, so a single write that is
/// dropped, raced, or quietly ignored would leave that device on the previous
/// frame indefinitely with nothing to correct it. The cost is one extra write
/// per profile change, which is nothing.
constexpr int kSettleWrites = 2;

/// The canvas is deliberately coarser than the keyboard's 22x6. Effects are
/// smooth fields, and a larger canvas would cost more to render for detail no
/// device can show -- the soundbar averages it away and the mouse ignores
/// position entirely.
constexpr std::size_t kCanvasWidth = 32;
constexpr std::size_t kCanvasHeight = 12;

}  // namespace

Engine::Engine(Config config)
    : config_(std::move(config)),
      canvas_(kCanvasWidth, kCanvasHeight),
      reactive_(kCanvasWidth, kCanvasHeight),
      composed_(kCanvasWidth, kCanvasHeight),
      timer_(config_.tickHz)
{
    started_ = std::chrono::steady_clock::now();
    lastRender_ = started_;
}

void Engine::addDevice(std::unique_ptr<IRgbDevice> device)
{
    if (device == nullptr)
        return;

    DeviceSlot slot;
    const DeviceConfig* configured = config_.find(device->id());
    slot.config = configured != nullptr ? *configured : DeviceConfig{};
    if (configured == nullptr)
        slot.config.id = device->id();

    slot.frame.resize(device->ledCount());
    slot.lastPresented.resize(device->ledCount());
    slot.device = std::move(device);
    slots_.push_back(std::move(slot));
}

void Engine::setEffect(std::unique_ptr<IEffect> effect)
{
    effect_ = std::move(effect);
    started_ = std::chrono::steady_clock::now();
    lastRender_ = started_;
    renderedOnce_ = false;
    settled_ = false;
    for (DeviceSlot& slot : slots_)
        slot.settledWrites = 0;
    timer_.setRate(config_.tickHz);
    timer_.reset();
}

void Engine::sample(const Canvas& canvas, const IRgbDevice& device,
                    std::vector<Rgb>& out) const
{
    const CanvasRegion region = device.region();
    out.resize(device.ledCount());

    switch (device.sampling())
    {
    case Sampling::Point:
        for (std::size_t i = 0; i < out.size(); ++i)
        {
            float x = 0.0f;
            float y = 0.0f;
            device.ledPosition(i, x, y);
            out[i] = toRgb(canvas.sample(x, y));
        }
        break;

    case Sampling::HorizontalWash:
    {
        // Per column, average a broad slab. The soundbar is a diffuse
        // reflector, so averaging models the optics rather than discarding
        // detail it could otherwise have shown.
        const std::size_t columns = device.width() > 0 ? device.width() : out.size();
        const std::size_t rows = device.height() > 0 ? device.height() : 1;
        for (std::size_t col = 0; col < columns; ++col)
        {
            const float x0 = static_cast<float>(col) / static_cast<float>(columns);
            const float x1 = static_cast<float>(col + 1) / static_cast<float>(columns);
            const Rgb color = toRgb(
                canvas.average(x0, region.y0, x1, region.y0 + region.washHeight));
            for (std::size_t row = 0; row < rows; ++row)
            {
                const std::size_t index = row * columns + col;
                if (index < out.size())
                    out[index] = color;
            }
        }
        break;
    }

    case Sampling::Ambient:
    {
        const Rgb color =
            toRgb(canvas.average(region.x0, region.y0, region.x1, region.y1));
        std::fill(out.begin(), out.end(), color);
        break;
    }
    }
}

void Engine::notifyDeviceChange()
{
    deviceChangePending_.store(true);
}

bool Engine::postKey(int virtualKey, bool pressed)
{
    const std::size_t slot = static_cast<std::size_t>(virtualKey) & 0xFF;

    std::lock_guard<std::mutex> lock(inputMutex_);

    if (!pressed)
    {
        keyHeld_[slot] = false;
        return false;
    }

    // Auto-repeat. The driver sends a fresh make code many times a second for
    // a held key, and only the up-to-down edge is a keypress: without this,
    // Game of Life seeds cells continuously and any rate-limited effect spends
    // its whole budget on one finger. Deciding it here rather than at the
    // Raw Input handler means every input source gets the same semantics --
    // including the mouse buttons anticipated in CLAUDE.md.
    if (keyHeld_[slot])
        return false;
    keyHeld_[slot] = true;

    // Bounded: if the render thread is wedged, drop keys rather than grow
    // without limit. Losing a light flash is preferable to leaking memory.
    // Report the drop rather than claiming a keypress that never queued -- the
    // held flag above still stands, since the key genuinely is down.
    if (pendingKeys_.size() >= 64)
        return false;

    pendingKeys_.push_back(virtualKey);
    return true;
}

bool Engine::resolveKey(int virtualKey, float& x, float& y) const
{
    // Ask each device whether it owns this key. Only the keyboard will, which
    // is also how the position ends up in the right part of the canvas.
    for (const DeviceSlot& slot : slots_)
        if (slot.device != nullptr && slot.device->keyPosition(virtualKey, x, y))
            return true;
    return false;
}

void Engine::renderReactive(float t)
{
    const IEffect::Reaction reaction =
        effect_ != nullptr ? effect_->reaction() : IEffect::Reaction{};

    std::vector<int> keys;
    {
        std::lock_guard<std::mutex> lock(inputMutex_);
        keys.swap(pendingKeys_);
    }

    for (int vk : keys)
    {
        float x = 0.0f;
        float y = 0.0f;
        if (!resolveKey(vk, x, y))
            continue;

        // Effects get the event too, not just the splash layer. Game of Life
        // seeds cells from keypresses, so for it the interaction *is* the
        // effect rather than an overlay on top of one.
        if (effect_ != nullptr)
        {
            InputEvent event;
            event.x = x;
            event.y = y;
            effect_->onInput(event);
        }

        if (reaction.enabled)
            splashes_.push_back(Splash{x, y, t});
    }

    if (!reaction.enabled)
        splashes_.clear();

    // Retire finished splashes before drawing, so a long-dead one cannot keep
    // the engine awake.
    splashes_.erase(
        std::remove_if(splashes_.begin(), splashes_.end(),
                       [&](const Splash& s) {
                           return t - s.born >= reaction.duration;
                       }),
        splashes_.end());

    reactiveActive_ = !splashes_.empty();
    reactive_.clear();
    if (!reactiveActive_)
        return;

    const float r = static_cast<float>(reaction.color.r) / 255.0f;
    const float g = static_cast<float>(reaction.color.g) / 255.0f;
    const float b = static_cast<float>(reaction.color.b) / 255.0f;

    for (const Splash& splash : splashes_)
    {
        const float age = (t - splash.born) / reaction.duration;
        const float fade = 1.0f - age;  // linear decay to nothing

        // Distance is measured in canvas cells, not normalised units, so a
        // splash is round on the grid rather than stretched by the canvas
        // being wider than it is tall.
        const float aspect = static_cast<float>(reactive_.width())
                           / static_cast<float>(reactive_.height());

        const float wavefront = reaction.radius * age;

        for (std::size_t py = 0; py < reactive_.height(); ++py)
        {
            const float cy = (static_cast<float>(py) + 0.5f)
                           / static_cast<float>(reactive_.height());
            for (std::size_t px = 0; px < reactive_.width(); ++px)
            {
                const float cx = (static_cast<float>(px) + 0.5f)
                               / static_cast<float>(reactive_.width());
                const float dx = cx - splash.x;
                const float dy = (cy - splash.y) / aspect;
                const float dist = std::sqrt(dx * dx + dy * dy);

                float shape = 0.0f;
                if (reaction.expand > 0.0f)
                {
                    // Travelling wavefront: brightest on the ring, falling off
                    // either side of it.
                    const float half = reaction.thickness * 0.5f;
                    const float offset = std::fabs(dist - wavefront);
                    if (offset < half)
                        shape = 1.0f - offset / half;
                }
                else if (dist < reaction.radius)
                {
                    // Radial glow with a soft shoulder. `softness` above 1
                    // keeps a bright core while easing the edge out, so
                    // neighbouring keys catch a little light.
                    const float normalised = dist / reaction.radius;
                    shape = std::pow(1.0f - normalised, reaction.softness);
                }

                const float intensity = fade * shape;
                if (intensity <= 0.0f)
                    continue;

                Texel& dst = reactive_.at(px, py);
                dst.r = std::max(dst.r, r * intensity);
                dst.g = std::max(dst.g, g * intensity);
                dst.b = std::max(dst.b, b * intensity);
                dst.a = std::max(dst.a, intensity);
            }
        }
    }
}

void Engine::renderCanvas(float t, float dt)
{
    if (effect_ == nullptr)
    {
        canvas_.clear();
        return;
    }
    effect_->render(canvas_, t, dt);
    ++stats_.renders;
}

bool Engine::presentAll()
{
    const auto now = std::chrono::steady_clock::now();
    bool allSettled = true;

    for (DeviceSlot& slot : slots_)
    {
        if (slot.device == nullptr || !slot.config.enabled)
            continue;
        if (!slot.config.participation.ambient)
            continue;

        if (!slot.device->available())
        {
            // A missing device must not stall the loop -- one dead USB port
            // cannot be allowed to affect the others -- and it must not be
            // hammered either. connect() enumerates USB, so retrying every tick
            // would spin a full enumeration at the frame rate.
            allSettled = false;
            if (now < slot.nextReconnect)
                continue;

            if (!slot.device->connect())
            {
                // Back off geometrically to a ceiling. WM_DEVICECHANGE clears
                // this the instant something is actually plugged in, so a long
                // interval costs no responsiveness.
                ++slot.reconnectFailures;
                const int seconds = std::min(8, 1 << std::min(3, slot.reconnectFailures));
                slot.nextReconnect = now + std::chrono::seconds(seconds);
                continue;
            }

            slot.reconnectFailures = 0;
            slot.settledWrites = 0;
            slot.hasPresented = false;
        }

        // Per-device rate cap, for devices that cannot take the full tick rate.
        if (slot.config.maxFps > 0 && now < slot.nextAllowedWrite)
        {
            ++slot.skipped;
            allSettled = false;  // it still owes this frame
            continue;
        }

        // Reactive participation is per device: a keypress ripple must not
        // touch the mouse even though the mouse is in the ambient rotation.
        const Canvas& source =
            (reactiveActive_ && slot.config.participation.reactive) ? composed_
                                                                   : canvas_;
        sample(source, *slot.device, slot.frame);

        if (slot.config.brightness != 1.0f || config_.brightness != 1.0f)
        {
            const float factor = slot.config.brightness * config_.brightness;
            for (Rgb& color : slot.frame)
                color = scale(color, factor);
        }

        // Skip writes that would change nothing -- but only once the device has
        // been sent this frame kSettleWrites times. Repeating a static frame a
        // couple of times costs two writes total, and buys immunity to a single
        // dropped or ignored update leaving a device stale forever.
        if (slot.hasPresented && slot.frame == slot.lastPresented
            && slot.settledWrites >= kSettleWrites)
        {
            ++slot.skipped;
            ++stats_.skippedWrites;
            continue;
        }

        if (slot.frame != slot.lastPresented)
            slot.settledWrites = 0;

        if (slot.device->present(slot.frame))
        {
            slot.lastPresented = slot.frame;
            slot.hasPresented = true;
            ++slot.settledWrites;
            ++slot.writes;
            ++stats_.writes;
            if (slot.config.maxFps > 0)
                slot.nextAllowedWrite =
                    now + std::chrono::microseconds(1'000'000 / slot.config.maxFps);
        }
        else
        {
            slot.settledWrites = 0;
        }

        if (slot.settledWrites < kSettleWrites)
            allSettled = false;
    }

    return allSettled;
}

void Engine::tick()
{
    ++stats_.ticks;

    if (deviceChangePending_.exchange(false))
    {
        // Something arrived or left. Reconnect *every* device, including ones
        // that still claim to be available: an OpenRGB device whose controller
        // index has shifted underneath it reports success on every write while
        // lighting nothing, so waiting for a failure would wait forever. This
        // is the only point where a stale device gets re-resolved.
        const auto now = std::chrono::steady_clock::now();
        for (DeviceSlot& slot : slots_)
        {
            if (slot.device != nullptr && slot.config.enabled)
                slot.device->revalidate();

            // Give the settle delay rather than retrying instantly. A device
            // that just appeared is often not ready to be opened yet, and an
            // OpenRGB rescan needs time to finish -- reading its list
            // mid-detection reports the device missing.
            slot.nextReconnect = now + std::chrono::milliseconds(1200);
            slot.reconnectFailures = 0;
            slot.settledWrites = 0;
            slot.hasPresented = false;
        }
        settled_ = false;
    }

    const auto now = std::chrono::steady_clock::now();
    const float t = std::chrono::duration<float>(now - started_).count();
    const float dt = std::chrono::duration<float>(now - lastRender_).count();

    const bool animated = effect_ != nullptr && effect_->isAnimated();
    const bool needsRedraw = effect_ != nullptr && effect_->needsRedraw();

    // A pending or live keypress wakes a static profile: Focus is idle until
    // you type, then has to run until the flash has faded.
    bool hasInput = reactiveActive_;
    if (!hasInput)
    {
        std::lock_guard<std::mutex> lock(inputMutex_);
        hasInput = !pendingKeys_.empty();
    }

    // A static effect still has to keep presenting until every device has
    // confirmed the frame. Going idle the instant one render is done is what
    // let a dropped write strand a device on the previous profile's colours.
    if (animated || needsRedraw || hasInput || !renderedOnce_ || !settled_)
    {
        renderCanvas(t, dt);
        renderReactive(t);
        if (reactiveActive_)
        {
            composed_ = canvas_;
            composed_.composite(reactive_,
                                effect_ != nullptr ? effect_->reaction().blend
                                                   : BlendMode::Add);
        }
        lastRender_ = now;
        renderedOnce_ = true;
        settled_ = presentAll();

        // An effect that says it needs less than the configured rate gets it.
        // This saves the render outright, where frame comparison only saves
        // the write -- a 30-second breath has no use for 60fps.
        const int preferred = effect_ != nullptr ? effect_->preferredTickHz() : 0;
        timer_.setRate(preferred > 0 ? std::min(preferred, config_.tickHz)
                                     : config_.tickHz);
    }
    else
    {
        // Nothing can have changed. Drop to the idle rate and do not even
        // rebuild the canvas -- this is the case that has to cost nothing,
        // because it is what the machine does most of the day.
        ++stats_.idleTicks;
        timer_.setRate(kIdleTickHz);
    }

    publishSnapshot(now);
    timer_.waitForNextFrame();
}

void Engine::publishSnapshot(std::chrono::steady_clock::time_point now)
{
    if (!snapshotEnabled_.load(std::memory_order_relaxed))
        return;

    // ~25Hz. Enough that motion reads as motion, and it skips the copy on
    // three frames out of four at the usual tick rate.
    if (snapshotValid_ && now - lastSnapshot_ < std::chrono::milliseconds(40))
        return;
    lastSnapshot_ = now;

    std::lock_guard<std::mutex> lock(snapshotMutex_);

    // The field the devices actually sampled this frame, which is the composed
    // one whenever a keypress is live -- showing the ambient layer alone would
    // omit precisely the part that responds to you.
    snapshot_.canvas = reactiveActive_ ? composed_ : canvas_;
    snapshot_.effectName = effect_ != nullptr ? effect_->name() : "none";
    snapshot_.stats = stats_;
    snapshot_.tickHz = timer_.rate();
    snapshot_.reactiveActive = reactiveActive_;

    snapshot_.devices.resize(slots_.size());
    for (std::size_t i = 0; i < slots_.size(); ++i)
    {
        DeviceSnapshot& out = snapshot_.devices[i];
        const DeviceSlot& slot = slots_[i];
        if (slot.device == nullptr)
            continue;

        out.name = slot.device->name();
        out.leds = slot.lastPresented;
        out.width = slot.device->width();
        out.height = slot.device->height();
        out.sampling = slot.device->sampling();
        out.available = slot.device->available();
    }

    snapshotValid_ = true;
}

bool Engine::copySnapshot(EngineSnapshot& out) const
{
    std::lock_guard<std::mutex> lock(snapshotMutex_);
    if (!snapshotValid_)
        return false;
    out = snapshot_;
    return true;
}

void Engine::shutdown()
{
    for (DeviceSlot& slot : slots_)
        if (slot.device != nullptr && slot.device->available())
            slot.device->releaseToHardware();
}

}  // namespace occam
