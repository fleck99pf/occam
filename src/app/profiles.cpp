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

const char* categoryLabel(Category category)
{
    switch (category)
    {
    case Category::Tech:     return "Tech";
    case Category::Organic:  return "Organic";
    case Category::Seasonal: return "Seasonal";
    case Category::None:     break;
    }
    return "";
}

const std::vector<Profile>& profiles()
{
    // Menu order, roughly calmest first: Off is the "make it stop" option and
    // should be easy to hit, then the work-friendly ones, then the livelier
    // artwork. Within a category submenu the same order holds. Off and Focus
    // are utilities rather than artwork, so they stay uncategorised at the top
    // level where they are one click away.
    static const std::vector<Profile> list = {
        {"off",       "Off",               Category::None,    make<OffEffect>()},
        {"focus",     "Focus",             Category::None,    make<FocusEffect>()},
        {"circuit",   "Circuit traces",    Category::Tech,    make<CircuitEffect>()},
        {"plasma",    "Plasma",            Category::Organic, make<PlasmaEffect>()},
        {"metaballs", "Metaballs",         Category::Organic, make<MetaballsEffect>()},
        {"life",      "Game of Life",      Category::Tech,    make<LifeEffect>()},
        {"vaporwave", "Vaporwave",         Category::Tech,    make<VaporwaveEffect>()},
        {"fire",      "Fire",              Category::Organic, make<FireEffect>()},
        {"fireworks", "Fireworks",         Category::Seasonal, make<FireworksEffect>()},
        {"pong",      "Pong (horizontal)", Category::Tech,    make<PongEffect>()},
        {"pong_v",    "Pong (vertical)",   Category::Tech,
         [] {
             return std::unique_ptr<IEffect>(std::make_unique<PongEffect>(
                 PongEffect::Orientation::Vertical));
         }},
        {"snowfall",  "Snowfall",          Category::Seasonal, make<SnowfallEffect>()},
        {"xmaslights", "Christmas lights", Category::Seasonal, make<ChristmasLightsEffect>()},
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

bool hasProfile(const char* id)
{
    if (id == nullptr)
        return false;
    for (const Profile& profile : profiles())
        if (std::strcmp(profile.id, id) == 0)
            return true;
    return false;
}

}  // namespace occam
