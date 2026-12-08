# particles_engine: platform-independent core + the render backend selected for this build.
# Has no Qt dependency, so it can later be reused by a runtime player or tests.

add_library(particles_engine STATIC
    include/particles/core/Engine.h
    include/particles/core/Log.h
    include/particles/render/Renderer.h
    include/particles/render/RenderTypes.h

    src/core/Engine.cpp
    src/core/Log.cpp
    src/render/RendererFactory.cpp
    src/render/RendererFactory.h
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
        src/render/webgl/WebGLRenderer.cpp
        src/render/webgl/WebGLRenderer.h
    )
    target_compile_definitions(particles_engine PRIVATE PARTICLES_RENDER_WEBGL2=1)
    # WebGL 2.0 maps to OpenGL ES 3.0 in Emscripten.
    target_link_options(particles_engine PUBLIC "SHELL:-s MAX_WEBGL_VERSION=2")
endif()
