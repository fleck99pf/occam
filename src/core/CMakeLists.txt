add_library(occam_core STATIC
    effects/effect.hpp
    effects/all.hpp
    effects/util.cpp
    effects/util.hpp
    effects/circuit.cpp
    effects/circuit.hpp
    effects/fire.cpp
    effects/fire.hpp
    effects/fireworks.cpp
    effects/fireworks.hpp
    effects/focus.cpp
    effects/focus.hpp
    effects/life.cpp
    effects/life.hpp
    effects/metaballs.cpp
    effects/metaballs.hpp
    effects/off.cpp
    effects/off.hpp
    effects/plasma.cpp
    effects/plasma.hpp
    effects/snowfall.cpp
    effects/snowfall.hpp
    effects/pong.cpp
    effects/pong.hpp
    effects/vaporwave.cpp
    effects/vaporwave.hpp
    effects/xmaslights.cpp
    effects/xmaslights.hpp
    canvas.cpp
    canvas.hpp
    color.cpp
    color.hpp
    config.cpp
    config.hpp
    device.hpp
    engine.cpp
    engine.hpp
    frame_timer.cpp
    frame_timer.hpp
    json.cpp
    json.hpp
    key_names.cpp
    key_names.hpp
    leviathan_device.cpp
    leviathan_device.hpp
    openrgb_client.cpp
    openrgb_client.hpp
    openrgb_device.cpp
    openrgb_device.hpp
    pins.cpp
    pins.hpp
    win_hid.cpp
    win_hid.hpp)

target_link_libraries(occam_core PUBLIC setupapi hid ws2_32)

# Headers are included as "core/â€¦" so the include root is src/, not src/core.
target_include_directories(occam_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
