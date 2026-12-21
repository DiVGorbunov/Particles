# particles_engine: platform-independent core, renderer and simulation, plus the RHI
# backend selected for this build. Has no Qt dependency, so it can later be reused by a
# runtime player or tests.
#
#   include/particles/core        Engine, logging, math, matrices, curves, random, XML, images,
#                                 meshes and FBX loading, vector fields (public)
#   include/particles/scene       Scene, SceneObject, components, camera  (public)
#   include/particles/simulation  particle data, modules, renderer types, assets, instances (public)
#   include/particles/rhi         render hardware interface               (public)
#   src/rhi/<backend>             RHI implementations: webgl, later dx12
#   src/render                    frame renderer on top of the RHI
#   third_party/ufbx              FBX reader (ufbx, MIT or public domain), private to the engine

add_library(particles_engine STATIC
    include/particles/core/Base64.h
    include/particles/core/Curve.h
    include/particles/core/Engine.h
    include/particles/core/Fbx.h
    include/particles/core/Image.h
    include/particles/core/Log.h
    include/particles/core/Math.h
    include/particles/core/Matrix.h
    include/particles/core/Mesh.h
    include/particles/core/Random.h
    include/particles/core/Transform.h
    include/particles/core/VectorField.h
    include/particles/core/Xml.h
    include/particles/rhi/CommandList.h
    include/particles/rhi/Descs.h
    include/particles/rhi/Device.h
    include/particles/rhi/Handle.h
    include/particles/rhi/Types.h
    include/particles/scene/CameraComponent.h
    include/particles/scene/Component.h
    include/particles/scene/Lighting.h
    include/particles/scene/MeshComponent.h
    include/particles/scene/ParticleSystemComponent.h
    include/particles/scene/Scene.h
    include/particles/scene/SceneObject.h
    include/particles/scene/SceneXml.h
    include/particles/scene/TranslateGizmo.h
    include/particles/simulation/EmitterModule.h
    include/particles/simulation/GpuSimulation.h
    include/particles/simulation/Modules.h
    include/particles/simulation/Parameters.h
    include/particles/simulation/ParticleData.h
    include/particles/simulation/ParticleSystemAsset.h
    include/particles/simulation/ParticleSystemInstance.h
    include/particles/simulation/ParticleSystemXml.h
    include/particles/simulation/Renderers.h

    src/core/Base64.cpp
    src/core/Engine.cpp
    src/core/Fbx.cpp
    src/core/Log.cpp
    src/core/VectorField.cpp
    src/core/Xml.cpp

    src/rhi/DeviceFactory.cpp
    src/rhi/DeviceFactory.h
    src/rhi/HandlePool.h

    src/render/BlendModes.h
    src/render/FrameConstants.h
    src/render/GpuAssetCache.cpp
    src/render/GpuAssetCache.h
    src/render/GpuParticleRenderer.cpp
    src/render/GpuParticleRenderer.h
    src/render/GridRenderer.cpp
    src/render/GridRenderer.h
    src/render/GizmoRenderer.cpp
    src/render/GizmoRenderer.h
    src/render/Lighting.h
    src/render/MeshDrawer.cpp
    src/render/MeshDrawer.h
    src/render/MeshParticleRenderer.cpp
    src/render/MeshParticleRenderer.h
    src/render/ParticleRenderer.cpp
    src/render/ParticleRenderer.h
    src/render/ParticleTypeRenderer.h
    src/render/PostProcess.cpp
    src/render/PostProcess.h
    src/render/Renderer.cpp
    src/render/Renderer.h
    src/render/RibbonRenderer.cpp
    src/render/RibbonRenderer.h
    src/render/SceneTargets.h
    src/render/SpriteCommon.h
    src/render/SpriteRenderer.cpp
    src/render/SpriteRenderer.h

    src/scene/CameraComponent.cpp
    src/scene/Lighting.cpp
    src/scene/ParticleSystemComponent.cpp
    src/scene/Scene.cpp
    src/scene/SceneXml.cpp
    src/scene/TranslateGizmo.cpp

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

# ufbx reads FBX models (LoadFbxMesh). Built with only what the engine uses: triangulation and
# vertex deduplication, no evaluation, subdivision or OBJ support. Its own warnings are left alone.
add_library(ufbx STATIC
    third_party/ufbx/ufbx.c
    third_party/ufbx/ufbx.h
)
target_include_directories(ufbx SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/ufbx)
target_compile_definitions(ufbx PRIVATE UFBX_MINIMAL UFBX_ENABLE_TRIANGULATION UFBX_ENABLE_INDEX_GENERATION)
target_link_libraries(particles_engine PRIVATE ufbx)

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
