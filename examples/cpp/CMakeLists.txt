# =============================================================================
# Standalone build script for the BodyOS SDK examples
#
# Usage (requires an installed BodyOS SDK):
#   cmake -S examples/cpp -B build-examples -DCMAKE_PREFIX_PATH=/opt/bodyos/current
#   cmake --build build-examples -j
#
# Or from inside the examples/cpp directory:
#   cmake -S . -B build -DCMAKE_PREFIX_PATH=/opt/bodyos/current
#   cmake --build build -j
#
# Build a single example:
#   cmake --build build-examples --target sensor_read_record
#
# Notes:
#   - Uses only public SDK headers and the bodyos::bodyos_app exported target.
#   - Requires Threads, ZLIB, and libsystemd (pkg-config) on the build machine.
#   - Compilation does not require the daemon to be running; examples connect to
#     /run/bodyos/bodyos.sock at runtime.
# =============================================================================
cmake_minimum_required(VERSION 3.16)
project(bodyos_examples CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(bodyos REQUIRED)

# Put all binaries under build/bin for convenient execution or deployment
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

set(BODYOS_EXAMPLES
    sensor_read_record
    body_assist_control
    body_expert_control
    body_boost_control
    direct_motor_control
)

foreach(example IN LISTS BODYOS_EXAMPLES)
    add_executable(${example} ${example}.cpp)
    target_link_libraries(${example} PRIVATE bodyos::bodyos_app)
endforeach()
