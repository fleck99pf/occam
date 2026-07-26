#pragma once

#include <string>

namespace occam {

/// Control of the OpenRGB Windows service.
///
/// Needed because OpenRGB opens device handles when it first detects hardware
/// and never re-detects. After a KVM switch it holds a dead handle while still
/// listing the controller at the same index and location, so writes are
/// accepted and light nothing. Its SDK offers no usable remedy: the one rescan
/// request crashes the installed build.
///
/// Restarting the service is therefore the only reliable recovery, and it is a
/// deliberate escalation of what this app does -- hence kept behind an explicit
/// capability check and heavily throttled by the caller.
namespace openrgb_service {

/// Whether this process can stop and start the service.
///
/// False when not elevated. The Phase 4 Scheduled Task runs with highest
/// privileges, which grants this at logon without a UAC prompt.
bool canControl();

/// Stop and start the service, waiting for each transition.
///
/// Blocks for seconds, so it must never be called from the render or message
/// thread. Returns false with a reason in `error`.
bool restart(std::string& error);

}  // namespace openrgb_service
}  // namespace occam
