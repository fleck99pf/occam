#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace occam {

/// Most favourites the tray menu shows above the categories.
inline constexpr std::size_t kMaxPins = 5;

/// The pinned-favourites list: an ordered set of profile ids, capped at five.
///
/// Pure rules, kept apart from the menu and the state file so they can be
/// tested without either. Order is pin order, because a list that reshuffled
/// itself whenever something was added would defeat muscle memory.
class PinList
{
public:
    enum class Toggle
    {
        Pinned,
        Unpinned,
        Full,  ///< Refused: already at kMaxPins. The list is unchanged.
    };

    /// Build from whatever the state file held. Unknown ids are dropped, since a
    /// profile can be renamed or removed between versions; duplicates keep their
    /// first occurrence; anything past kMaxPins is cut. The state file is
    /// hand-editable in principle, so none of this may fail.
    static PinList fromIds(const std::vector<std::string>& ids,
                           const std::function<bool(const std::string&)>& isKnown);

    bool contains(const std::string& id) const;
    bool full() const { return ids_.size() >= kMaxPins; }

    /// Pin if absent (appended), unpin if present.
    Toggle toggle(const std::string& id);

    const std::vector<std::string>& ids() const { return ids_; }

private:
    std::vector<std::string> ids_;
};

}  // namespace occam
