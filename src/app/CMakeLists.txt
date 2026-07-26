configure_file(version.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/occam/version.hpp" @ONLY)

add_executable(occam
    main.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/generated/occam/version.hpp")

target_include_directories(occam PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(occam PRIVATE occam_core)
