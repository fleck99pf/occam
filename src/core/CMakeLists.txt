add_library(occam_core STATIC
    canvas.cpp
    canvas.hpp
    color.cpp
    color.hpp
    config.cpp
    config.hpp
    device.hpp
    effect.cpp
    effect.hpp
    effect_pong.cpp
    effects_extra.cpp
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
    win_hid.cpp
    win_hid.hpp)

target_link_libraries(occam_core PUBLIC setupapi hid ws2_32)

# Headers are included as "core/â€¦" so the include root is src/, not src/core.
target_include_directories(occam_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
