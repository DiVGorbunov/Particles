# particles_editor: Qt Widgets editor application.
# On the web it is built with Qt for WebAssembly; the engine renders into a
# separate <canvas> next to the Qt UI (see web/index.html).

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets)
qt_standard_project_setup()

qt_add_executable(particles_editor
    src/main.cpp
    src/CinematicCamera.cpp
    src/CinematicCamera.h
    src/DemoScene.cpp
    src/DemoScene.h
    src/EngineHost.cpp
    src/EditableParticleSystem.h
    src/EngineHost.h
    src/ImageLoader.cpp
    src/ImageLoader.h
    src/MainWindow.cpp
    src/MainWindow.h
    src/MeshLoader.cpp
    src/MeshLoader.h
    src/ParameterTable.cpp
    src/ParameterTable.h
    src/ParticleSystemEditor.cpp
    src/ParticleSystemEditor.h
    src/ViewportCameraController.cpp
    src/ViewportCameraController.h
    src/ViewportInput.cpp
    src/ViewportInput.h
    src/ViewportGizmo.cpp
    src/ViewportGizmo.h
)

target_link_libraries(particles_editor PRIVATE
    Particles::Engine
    Qt6::Widgets
)
particles_set_compile_options(particles_editor)

# Demo assets compiled into the executable as Qt resources (":/textures/...", ":/models/...").
qt_add_resources(particles_editor "demo_assets"
    PREFIX "/"
    BASE assets
    FILES
        assets/models/crystal.fbx
        assets/models/rock.fbx
        assets/textures/explosion_8x6.png
        assets/textures/fireball_5x4.png
        assets/textures/flame_8x8.png
        assets/textures/smoke_5x5.png
        assets/textures/teal_burst_8x8.jpg
)

set_target_properties(particles_editor PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PARTICLES_OUTPUT_DIR}"
)

if(EMSCRIPTEN)
    # Names substituted into web/index.html: the generated JS file and the
    # factory function it exports.
    set(PARTICLES_EDITOR_APP_NAME "particles_editor")
    set(PARTICLES_EDITOR_EXPORT_NAME "createParticlesEditor")
    set_target_properties(particles_editor PROPERTIES QT_WASM_EXPORT_NAME "${PARTICLES_EDITOR_EXPORT_NAME}")

    # Our page replaces Qt's full-screen default shell (particles_editor.html is still generated).
    configure_file(web/index.html "${PARTICLES_OUTPUT_DIR}/index.html" @ONLY)
endif()
