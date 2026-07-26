#include "profiles.hpp"

#include <cstring>

namespace occam {

const std::vector<Profile>& profiles()
{
    // Off first: it is the "make it stop" option and should be easy to hit.
    // The remaining five from the Phase 2 design land as they are written.
    static const std::vector<Profile> list = {
        {"off", "Off",
         [] { return std::unique_ptr<IEffect>(std::make_unique<OffEffect>()); }},
        {"focus", "Focus",
         [] { return std::unique_ptr<IEffect>(std::make_unique<FocusEffect>()); }},
        {"plasma", "Plasma",
         [] { return std::unique_ptr<IEffect>(std::make_unique<PlasmaEffect>()); }},
    };
    return list;
}

std::size_t profileIndex(const char* id)
{
    if (id != nullptr)
    {
        const auto& list = profiles();
        for (std::size_t i = 0; i < list.size(); ++i)
            if (std::strcmp(list[i].id, id) == 0)
                return i;
    }
    return 0;
}

}  // namespace occam
