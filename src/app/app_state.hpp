#pragma once

#include <string>

namespace occam {

/// Small persisted UI state: what the user last chose, not what they configured.
///
/// Deliberately a separate file from the config. The config is hand-edited and
/// may carry comments and formatting; this one is rewritten by the app whenever
/// a profile changes, and a writer that rewrites JSON would quietly destroy
/// anything a person had put there.
///
/// Lives under %APPDATA%, because it is per-user preference rather than
/// machine-wide configuration.
class AppState
{
public:
    /// Full path to the state file, creating the directory if needed.
    /// Empty if the location could not be determined.
    static std::string path();

    /// Load saved state. Missing or malformed files are not an error -- they
    /// just yield defaults, since losing a UI preference should never stop the
    /// app starting.
    static AppState load();

    /// Write the current state. Returns false on failure, which callers may
    /// ignore: failing to remember a profile is not worth interrupting anyone.
    bool save() const;

    /// Profile id last selected, or empty if none has been.
    std::string profileId;
};

}  // namespace occam
