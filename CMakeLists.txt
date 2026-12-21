cmake_minimum_required(VERSION 3.25)

project(Particles
    VERSION 0.1.0
    DESCRIPTION "Particle system editor"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(ParticlesPlatform)
include(ParticlesCompileOptions)

option(PARTICLES_BUILD_EDITOR "Build the Qt editor application" ON)
option(PARTICLES_BUILD_MCP "Build the engine tool of the MCP server (web builds)" ON)

# Runnable output (executables; on the web also the .html/.js/.wasm files to serve).
set(PARTICLES_OUTPUT_DIR "${CMAKE_BINARY_DIR}/bin")

add_subdirectory(engine)

if(PARTICLES_BUILD_EDITOR)
    add_subdirectory(editor)
endif()

if(PARTICLES_BUILD_MCP AND EMSCRIPTEN)
    add_subdirectory(mcp)
endif()
