#include "profiles.hpp"

#include <cstring>

namespace occam {
namespace {

template <typename T>
std::function<std::unique_ptr<IEffect>()> make()
{
    return [] { return std::unique_ptr<IEffect>(std::make_unique<T>()); };
}

}  // namespace

const std::vector<Profile>& profiles()
{
    // Menu order, roughly calmest first: Off is the "make it stop" option and
    // should be easy to hit, then the work-friendly ones, then the livelier
    // artwork. Matches the profile list in CLAUDE.md, Phase 2 design.
    static const std::vector<Profile> list = {
        {"off",       "Off",            make<OffEffect>()},
        {"focus",     "Focus",          make<FocusEffect>()},
        {"circuit",   "Circuit traces", make<CircuitEffect>()},
        {"plasma",    "Plasma",         make<PlasmaEffect>()},
        {"metaballs", "Metaballs",      make<MetaballsEffect>()},
        {"life",      "Game of Life",   make<LifeEffect>()},
        {"vaporwave", "Vaporwave",      make<VaporwaveEffect>()},
        {"fire",      "Fire",           make<FireEffect>()},
        {"fireworks", "Fireworks",      make<FireworksEffect>()},
        {"pong",      "Pong (horizontal)", make<PongEffect>()},
        {"pong_v",    "Pong (vertical)"  ,
         [] {
             return std::unique_ptr<IEffect>(std::make_unique<PongEffect>(
                 PongEffect::Orientation::Vertical));
         }},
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
