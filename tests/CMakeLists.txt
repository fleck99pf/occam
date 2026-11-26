# Unit tests for the pure logic only: no devices, no OpenRGB, no hardware.
# The hardware-dependent checks live in the app itself as `occam selftest`,
# `keytest` and `hotplugtest`, because that is where this project's real bugs
# have always been.
#
# app_state.cpp is compiled in directly: its parse/serialize pair is pure, and
# it is the one piece of the app layer whose format must survive edits to the
# others (see testAppState).
add_executable(occam_tests
    test_main.cpp
    "${PROJECT_SOURCE_DIR}/src/app/app_state.cpp")
target_link_libraries(occam_tests PRIVATE occam_core)

add_test(NAME unit COMMAND occam_tests)
