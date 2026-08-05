configure_file(version.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/occam/version.hpp" @ONLY)

# The .rc references occam.ico by a path relative to the .rc file, so the icon
# is staged next to it in the build tree rather than referenced across the repo.
configure_file("${CMAKE_SOURCE_DIR}/assets/occam.ico"
               "${CMAKE_CURRENT_BINARY_DIR}/occam.ico" COPYONLY)
configure_file(occam.rc "${CMAKE_CURRENT_BINARY_DIR}/occam.rc" COPYONLY)

add_executable(occam
    app_state.cpp
    app_state.hpp
    diagnostics.cpp
    diagnostics.hpp
    main.cpp
    openrgb_service.cpp
    openrgb_service.hpp
    preview_window.cpp
    preview_window.hpp
    profiles.cpp
    profiles.hpp
    tray.cpp
    tray.hpp
    "${CMAKE_CURRENT_BINARY_DIR}/occam.rc"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/occam/version.hpp")

target_link_libraries(occam PRIVATE shell32 user32 gdi32)

# Deliberately a console subsystem app, despite living in the tray.
#
# The Windows subsystem removes the console window but also breaks redirection:
# with no console, output has to go to CONOUT$ or a file, and writing to CONOUT$
# bypasses pipes entirely -- so `occam selftest | ...` silently captures nothing.
# Keeping the console subsystem preserves ordinary command-line behaviour, and
# the window is hidden at startup when it turns out to be ours. See setupOutput.

target_include_directories(occam PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(occam PRIVATE occam_core)
