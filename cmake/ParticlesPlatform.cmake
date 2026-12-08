# Target platform and render backend selection.
#
#   PARTICLES_PLATFORM        Web (Emscripten) | Windows
#   PARTICLES_RENDER_BACKEND  WebGL2 | DX12

if(EMSCRIPTEN)
    set(PARTICLES_PLATFORM "Web")
    set(_particles_default_backend "WebGL2")
elseif(WIN32)
    set(PARTICLES_PLATFORM "Windows")
    set(_particles_default_backend "DX12")
else()
    message(FATAL_ERROR "Unsupported platform '${CMAKE_SYSTEM_NAME}'. Supported: Web (Emscripten), Windows.")
endif()

set(PARTICLES_RENDER_BACKEND "${_particles_default_backend}" CACHE STRING "Render backend: WebGL2 or DX12")
set_property(CACHE PARTICLES_RENDER_BACKEND PROPERTY STRINGS WebGL2 DX12)

if(PARTICLES_RENDER_BACKEND STREQUAL "WebGL2")
    if(NOT EMSCRIPTEN)
        message(FATAL_ERROR "The WebGL2 backend requires an Emscripten (web) build.")
    endif()
elseif(PARTICLES_RENDER_BACKEND STREQUAL "DX12")
    if(NOT WIN32)
        message(FATAL_ERROR "The DX12 backend requires a Windows build.")
    endif()
    message(FATAL_ERROR "The DX12 backend is not implemented yet. Use a 'web-*' preset for now.")
else()
    message(FATAL_ERROR "Unknown PARTICLES_RENDER_BACKEND '${PARTICLES_RENDER_BACKEND}'.")
endif()

message(STATUS "Particles: platform=${PARTICLES_PLATFORM}, render backend=${PARTICLES_RENDER_BACKEND}")
