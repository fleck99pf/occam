cmake_minimum_required(VERSION 3.24)

project(occam
    VERSION 1.1.0
    DESCRIPTION "Razer Synapse replacement: RGB lighting engine for a fixed set of peripherals"
    LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "occam is Windows-only by design (see CLAUDE.md, Non-goals).")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# One output dir per configuration so the exe, its config files, and any DLLs
# sit together. Deliberately not setting the per-config
# CMAKE_RUNTIME_OUTPUT_DIRECTORY_<CONFIG> variables: doing so suppresses the
# multi-config generator's automatic /<CONFIG> suffix, and Debug and Release
# would then overwrite each other in the same directory.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8 /Zc:preprocessor /EHsc)
    add_compile_definitions(
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        UNICODE
        _UNICODE)
endif()

enable_testing()

add_subdirectory(src)
add_subdirectory(tests)
