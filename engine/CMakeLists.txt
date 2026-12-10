# particles_engine: platform-independent core, renderer and simulation, plus the RHI
# backend selected for this build. Has no Qt dependency, so it can later be reused by a
# runtime player or tests.
#
#   include/particles/core        Engine, logging, math, matrices, curves, random, XML (public)
#   include/particles/scene       Scene, SceneObject, components, camera  (public)
#   include/particles/simulation  particle data, modules, renderer types, assets, instances (public)
#   include/particles/rhi         render hardware interface               (public)
#   src/rhi/<backend>             RHI implementations: webgl, later dx12
#   src/render                    frame renderer on top of the RHI

add_library(particles_engine STATIC
    include/particles/core/Base64.h
    include/particles/core/Curve.h
    include/particles/core/Engine.h
    include/particles/core/Image.h
    include/particles/core/Log.h
    include/particles/core/Math.h
    include/particles/core/Matrix.h
    include/particles/core/Random.h
    include/particles/core/Transform.h
    include/particles/core/Xml.h
    include/particles/rhi/CommandList.h
    include/particles/rhi/Descs.h
    include/particles/rhi/Device.h
    include/particles/rhi/Handle.h
    include/particles/rhi/Types.h
    include/particles/scene/CameraComponent.h
    include/particles/scene/Component.h
    include/particles/scene/ParticleSystemComponent.h
    include/particles/scene/Scene.h
    include/particles/scene/SceneObject.h
    include/particles/simulation/EmitterModule.h
    include/particles/simulation/Modules.h
    include/particles/simulation/Parameters.h
    include/particles/simulation/ParticleData.h
    include/particles/simulation/ParticleSystemAsset.h
    include/particles/simulation/ParticleSystemInstance.h
    include/particles/simulation/ParticleSystemXml.h
    include/particles/simulation/Renderers.h

    src/core/Base64.cpp
    src/core/Engine.cpp
    src/core/Log.cpp
    src/core/Xml.cpp

    src/rhi/DeviceFactory.cpp
    src/rhi/DeviceFactory.h
    src/rhi/HandlePool.h

    src/render/FrameConstants.h
    src/render/GridRenderer.cpp
    src/render/GridRenderer.h
    src/render/ParticleRenderer.cpp
    src/render/ParticleRenderer.h
    src/render/ParticleTextureCache.cpp
    src/render/ParticleTextureCache.h
    src/render/ParticleTypeRenderer.h
    src/render/Renderer.cpp
    src/render/Renderer.h
    src/render/RibbonRenderer.cpp
    src/render/RibbonRenderer.h
    src/render/SpriteRenderer.cpp
    src/render/SpriteRenderer.h

    src/scene/CameraComponent.cpp
    src/scene/ParticleSystemComponent.cpp
    src/scene/Scene.cpp

    src/simulation/Modules.cpp
    src/simulation/ParticleData.cpp
    src/simulation/ParticleSystemAsset.cpp
    src/simulation/ParticleSystemInstance.cpp
    src/simulation/ParticleSystemXml.cpp
    src/simulation/Renderers.cpp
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
