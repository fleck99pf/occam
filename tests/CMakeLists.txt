# Unit tests for the pure logic only: no devices, no OpenRGB, no hardware.
# The hardware-dependent checks live in the app itself as `occam selftest`,
# `keytest` and `hotplugtest`, because that is where this project's real bugs
# have always been.
add_executable(occam_tests test_main.cpp)
target_link_libraries(occam_tests PRIVATE occam_core)

add_test(NAME unit COMMAND occam_tests)
