#include "core/pins.hpp"

#include <algorithm>

namespace occam {

PinList PinList::fromIds(const std::vector<std::string>& ids,
                         const std::function<bool(const std::string&)>& isKnown)
{
    PinList list;
    for (const std::string& id : ids)
    {
        if (list.full())
            break;
        if (isKnown && !isKnown(id))
            continue;
        if (list.contains(id))
            continue;
        list.ids_.push_back(id);
    }
    return list;
}

bool PinList::contains(const std::string& id) const
{
    return std::find(ids_.begin(), ids_.end(), id) != ids_.end();
}

PinList::Toggle PinList::toggle(const std::string& id)
{
    const auto found = std::find(ids_.begin(), ids_.end(), id);
    if (found != ids_.end())
    {
        ids_.erase(found);
        return Toggle::Unpinned;
    }
    if (full())
        return Toggle::Full;
    ids_.push_back(id);
    return Toggle::Pinned;
}

}  // namespace occam
