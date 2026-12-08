# particles_engine: platform-independent core, renderer and simulation, plus the RHI
# backend selected for this build. Has no Qt dependency, so it can later be reused by a
# runtime player or tests.
#
#   include/particles/core   Engine, logging, math         (public)
#   include/particles/rhi    render hardware interface     (public)
#   src/rhi/<backend>        RHI implementations: webgl, later dx12
#   src/render               frame renderer on top of the RHI
#   src/simulation           particle simulation

add_library(particles_engine STATIC
    include/particles/core/Engine.h
    include/particles/core/Log.h
    include/particles/core/Math.h
    include/particles/rhi/CommandList.h
    include/particles/rhi/Descs.h
    include/particles/rhi/Device.h
    include/particles/rhi/Handle.h
    include/particles/rhi/Types.h

    src/core/Engine.cpp
    src/core/Log.cpp

    src/rhi/DeviceFactory.cpp
    src/rhi/DeviceFactory.h
    src/rhi/HandlePool.h

    src/render/ParticleRenderer.cpp
    src/render/ParticleRenderer.h
    src/render/Renderer.cpp
    src/render/Renderer.h

    src/simulation/ParticleEmitter.cpp
    src/simulation/ParticleEmitter.h
)
add_library(Particles::Engine ALIAS particles_engine)

target_include_directories(particles_engine
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_compile_features(particles_engine PUBLIC cxx_std_20)
target_compile_definitions(particles_engine PRIVATE PARTICLES_VERSION_STRING="${PROJECT_VERSION}")
particles_set_compile_options(particles_engine)

if(PARTICLES_RENDER_BACKEND STREQUAL "WebGL2")
    target_sources(particles_engine PRIVATE
        src/rhi/webgl/WebGLCommandList.cpp
        src/rhi/webgl/WebGLCommandList.h
        src/rhi/webgl/WebGLDevice.cpp
        src/rhi/webgl/WebGLDevice.h
        src/rhi/webgl/WebGLResources.h
    )
    target_compile_definitions(particles_engine PRIVATE PARTICLES_RHI_WEBGL2=1)
    # WebGL 2.0 maps to OpenGL ES 3.0 in Emscripten.
    target_link_options(particles_engine PUBLIC "SHELL:-s MAX_WEBGL_VERSION=2")
endif()
