# Particles

A particle system editor: a C++20 engine, a Qt 6 UI, rendering with WebGL 2.0 on the web and DirectX 12 on the desktop.

**Live demo:** https://divgorbunov.github.io/Particles/ (a desktop browser with WebGL 2.0; about 18 MB to download).

[![The demo scene: sprites, ribbons, mesh particles, and GPU particles in curl noise and vortex vector fields](docs/preview.gif)](https://divgorbunov.github.io/Particles/)

## Current state

- `particles_engine`: `Engine` (`Init` / `Tick` / `Shutdown`; `Step` advances by a fixed time, for pictures), the scene, the RHI, the renderer and particle simulation on the CPU or the GPU;
- a scene of objects with components; a particle system is a `ParticleSystemComponent`, the camera is a `CameraComponent`;
- 3D view: a perspective camera, billboard particles, static meshes, a reference grid on the XZ plane;
- mouse navigation in the viewport: right button orbits around a point, left button pans along the camera axes, the wheel zooms;
- a cinematic camera that flies smoothly from effect to effect;
- **scene files**: the editor saves all its particle systems, where they stand and with the meshes under them, as one XML file and opens such files; it starts with the scene saved in `editor/assets/scene.xml`;
- an emitter model built from modules in Spawn / Initialize / Update stages, particle data in SoA, a deterministic RNG;
- an RHI with a **WebGL2** backend: buffers, textures, shaders, pipelines (PSO), render passes, command lists, handles;
- renderer types (the "type data" of an emitter, as in Unreal's Cascade), chosen per emitter: **Sprite**, **Ribbon** and **Mesh**;
- textured sprites with frame-by-frame (flipbook) animation: frame size in pixels, speed in frames per second or "over lifetime", each frame fading into the next; sprite rotation and spin; alpha-blended particles are sorted back to front;
- ribbons: an emitter's particles joined in spawn order into a smooth camera-facing strip, for trails;
- meshes: FBX models (read with [ufbx](https://github.com/ufbx/ufbx)) with an embedded albedo texture and normals, lit by the scene lights. A scene object draws one with a `MeshComponent`; the Mesh renderer type draws a copy per particle, each tumbling about its own axis or pointing along its velocity. Both are drawn with instancing;
- an `Opaque` blend mode for every renderer type: depth write, a cutout at alpha 0.5, drawn before everything translucent;
- **HDR rendering**: the scene is drawn in linear colour into an RGBA16F target with its own depth buffer and then post-processed: bloom, exposure, a tonemapper (AgX, ACES or Khronos PBR Neutral) and a vignette, all set on the camera. Each renderer has an HDR `intensity`, so additive particles can burn past white and glow;
- **soft particles**: translucent particles fade out where they meet opaque geometry instead of cutting a hard line into it (the shader reads the scene depth); the fade distance is set per emitter;
- a **Distortion** blend mode for sprites: the texture's red and green channels push the image behind the particle aside, for shockwaves and heat haze (applied in post-processing, with a slight chromatic split);
- **lighting**: a sun with a shadow map, a hemispheric sky/ground ambient and distance fog; scene meshes and `Lit` sprites and mesh particles are lit. **Particles emit light**: the Light module turns some of an emitter's particles into point lights, on the CPU and on the GPU (GPU lights never leave the GPU). **Lit smoke**: lit alpha-blended sprites are shaded as soft volumes and cast soft, semi-transparent shadows on the ground and on themselves (a density shadow map);
- **order-independent transparency** (weighted blended OIT) for alpha-blended sprites: overlapping translucent systems blend without sorting artifacts; switchable on the camera;
- **GPU particles**: an emitter can be simulated on the GPU instead (WebGL2 has no compute shaders, so the particles live in float textures and move in render passes); hundreds of thousands of particles at 60 FPS, drawn as sprites;
- **vector fields**, as in Unreal: a 3D grid of vectors (imported from an `.fga` file or generated: curl noise, a tornado) placed in the emitter as a box that can turn, scale and tile; the Vector Field module pushes particles with it or makes them follow it, on the CPU and on the GPU;
- the demo scene ([editor/assets/scene.xml](editor/assets/scene.xml)): sixteen separate systems on a stone floor, under a low evening sun. Twelve are built in code ([DemoScene.cpp](editor/src/DemoScene.cpp)), four were made by AI models over MCP (see below) and placed among them.
  - Front row along X: a fountain of round sparks, velocity-stretched streaks (additive), periodic bursts (alpha blend), cyan explosions from an 8×8 flipbook texture, and a column of smoke from a 5×5 flipbook texture (alpha blend, the puffs are turned and spin slowly). Around the smoke circle the Ribbons, two comets with glowing trails (ribbons behind orbiting sources, with sprite heads that light the smoke).
  - Second row behind it (z = −4): Explosion, a blast every 2.5 s (8×6 flipbook, fire turning into dark smoke, alpha blend; one big puff with a few small ones around it); Fire, a campfire of flame tongues (8×8 flipbook, additive) with embers flying up and a heat haze above it (distortion); Fireball, a bright flash every 2 s (5×4 flipbook, alpha blend, with additive flying fragments). Explosion and Fireball each send out a shockwave, a distortion ring that warps everything behind it.
  - Third row (z = −8): Crystals, crystal shards thrown up from a crystal cluster that tumble as they fall (opaque mesh particles, the shard model with its own texture), with a soft additive glow. On its sides, GPU particles in vector fields: Curl Noise, about 50 000 motes streaming along a slowly turning curl-noise field that tiles in every direction; Vortex, a dust devil of about 25 000 velocity-stretched particles pulled in at the ground, swirled up the core of a tornado field and thrown out at the top.
  - Made over MCP: Solar Confluence at the left end of the front row (x = −10), a 4.8 s cycle of a flash, a swirling accretion disk and its collapse into a small ringed planet (19 emitters, mostly single flipbook sprites); Violet Pulsar at the right end (x = 9), a pulsing violet sphere with tendrils and long streamers (12 emitters); Arcane Portal in front, right of the Fireball, two ribbon rings orbiting a glowing core in a cloud of stars; Magic Torch, a small torch flame next to the campfire.
  - Static meshes: a ring of stones around the campfire and the crystal cluster. They are child objects of their particle systems, so they move and go with them.
  - Lights and shadows: the smoke is lit and casts a soft shadow; the campfire flames, the crystal glow, some of the falling sparks and of the streaks, the cyan flipbook bursts, the heads of the ribbons and a flash under every explosion and fireball light the ground and the meshes; the Vortex dust lights the floor with GPU lights; the crystals and the shards cast sun shadows.

  Sprites are drawn with instancing.
- demo textures:
  - the sheets `explosion_8x6.png`, `fireball_5x4.png` and `flame_8x8.png` are repacked onto an even grid of 192 px frames. Nearly transparent pixels take the colour of the nearby fire (an alpha-weighted blur): the source sheets have a white background there, which would show up as a light fringe;
  - `heat_haze.png` is the campfire's distortion map: signed offsets in red and green around 128, made of a few interfering sine waves, its alpha fading out towards the edge (once generated in code, now a file so that scene files can refer to it);
  - the textures of the effects made over MCP (`solstice_*`, `violet_*`, `star_glint.png`) were drawn by the models as SVG and rasterized by the editor (MCP `add_texture`);
  - the smoke texture `editor/assets/textures/smoke_5x5.png` (1280×1280, 256 px frames) is the source smoke sheet repacked onto an even grid: the source frame step is about 295 px and its colour was premultiplied by alpha. The colour is converted to straight alpha and made grey, and transparent pixels hold the average grey, so no dark fringe appears with filtering and in mips;
- demo models: `editor/assets/models/crystal.fbx` (a six-sided crystal, 24 triangles) and `rock.fbx` (a lumpy stone, 80 triangles), each with its painted albedo texture embedded. They are made by [tools/make-demo-models.py](tools/make-demo-models.py) in Blender (`blender -b --factory-startup -P tools/make-demo-models.py`);
- an emitter can be offset and rotated inside its system, so an effect can be assembled from emitters in different places;
- `particles_editor` on Qt Widgets (built with Qt for WebAssembly): a particle system panel on the left with a tree of emitters and modules, a parameter table for the selected node, adding and removing systems in the scene, emitters and modules, picking a texture or an FBX model from disk, importing and exporting a system as XML; edits show up in the viewport immediately; a **move gizmo** on the selected system or emitter, as in 3D engines: drag an arrow to move along that axis, or a square between two arrows to move in their plane;
- an **MCP server** for AI models: a model given a task creates and edits effects with the engine's modules, sees them in the editor and improves them (see below);
- the **DX12** backend is not implemented yet: CMake says so explicitly when configuring for Windows.

## Architecture

```
editor/  (Qt)                engine/  (no Qt, static library)
┌───────────────────┐        ┌────────────────────────────────────────────────┐
│ main.cpp          │        │ core/Engine        Init / Tick / Shutdown      │
│ DemoScene ────────┼───────►│   ├─ scene/Scene                               │
│ ViewportInput     │        │   │    └─ SceneObject (transform, hierarchy)   │
│  └─ ViewportCamera│        │   │         ├─ ParticleSystemComponent         │
│     Controller ───┼───────►│   │         │    └─ simulation/ (CPU, GPU)     │
│ EngineHost ───────┼───────►│   │         ├─ CameraComponent                 │
│  rAF / QTimer     │        │   │         └─ MeshComponent                   │
│ MainWindow (UI)   │        │   └─ render/Renderer   frame passes            │
└───────────────────┘        │        ├─ render/GpuAssetCache  GPU copies     │
                             │        ├─ render/MeshDrawer  scene meshes      │
                             │        ├─ render/GridRenderer                  │
                             │        ├─ render/PostProcess  HDR → screen     │
                             │        └─ render/ParticleRenderer              │
                             │             ├─ render/SpriteRenderer           │
                             │             ├─ render/RibbonRenderer           │
                             │             ├─ render/MeshParticleRenderer     │
                             │             └─ render/GpuParticleRenderer      │
                             │ core/Fbx  FBX file → Mesh (ufbx)               │
                             │ core/VectorField  FGA files, generators        │
                             │ rhi/  IDevice, ICommandList, handles           │
                             │   ├─ rhi/webgl  WebGLDevice    ← now           │
                             │   └─ rhi/dx12   DX12Device     ← next          │
                             └────────────────────────────────────────────────┘
```

Layers: **Engine → Scene / Renderer → RHI → backend**. Code above the RHI does not know which graphics API is underneath.

### Scene (`engine/include/particles/scene`)

- **`Scene`** owns the objects and updates them every tick.
- **`SceneObject`**: a name, a local `Transform` (position, quaternion, uniform scale), a parent and children, a set of components.
- **`Component`**: behaviour attached to an object. A particle system is a `ParticleSystemComponent` component rather than a subclass of `SceneObject`, so one object can carry particles and something else as well.
- **Placement as a matrix:** `Transform::ToMatrix()`, `SceneObject::GetLocalMatrix()` / `GetWorldMatrix()` (`Matrix4x4` in `core/Matrix.h`).
- **`MeshComponent`**: draws a `Mesh` at its object's world position, rotation and scale (see [Meshes](#meshes)).
- **`CameraComponent`**: a camera at the position and rotation of its object. Projection settings (`CameraProjection`): vertical FOV 60°, near 0.05, far 500; the aspect ratio comes from the viewport. `GetViewMatrix()` is the inverse of the object's world matrix, `GetProjectionMatrix()` is a perspective projection. The scene is drawn from the first camera (`Scene::FindCamera()`), with the camera's post-processing settings (`postProcess`, see [HDR and post-processing](#hdr-and-post-processing)).

### Coordinate conventions

- The world is right-handed, **+Y is up**; the camera looks along its local **−Z**.
- `Matrix4x4` is for column vectors (`v' = M * v`, `A * B` applies `B` first) and is stored column-major, like `mat4` in GLSL and `float4x4` in HLSL by default, so it is copied into constants without transposing.
- The clip-space depth range depends on the API: `[-1, 1]` in WebGL, `[0, 1]` in D3D12. The renderer takes it from `DeviceCaps::clipSpaceDepthZeroToOne` and builds the projection for the device.

### Editor camera

`ViewportCameraController` (`editor/src`) moves the "Editor Camera" object on an orbit around a focus point (pivot):

| Input | Action |
|---|---|
| right button + move | orbit around the pivot: yaw around the world Y axis, pitch around the camera X axis (limited to ±89°) |
| left button + move | pan the camera and the pivot along the camera X and Y axes: the point at the pivot's depth follows the cursor |
| wheel | zoom towards / away from the pivot |
| one finger (touch) | orbit, as the right button; on a gizmo handle it drags the selection |
| two fingers (touch) | pinch to zoom (the distance to the pivot changes with the spread of the fingers), move them together to pan |

The initial view and sensitivity are in `ViewportCameraController::View` and `Settings`. Mouse input comes from `ViewportInput`: on the web these are DOM events of `<canvas id="viewport">`. A drag starts in the viewport and continues across the whole page until the button is released; the context menu over the viewport is disabled. Touch events are handled on the canvas itself (a touch keeps reporting to the element it started on), and the page sets `touch-action: none` there, so the browser neither scrolls nor zooms the page for these gestures. When a finger is added or lifted, the gesture starts again from where the fingers are, so the camera does not jump; a finger left over from a pinch orbits rather than grabbing the gizmo. On narrow screens (phones, up to 900 CSS pixels wide) the page puts the viewport on top and the panel below it.

The **Hide UI** button in the corner of the viewport hides the panel and gives the whole page to the scene; the small **Show UI** button that stays brings it back. It belongs to the page (`editor/web/index.html`), not to Qt: the panel is moved off the page and keeps its size and state.

### Cinematic camera

The **Cinematic camera** button at the top of the panel starts a flight over the demo's effects, in a loop: the whole scene, then each system in turn (the ribbons together with the smoke they circle). The shots are in `CreateDemoShots` ([DemoScene.cpp](editor/src/DemoScene.cpp)) and find their systems by name, so after `Open scene...` the flight shows the systems of the new scene that it knows. Pressing the button again (it now reads **Stop the flight**), or moving the camera by hand, ends the flight, and the camera stays where it was.

`CinematicCamera` (`editor/src`) goes through a list of `CinematicShot`s: an object to show, the orbit view it is seen from and how fast that view turns. The camera is never still and its speed never jumps: it turns slowly during a shot, and a flight blends between the two turning views with a smootherstep, going the short way round and backing off in the middle of a long way. Shots follow their objects when these are moved, and shots of removed objects are left out. It drives the same `ViewportCameraController` as the mouse, once per frame (`EngineHost::FrameStarting`). The demo's shots are in `CreateDemoShots` (`DemoScene.cpp`); systems added in the panel are not part of the flight.

### Move gizmo

Selecting a particle system or an emitter in the panel shows a move gizmo at it: three arrows along the world axes (X red, Y green, Z blue) and three squares between them, each in the colour of the axis it does not move along.

- **Dragging** an arrow with the left button moves the selection along that axis; dragging a square moves it in the plane of its two arrows. The grabbed point stays under the cursor: every mouse move casts a ray from the camera through the cursor and takes its closest point on the axis line, or where it crosses the plane, against the one grabbed at the press. A left press anywhere else still pans the camera. The handle under the cursor is drawn yellow and the cursor becomes a move cursor; while dragging, the other handles dim.
- **What moves:** a system's position, or an emitter's offset in its system (the world point is taken into the system's space, so it works for turned systems too). The parameter table follows the drag a few times a second and shows the exact value when it ends; editing the position in the table moves the gizmo.
- **Shape:** the gizmo keeps its size on screen (`TranslateGizmo::screenSize`, a share of the viewport height). An arrow pointing at the camera, or a square seen edge-on, fades out and cannot be grabbed, since a small mouse move there would throw the selection far away.
- **Code:** `TranslateGizmo` ([scene/TranslateGizmo.h](engine/include/particles/scene/TranslateGizmo.h)) is the state the editor sets on the scene (`Scene::gizmo`: shown, position, hovered and active handle) and the geometry both sides share: picking a handle with a ray (`PickGizmo`) and the point a ray gives on a handle's line or plane (`ProjectOnHandle`). `GizmoRenderer` draws it into the swapchain after post-processing, so tonemapping and bloom do not change its colours and nothing in the scene hides it; it clears the swapchain's depth buffer for itself, so the arrows hide each other. `ViewportGizmo` (`editor/src`) does the dragging; `ParticleSystemEditor` gives it the selected system or emitter.

### Particle system panel

The left panel of the editor ([ParticleSystemEditor](editor/src/ParticleSystemEditor.h)):

- **Tree:** "Camera & post-processing" at the top (the field of view and the camera's post-processing settings), then system (scene object) → emitter → `Renderer` and the `Spawn` / `Initialize` / `Update` stages → modules. The check box of a module enables and disables it.
- **Parameter table** ([ParameterTable](editor/src/ParameterTable.h)) of the selected node. Each parameter type has its own editor:
  - number: a slider and an input field;
  - range and vector: min/max and x/y/z fields;
  - flag: a check box;
  - enumeration: a drop-down list;
  - colour: a swatch button that opens R/G/B/A sliders on click;
  - curve and gradient: a list of keys (time, value) with "Add key" and "x" buttons;
  - texture: "Browse..." opens a file picker (the browser dialog on the web); the image is decoded by Qt and goes to the renderer at once;
  - mesh: "Browse..." opens an `.fbx` file, read by the engine's FBX loader with its embedded texture; the row shows the file name and the triangle count, "x" goes back to the default cube;
  - vector field: the row shows the field's name and grid size; "Change" opens a menu to generate curl noise or a vortex (picking the same pattern again gives the next seed, another variation) or to import an `.fga` file; "x" removes the field.

  For a system the table shows the object's name, position and rotation (Euler angles); for an emitter its name, `maxParticles`, simulation space, simulation target (CPU or GPU), and offset and rotation inside the system; for `Renderer` its type (Sprite, Ribbon or Mesh) and that type's parameters: blend mode, texture, HDR intensity and soft fade distance (distortion strength for sprites), then alignment and flipbook for sprites, texture mode, tile length and subdivisions for ribbons, or the mesh, alignment and spin axis for meshes. Changing the type keeps the blend mode and texture.
- **Buttons:**
  - `+ System` adds a new system "Particle System N" with one default emitter to the scene;
  - `+ Emitter` adds an emitter with a default set of modules (visible at once), `+ Module` opens a menu of all modules by stage;
  - `Remove` deletes the selected node: a module, an emitter or a whole system. A system's object leaves the scene (`Scene::DestroyObject`, together with its child objects), and the selection moves to a neighbouring system;
  - `Restart` restarts the system.

  New and imported systems are placed in rows of five in front of the demo row, on its columns (z = 2.5, 5, ...), at the first spot with no other system next to it; the spot of a removed system becomes free again.
- **Scene:** `Save scene...` saves every system as one scene file (`scene.xml`; see [Scene file format](#scene-file-format-xml)), `Open scene...` replaces every system with those of a scene file (the cinematic camera then tours the new ones). A file that cannot be read changes nothing.
- **Files:** `Export...` saves the selected system (any of its nodes may be selected) as `<name>.xml`: on the web the browser saves the file, on the desktop a save dialog opens. `Import...` opens a file picker, loads the system and adds it to the scene as a new object, like `+ System`. A parse error is shown at the bottom of the panel with its line number; of the warnings (unknown module, bad value) the first is shown there too, and all of them go to the console.
- **Edits go straight into the asset**, and the running system picks them up on the next frame. Changes that make live particles invalid (an emitter added or removed, `maxParticles`, the simulation space or the simulation target changed) restart the system.
- **How the table learns the parameters:** modules and emitter settings report them through `ParameterVisitor` ([Parameters.h](engine/include/particles/simulation/Parameters.h)): `Reflect(visitor)` calls `visitor.Float({ "drag", "Drag" }, drag, {min, max, step})` and so on. A parameter has two names: `id` is a stable key in files, `label` is the caption in the editor and can change without breaking files; enumeration options work the same way (`ChoiceOption`). The engine knows nothing about Qt. The list of all module types for the menu is `GetModuleTypes()` in [Modules.h](engine/include/particles/simulation/Modules.h); each type has a stable `id` for files.

### Particle system file format (XML)

[ParticleSystemXml.h](engine/include/particles/simulation/ParticleSystemXml.h): `SaveParticleSystemXml(asset)` and `LoadParticleSystemXml(xml, decodeImage)`. Serialization uses the same reflection: the writer and the reader are two more `ParameterVisitor`s, so a new module parameter is saved without extra code.

```xml
<ParticleSystem version="1" name="Sparks">
  <Emitter name="Sparks" maxParticles="2000" simulationSpace="World" simulationTarget="CPU" offset="0 0 0" rotation="0 0 0">
    <Renderer type="Sprite" blendMode="Additive" alignment="Camera" frameWidth="0" ... loop="true" cycles="1"/>
    <Module type="SpawnRate" enabled="true" rate="450"/>
    <Module type="ConeShape" enabled="true" angle="30" radius="0.02" speed="1.3 2"/>
    <Module type="SizeOverLife" enabled="true">
      <Curve id="curve">
        <Key time="0" value="1"/>
        <Key time="1" value="0.3"/>
      </Curve>
    </Module>
  </Emitter>
</ParticleSystem>
```

- Attributes are parameters by their `id`; ranges, vectors and colours are space-separated numbers, always with a decimal point and in the shortest form that reads back into the same `float`. Curves and gradients are child `<Curve>` / `<Gradient>` elements with `<Key>` keys.
- Modules are written by stage in stack order and on load go into the stack of their stage.
- `<Renderer type>` is the renderer type's `id` (`Sprite`, `Ribbon`, `Mesh`), and the other attributes are that type's parameters. A file without `type` is read as `Sprite`, as files were before ribbons; an unknown type is skipped with a warning, and the emitter draws sprites.
- **The texture is embedded in the file** (Base64), so the file is self-contained: the original image file (`encoding="file"`, `Image::sourceFile`), or raw RGBA8 when there is none (`encoding="rgba8"`, with `width` and `height`). The engine does not decode images: `LoadParticleSystemXml` asks the host (`ImageDecoder`), and the editor decodes them with Qt.
- **So is the model** of a Mesh renderer: `<Mesh id="mesh" name="crystal.fbx" encoding="file">` holds the FBX file in Base64 (`Mesh::sourceFile`), and the loader reads it back with `LoadFbxMesh`, decoding its texture with the same `ImageDecoder`. A mesh built in memory has no file and is not saved; the emitter then loads with the default cube.
- **Vector fields** are saved the cheap way when they can be: a generated field as its recipe, `<VectorField id="field" name="Vortex" generator="Vortex" resolution="32" frequency="3" seed="1"/>`, which the loader generates again (the same recipe gives the same vectors); an imported one as its `.fga` file in Base64 (`encoding="file"`, `VectorField::sourceFile`).
- **Loading is tolerant:** whatever is missing from the file keeps its default; a bad value, an unknown attribute, element or module type is skipped with a warning (`ParticleSystemLoadResult::warnings`, with the line number). Only invalid XML and a foreign root element are errors.
- **In a scene file** the files are not embedded where they are used: `XmlFileTable` keeps each once, and a texture, mesh or field names it by id (`<Texture id="texture" name="flame_8x8.png" file="4"/>`). Assets that share a file share what was decoded from it too: one image and one GPU texture for all the emitters that use it. `WriteParticleSystemElement` / `ReadParticleSystemElement` are the element-level functions for such documents.
- The XML parser and writer are our own, with no dependencies ([core/Xml.h](engine/include/particles/core/Xml.h)): elements, attributes, text, entities, CDATA; comments and `<?...?>` are skipped. Base64 is in [core/Base64.h](engine/include/particles/core/Base64.h).
- Save → load → save gives a byte-identical file (checked on the demo systems, including Flipbook with its texture).

### Scene file format (XML)

[SceneXml.h](engine/include/particles/scene/SceneXml.h): `SaveSceneXml(objects, library)` and `LoadSceneXml(xml, scene, decodeImage, library)`. A scene file holds objects with their transforms, particle systems (the element of the particle system format, plus the instance's `seed`), static meshes and child objects; the files of all their assets come once each at the end.

```xml
<Scene version="1">
  <Object name="Fire" position="-1.25 0 -4" rotation="0 0 0" scale="1">
    <ParticleSystem version="1" name="Fire" seed="7">
      <Emitter name="Flames" ...><Renderer type="Sprite" ...><Texture id="texture" name="flame_8x8.png" file="4"/></Renderer>...</Emitter>
    </ParticleSystem>
    <Object name="Stone 1" position="0.62 0.08 0" rotation="0 10 0" scale="0.36">
      <Mesh name="rock.fbx" file="6"/>
    </Object>
  </Object>
  <File id="4" name="flame_8x8.png" library="textures/flame_8x8.png"/>
  <File id="25" name="my_texture.png">...Base64...</File>
</Scene>
```

- **Library files.** A file the host has in a library of its own is named by its path there instead of embedded (`SceneLibrary`: `findFile` finds a library file with the same bytes when saving, `readFile` reads it when loading). The editor's library is its built-in assets, `editor/assets/textures` and `models` ([SceneFile.cpp](editor/src/SceneFile.cpp)): the startup scene refers to all its files this way and stays a small text file (about 100 KB), while a scene saved with a texture picked from disk embeds that texture and opens anywhere.
- **Rotations** are Euler angles in degrees, read back from the quaternion (`Quat::ToEulerDegrees`, the set that turns less around X and Z, rounded to 0.0001°).
- **Left out:** cameras, meshes made in memory (the ground, which belongs to the editor's stage) and a mesh component's own texture. The editor saves its particle systems' objects, with everything under them; an object without a particle system at the top level of a file is skipped with a warning, since the panel could not show it.
- **Loading is tolerant**, as for particle systems: what cannot be read is skipped with a warning (with its line); only invalid XML and a foreign root element are errors, and then nothing is added to the scene.
- **The startup scene.** The editor starts with `editor/assets/scene.xml`, compiled in with the other assets; if it is missing or broken, with the demo built in code. `?demo` in the page's address (`--demo` on the desktop) shows the demo built in code instead, to see a change to `DemoScene.cpp`. To change the startup scene: arrange the systems in the editor, `Save scene...`, put the file at `editor/assets/scene.xml` (and any new texture into `editor/assets/textures`, so that the scene refers to it rather than embeds it) and build again.

### Particle simulation (`engine/include/particles/simulation`)

- **Asset and instance are separate.** `ParticleSystemAsset` / `EmitterAsset` are the description (what the editor edits and what is saved to files). `ParticleSystemInstance` / `EmitterInstance` are the live state: particles, time, RNG. One asset can be played by many instances.
- **An emitter is a set of modules by stage:**

  | Stage | What it does | Modules |
  |---|---|---|
  | Spawn | how many particles are born per frame | `SpawnRate`, `SpawnBurst` |
  | Initialize | initial values of new particles | `ConeShape`, `SphereShape`, `OrbitLocation`, `InitLifetime`, `InitSize`, `InitColor`, `InitRotation` |
  | Update | changes to live particles | `Gravity`, `Drag`, `SizeOverLife`, `ColorOverLife`, `RotationOverLife`, `SizeOverVelocity`, `VectorField`, `Light` |
  | Render | how to draw | a `RendererDesc` of the chosen type: `SpriteRendererDesc` (blend mode, alignment to the camera or along velocity, texture and its animation) `RibbonRendererDesc` (blend mode, texture, texture mode, subdivisions) or `MeshRendererDesc` (blend mode, mesh, texture, alignment, spin axis) |

- **Modules have no state:** only parameters, and they process a whole range of particles at once. The emitter integrates `position += velocity * dt` after all Update modules.
- **Particle data in SoA** (`ParticleData`): a separate array per attribute, which suits SIMD and a future move to the GPU.
- **Particles stay in spawn order**, oldest first: `ParticleData::RemoveExpired` compacts the arrays once per frame and keeps the order of the survivors. Ribbons are drawn through the particles in this order.
- **Spawn time:** Initialize modules get a `SpawnContext`, the emitter time span `[previousTime, time)` in which the new particles are born. `OrbitLocation` (Orbit Location) uses it: the source goes round a circle in the emitter's XZ plane at `speed` degrees per second and bobs `waves` times per turn, and the particles of one step are spread along the arc it covered, so a ribbon through them stays smooth at any frame rate.
- **Particle seed** (`ParticleData::seed`): at birth the emitter gives each particle a random number. Update modules that need their own per-particle value (a spin speed between min and max) get it through `ParticleRandom(seed, stream)`: it stays the same for the particle's whole life and is not stored anywhere. Each module has its own `stream` numbers, so the values of different modules do not coincide.
- **Sprite and flipbook** (`SpriteRendererDesc`): `texture` is an `Image` (RGBA8 in memory; without a texture a soft round dot is drawn), multiplied by the particle colour. `animation` (`SpriteAnimation`) splits the texture into a grid of `frameWidth × frameHeight` pixel frames (left to right, top to bottom; `frameCount` limits the number of frames) and plays them by particle age:
  - `FramesPerSecond`: `framesPerSecond` frames per second; `loop` loops or stops on the last frame;
  - `OverLifetime`: the whole sequence `cycles` times over the particle's lifetime.

  With `blendFrames` (on by default) every frame cross-fades into the next one, so a slow flipbook does not jump: a puff of smoke shows each of its 25 frames for almost 0.2 s. The pixel shader samples both frames and mixes them weighted by alpha, so the hidden colour of transparent texels does not show. A looping sequence fades from the last frame into the first; one that ends stops on its last frame. Turn it off for frames that must stay crisp, like pixel art.

  The frames and their mix are computed on the CPU (`GetFrameSample`) and go to the shader as UV rectangles per particle; GPU emitters do the same in their vertex shader. Particles with the same blend mode and texture are drawn in one draw call.
- **Alignment** (`SpriteAlignment`): `Camera` keeps the sprite upright on screen; `Velocity` points the sprite's X axis along the velocity, which `SizeOverVelocity` needs.
- **Rotation:** the `rotation` attribute is the sprite's angle on screen in radians, positive counter-clockwise.
  - `InitRotation` (Initial Rotation) sets the initial angle: random between min and max, in degrees (0…360 by default).
  - `RotationOverLife` (Rotation Over Life) spins the sprite: `rotation += speed * curve(age / lifetime) * dt`. The speed in degrees per second is chosen per particle between min and max once for its whole life; the `curve` changes it over the lifetime (for example, slows it down); with `randomDirection` about half of the particles spin the other way.

  Rotation applies to sprites with `Camera` alignment; with `Velocity` the velocity sets the sprite's axis and the angle is not used. A mesh particle turns by the same angle about its spin axis (see the Mesh type).
- **`SizeOverVelocity`** stretches a particle along its direction of flight (sparks, rain): the width stays `size`, the length is `size + speed * lengthPerSpeed`, but no more than `size * maxStretch`. The result is stored in the `stretch` attribute (length / width) and applies with `Velocity` alignment. The module reads the current size and velocity, so it goes after `SizeOverLife`, `Gravity` and `Drag`.
- **Parameters:** `FloatRange` (a random value between min and max), `FloatCurve` and `ColorGradient` (piecewise-linear curves over the lifetime).
- **Determinism:** our own PCG32 (`Random`), the seed is set per instance, and each emitter has its own stream. The same seed gives the same result on every platform.
- **Emitter placement in the system:** `EmitterAsset::offset` and `rotationDegrees` (Euler angles) set its transform relative to the system's object (`GetLocalTransform()`). The shape emits around this point along the rotated axes, so the emitters of one effect can stand in different places and face different directions. No restart is needed: new particles are born at the new place right away.
- **Simulation space:** `World` keeps particles in the world when the object moves; `Local` moves them with the object (in emitter space, that is, including its offset and rotation).
- **Sprites** (`SpriteRenderer`) gathers the particles of all sprite emitters into one instance buffer and draws them in batches by blend mode and texture. Quads are turned to face the camera in the vertex shader (in view space) and rotated by `rotation`; with velocity alignment their X axis follows the projection of the velocity onto the screen plane and is stretched by `stretch`, and a streak gets shorter when flying towards or away from the camera.
- **Draw order:** the result of alpha blending depends on order, so the particles of an `AlphaBlend` emitter are sorted back to front every frame (by view-space depth). Additive blending does not depend on order and is not sorted. `Opaque` emitters write depth and are drawn before all translucent ones, so their order does not matter either. Particle systems are drawn from the farthest to the nearest by the depth of their object, and the emitters inside a system in their order. Particles of different systems are not sorted against each other, so translucent systems that reach deep into one another may blend incorrectly.
- **Frame:** `Renderer` writes `FrameConstants` (view, projection, viewport size and the constants that turn depth back into distance) to a uniform buffer once per frame; the grid (`GridRenderer`), meshes and particles all use it. First the passes that move GPU particles (into their own textures), then the scene passes into the HDR target and post-processing (see [HDR and post-processing](#hdr-and-post-processing)).

### Renderer types (emitter type data)

- **What an emitter is drawn as** is its `renderer`: a `RendererDesc` ([Renderers.h](engine/include/particles/simulation/Renderers.h)) of one of the registered types. `GetRendererTypes()` lists them, each with a stable `id` for files, a `name` for the editor and a factory; the editor's Type list and the XML loader both read this registry.
- **A type has two halves.** On the asset side, a `RendererDesc` subclass holds its parameters and reports them through `Reflect`, so the parameter table and XML come for free. On the render side, a `ParticleTypeRenderer` ([engine/src/render](engine/src/render/ParticleTypeRenderer.h)) turns the emitters of that type into GPU work: `BeginFrame`, `Submit` per emitter, `Upload`, `DrawBatch`.
- **`ParticleRenderer` dispatches:** it hands each emitter to the type renderer with the same `GetTypeId()` and keeps two draw lists in submission order, one for `Opaque` emitters and one for the translucent ones. An emitter joins the previous batch of its list only when that batch belongs to the same type renderer (and the type renderer agrees: same blend mode, same texture), so emitters of different types still draw in their order and alpha blending between them stays correct. Textures and meshes are uploaded once and shared by all type renderers and the scene meshes (`GpuAssetCache`, owned by `Renderer`).
- **Blend modes** (`BlendMode`): `Additive`, `AlphaBlend` and `Opaque` for every type, `Distortion` for sprites only (`RendererDesc::SupportsDistortion`; changing the type of a distortion emitter to one without it falls back to `Additive`). `Opaque` writes depth and blends nothing; pixels with alpha below 0.5 are discarded, so a texture can still cut out a shape (a hard-edged disc from the default sprite dot). `Distortion` draws no colour at all: see [HDR and post-processing](#hdr-and-post-processing).
- **Shared renderer parameters:** `intensity` multiplies the particle colour (in linear space, before tonemapping), so values above 1 make additive particles glow and bloom; `softFadeDistance` (world units, 0 = off) fades translucent particles near opaque surfaces.
- **Ribbon** (`RibbonRenderer`): the particles of one emitter, newest to oldest, become the points of a strip. Each point has the particle's position, colour and size (the width); `subdivisions` adds Catmull-Rom points between them for a smooth curve. The strip faces the camera: the vertex shader moves each edge vertex sideways along `cross(tangent, view direction)` in view space. U runs along the ribbon (`Stretch`: 0 to 1 over its whole length; `Tile`: one repeat per `tileLength` world units), V across it; the default texture is white with a soft edge across the strip. One ribbon per emitter; its segments are not sorted, so a translucent ribbon that crosses itself may blend incorrectly.
- **Mesh** (`MeshParticleRenderer`): each particle is a copy of `mesh` (a unit cube when there is none), scaled by `size`, tinted by the particle colour, with the mesh's own texture unless `texture` is set. Opaque by default. Orientation (`MeshAlignment`):
  - `SpaceAxes`: the mesh keeps the axes of the simulation space and turns by the particle's `rotation` about its `spinAxis`: the mesh's X, Y or Z, or a random axis per particle (from its seed, so it stays the same for its whole life);
  - `Velocity`: the mesh's +Y points along the velocity, and `rotation` turns it about that direction.

  Alpha-blended mesh particles are sorted back to front; the triangles inside one mesh are not.
- **Adding a type**: a `RendererDesc` subclass with `kTypeId`, `kTypeName` and `Reflect`; a line in the registry in [Renderers.cpp](engine/src/simulation/Renderers.cpp); a `ParticleTypeRenderer` created in `ParticleRenderer`'s constructor. The editor, XML and the rest of the engine need no changes.
- **Only drawing is typed.** Where particles are simulated is a separate emitter setting, `simulationTarget` (see [GPU particles](#gpu-particles)); GPU emitters are drawn as sprites whatever their renderer type. Unreal's Beam data (its own source/target simulation) would need a simulation type of its own.

### HDR and post-processing

- **Linear HDR.** The scene is drawn into a scene colour target (RGBA16F; RGBA8 without `DeviceCaps::floatRenderTargets`, then nothing goes past 1) with a D24S8 depth texture, both owned by `PostProcess` ([PostProcess.h](engine/src/render/PostProcess.h)) and resized with the canvas. Colour textures are sampled as sRGB (`Format::RGBA8UnormSrgb`), so the hardware decodes them to linear; particle, mesh and grid colours are converted to linear in the vertex shader and multiplied by the renderer's `intensity`. Data textures (vector fields, distortion maps) stay linear (`ImageColorSpace::Linear` in `GpuAssetCache`).
- **Frame passes:**
  1. *GPU simulation* of GPU emitters, and the GPU particle lights (see [Lighting and shadows](#lighting-and-shadows)).
  2. *Shadows* (when the sun casts them): a depth-only sun shadow map of opaque meshes and mesh particles, then the density shadow map of lit alpha-blended sprites.
  3. *Opaque*: scene meshes and opaque particles, writing depth.
  4. *Depth copy*: `ICommandList::CopyTexture` blits the depth into a second texture, bound for the rest of the frame at slot 7 (`kSceneDepthSlot`). A pass cannot read the depth it is testing against, so translucent shaders read the copy.
  5. *Translucent*: the grid, then translucent particles, depth-tested against the opaque scene. The grid is drawn after the copy, so particles do not fade against it.
  6. *OIT* (when on and some sprite emitter is alpha-blended): those particles into the two OIT targets, then the resolve over the scene colour (see [Order-independent transparency](#order-independent-transparency)).
  7. *Distortion* (only when some emitter uses it): distortion sprites write signed screen-space offsets, added together, into an RGBA16F buffer, depth-tested so walls in front hide them.
  8. *Post-processing* into the swapchain: distortion, bloom, composite.
  9. *Gizmo* (when the editor shows one): the move gizmo over the finished image (see [Move gizmo](#move-gizmo)).
- **Soft particles:** the pixel shader turns both its own depth and the depth copy under it into view distance (`LinearDepth`, from the projection's A and B terms in `FrameConstants::depthParams`, for both clip-depth conventions) and multiplies alpha by `saturate((scene − particle) / softFadeDistance)`. Distortion fades the same way.
- **Distortion:** the texture's RG channels are a direction (128 is no offset; R points along the sprite's right edge, G up), scaled by the texture alpha, the particle alpha and `distortionStrength`. The vertex shader turns the sprite's screen axes and size into a UV offset scale, so a shockwave keeps its strength in world units as it moves away. Without a texture the default is a ring lens. Post-processing samples the scene at `uv + offset`, red and blue a little further and nearer than green for a slight chromatic split.
- **Bloom:** a prefilter at half resolution (13-tap downsample with a Karis average against fireflies, exposure and a soft threshold: `bloomThreshold`, `bloomSoftKnee`), then a chain of up to six 13-tap downsamples and tent-filtered upsamples (`bloomScatter` mixes each level with the next, wider one). The result is added to the scene with `bloomIntensity`.
- **Composite:** exposure in stops, the tonemapper (`Tonemapper`: `None` clamps; `Aces` is the Hill fit of ACES; `AgX` the minimal AgX fit, the default, which keeps saturated highlights from turning into flat white and holds the dark background; `Neutral` is Khronos PBR Neutral, closest to the colours as authored), vignette, sRGB encoding and a little noise against banding in the dark gradients.
- **Settings** live on the camera: `CameraComponent::postProcess` (`PostProcessSettings`: `exposure`, `tonemapper`, `bloom`, `bloomIntensity`, `bloomThreshold`, `bloomSoftKnee`, `bloomScatter`, `distortion`, `vignette`, `orderIndependentTransparency`), edited under "Camera & post-processing" in the editor.
- **Limits:** distortion is for sprites (CPU and GPU), not ribbons or meshes; translucent meshes do not fade softly; without float render targets bloom and distortion still run but there is no HDR headroom. On the web there is no MSAA in the scene target.

### Lighting and shadows

- **Settings** are the scene's: `Scene::lighting` (`LightingSettings`, [scene/Lighting.h](engine/include/particles/scene/Lighting.h)): the sun's azimuth, elevation, colour and intensity, sky and ground colours with an ambient intensity, shadows on/off with their distance, the particle shadow density, particle lights on/off and the fog density. The editor shows them under "Lighting & shadows". `Renderer` turns them into a `LightingConstants` uniform block (slot 2, [render/Lighting.h](engine/src/render/Lighting.h)) that every lit shader reads, with the shadow maps and the GPU light texture at texture slots 8–10.
- **What is lit:** scene meshes always; sprites and mesh particles when their renderer's `lit` flag is on (ribbons and distortion never). Surfaces get Lambert sun light with the shadow, a hemispheric ambient (sky above, ground below, by the normal) and the point lights. Sprites are lit as soft volumes: their normal bulges out like a sphere, the sun wraps all the way round (the side away from it is dim, not black) and scatters forward, so smoke against the sun glows at its edges. A sprite reads its shadows (sun shadow map and particle density) on that sphere — the particle's center plus the bulging normal times 0.35 of its size — not on the flat camera-facing quad: on the quad, a puff's own density cut it with a straight shadow line that turned with the camera. Lit colours then fade into the background with distance (squared exponential fog). Mesh normals come from the FBX (generated when missing) and turn with the instance.
- **Sun shadows:** an orthographic 2048² depth map (`D32Float`) fitted every frame around the part of the view frustum within `shadowDistance`, its size rounded up and its centre snapped to whole texels (of the coarser density map below, so of both maps) so the edges do not shimmer as the camera moves; casters up to 40 units behind it towards the sun still cast. Opaque meshes and mesh particles cast. It is read with a 3×3 bilinear PCF and a normal offset against acne, and fades out at the edge of the shadowed region.
- **Particle shadows** (density shadow map): lit alpha-blended sprites are drawn from the sun into an RGBA16F 512² map, adding up their optical density `d = −ln(1 − alpha)` and its depth moments (`d`, `d·z`, `d·z²`). A receiver works out from the mean and spread of that depth how much of the density lies in front of it, and lets `exp(−density · particleShadowDensity)` of the sun through, so smoke shadows the ground, meshes and itself softly, and only where it is in front. Both maps use the same sun camera, so sprites billboard towards the sun there. The spread is a small difference of large sums, which half floats would round away with `z` over the whole shadow box (about 100 units), so the moments have a depth scale of their own: −1..1 over the depths of the frame's shadow-casting particles, with zero, where half floats are the most precise, in the middle (`FindShadowDensityDepths`; GPU emitters count by their position).
- **Particle lights:** the `Light` module makes up to `maxLights` particles of an emitter into point lights, picked evenly among its particles. The light's colour is `color × intensity` (times the particle colour and alpha with `useParticleColor`), its radius the particle size × `radiusScale`; the falloff `(1 − (d/r)²)² / (d² + 0.25)` reaches zero at the radius. CPU emitters collect their lights after the simulation, and the 32 strongest of the frame go into the uniform block. GPU emitters write theirs on the GPU: after the simulation a pass of points copies the chosen slots' position, size and colour into a 32×2 RGBA32F light texture, which lit shaders read like the CPU lights, so nothing is read back. The module draws nothing by itself: an emitter that should only shine draws its sprites with intensity 0.
- **Limits:** one sun, no shadows from point lights; translucent meshes do not cast; additive particles neither cast nor receive shadows; the density map covers the same region as the sun map at a lower resolution.

### Order-independent transparency

- **Weighted blended OIT** (McGuire and Bavoil, 2013). With `orderIndependentTransparency` on (the default), alpha-blended sprites, CPU and GPU, are drawn in any order into two RGBA16F targets: the sums of premultiplied colour × weight and alpha × weight, and the product of `(1 − alpha)`. The weight falls off with view depth (equation 7 of the paper, clamped), so nearer layers count more. A full-screen resolve puts their weighted average over the scene by the total coverage. Systems that reach into each other blend without sorting artifacts, and so do unsorted GPU particles.
- **What stays as before:** additive particles (their order does not matter) are drawn before the resolve, opaque ones in the opaque pass; ribbons and alpha-blended mesh particles keep the sorted path. With OIT off, or without float render targets, alpha-blended sprites are sorted back to front per emitter as described above.
- **Trade-off:** it is an approximation: many dense layers at a similar depth average out instead of the front one hiding the rest, which suits smoke and dust better than solid-looking sprites.

### GPU particles

`EmitterAsset::simulationTarget = Gpu` keeps the emitter's particles in GPU memory ([GpuSimulation.h](engine/include/particles/simulation/GpuSimulation.h)). WebGL2 has no compute shaders, so the simulation is done in render passes into float textures, and nothing is ever read back.

- **The CPU decides who is born and when slots free up.** Spawn and Initialize modules run on the CPU as usual, for the newborns of the step only. A particle's lifetime is fixed at birth, so `EmitterInstance` knows when each one dies: it keeps the death times in a min-heap, frees the slots of particles whose time has come and gives each newborn the lowest free slot, so the used slots stay packed at the start of the storage (`usedSlots`). The particle count needs no readback either.
- **Update modules describe themselves** instead of running: `UpdateModule::AppendToGpuSimulation` adds the module to a `GpuSimulationDesc`, a fixed program the GPU runs for every particle each step. `Gravity` adds to the acceleration, `Drag` multiplies the damping, `VectorField` adds a field (up to 4), `RotationOverLife` sets the spin (one per emitter), `Light` makes some particles point lights (see [Lighting and shadows](#lighting-and-shadows)); `SizeOverLife`, `ColorOverLife` and `SizeOverVelocity` are applied when drawing, from the particle's age and velocity. A module that cannot run on the GPU is skipped with a warning in the console. The program runs in a fixed order (acceleration, fields, damping, spin, then the position), whatever the order of the stack.
- **State textures** (`GpuParticleRenderer`), one texel per slot, rows of up to 256 slots, RGBA32F: positions (xyz, age) and velocities (xyz, rotation), two of each that take turns being read and written, plus attributes (lifetime, start size, seed) and start colours written at birth. A slot is alive while `age < lifetime`; new storage is cleared, so every slot starts free.
- **One step** is two passes before the main pass. A pass of points writes the newborns into their slots (`gl_PointSize = 1`, four render targets at once) with age `-dt`; then a full-screen pass, scissored to the rows of used slots, reads the current state and writes the next one, so the newborns get their first step exactly as on the CPU. Each simulation step runs once, so a paused system is drawn as it is.
- **Drawing** is one instanced quad per used slot: the vertex shader reads its particle from the textures (`texelFetch` by `gl_InstanceID`), moves free slots out of clip space and builds the same camera-facing quad as `SpriteRenderer` (the GLSL is shared, [SpriteCommon.h](engine/src/render/SpriteCommon.h)), with size and colour over life from 32-sample lookup tables in the emitter's uniform block, stretch, rotation and the flipbook frame.
- **Limits:** particles are not sorted, so `AlphaBlend` GPU emitters blend in the wrong order unless OIT is on (additive ones look right); the GPU draws sprites only; per-particle random values on the GPU use the low 24 bits of the seed (exact as a float), so a GPU emitter does not repeat its CPU twin particle for particle. Rendering into float textures needs `EXT_color_buffer_float` (`DeviceCaps::floatRenderTargets`); without it GPU emitters are not drawn and a warning says why. `maxParticles` goes up to 1 000 000.

### Vector fields

- **`VectorField`** ([core/VectorField.h](engine/include/particles/core/VectorField.h)): a grid of `sizeX × sizeY × sizeZ` vectors (up to 128 per axis) over a box `boundsMin..boundsMax`, sampled at cell centres with trilinear filtering; along a tiled axis the grid wraps around.
- **Sources:** `LoadFga` / `SaveFga` read and write the FGA text format of Unreal and the usual field tools (sizes, bounds, then the vectors, x fastest); `GenerateVectorField` builds one from a `VectorFieldGenerator` recipe: `CurlNoise` (the curl of periodic noise: it swirls without sources or sinks, and tiles) or `Vortex` (a tornado: air spirals in at the bottom, climbs a core that widens with height and spreads out at the top). Generated fields fill a -1..1 box and are scaled so the longest vector is 1.
- **`VectorFieldModule`** (Update) places the field's box in the emitter: `offset`, `rotation` and `rotationRate` (degrees per second, so the field can turn), `scale`, and tiling per axis. Inside the box the field vector `f`, turned with the box and multiplied by `intensity`, changes the velocity as `lerp(velocity + f·dt, f, blend)` with `blend = 1 - (1 - tightness)^(30·dt)`: tightness 0 is a pure force, 1 makes particles move with the field, at any frame rate. Outside the box (on axes that do not tile) particles keep their velocity.
- **On the GPU** a field is a 3D RGBA16F texture (`GpuAssetCache::GetVectorField`, shared and released like images and meshes), sampled with linear filtering and repeat addressing; on axes that do not tile the shader clamps to the outer cell centres, as the CPU does.

### Meshes

- **`Mesh`** ([core/Mesh.h](engine/include/particles/core/Mesh.h)): vertices with a position, UV and normal, 32-bit indices of a triangle list with counter-clockwise front faces, the `albedo` image and `sourceFile`, the bytes of the file it was read from. Engine textures have row 0 at the top, so V = 0 is the top of the image.
- **FBX loading** ([core/Fbx.h](engine/include/particles/core/Fbx.h)): `LoadFbxMesh(file, name, decodeImage)` reads the file with ufbx, converted to +Y up and metres. All the mesh nodes of the file become one mesh in the file's space; polygons are triangulated, mirrored nodes keep their faces outward, the V coordinate is flipped to the engine's convention and equal vertices are merged. The albedo is the base colour (or diffuse) texture of the first material; it has to be embedded in the file, and the host decodes it (`ImageDecoder`, as for XML). Normals are read (ufbx generates them where the file has none) and turned to world space with the node; other materials, skinning and animation are not read; problems that still leave a mesh (a texture that is not embedded or cannot be decoded) come back as warnings.
- **`MeshComponent`** ([scene/MeshComponent.h](engine/include/particles/scene/MeshComponent.h)): a mesh and an optional texture that replaces its albedo; without either the mesh is white. `Renderer` draws every component that has a mesh at its object's world transform.
- **Drawing** (`MeshDrawer`, used by both the scene meshes and the Mesh particle type): colour = texture × instance colour, lit when the batch is (scene meshes always, mesh particles with `lit`), see [Lighting and shadows](#lighting-and-shadows). Opaque batches also draw into the sun shadow map. Each instance is a position, a uniform scale, a rotation quaternion and an RGBA8 colour; instances with the same mesh, texture and blend mode are drawn in one instanced draw call. Back faces are culled.
- **GPU copies** (`GpuAssetCache`): a mesh's vertex and index buffers and a texture are created on first use and shared by every renderer. Once a frame, the copies of meshes and images that no asset references any more are released.

### RHI (`engine/include/particles/rhi`)

- **`IDevice`** creates resources, reports capabilities (`DeviceCaps`) and the swapchain, begins and ends a frame.
- **`ICommandList`** records the work of a frame: render pass, pipeline, buffers, textures, viewport/scissor, `Draw`/`DrawIndexed` with instancing.
- **Resources are addressed by handles** (`BufferHandle`, `TextureHandle`, `ShaderHandle`, `PipelineHandle`) with a generation, so access to a destroyed resource is detected.
- **Buffers:** vertex / index / uniform, `Static` (data at creation) or `Dynamic` (updated every frame).
- **Textures:** 2D or 3D, RGBA8 (linear or sRGB), RGBA16F or RGBA32F, and depth (D24S8, D32F) as render targets; sampled textures get immutable contents at creation (2D RGBA8 optionally with a mip chain), render targets are written by render passes. The sampler (filtering, addressing) is set in the pipeline per texture slot (`TextureBinding`), like a static sampler in D3D12.
- **Render passes** draw into the swapchain with its depth buffer, or into up to four render target textures of one size with an optional depth texture (`RenderPassDesc::colorTargets`, `depthTarget`; pixel shader output N goes to target N). A pass cannot sample a texture it renders into: `ICommandList::CopyTexture` copies one texture into another of the same size and format, outside passes. Texture targets keep the RHI's top-left convention: row 0 of the viewport and scissor is the texture's first row. Float targets need `DeviceCaps::floatRenderTargets`.
- **The pipeline (PSO)** is immutable: shaders, vertex layout (per vertex or per instance), topology, rasterizer, depth-stencil, blend (presets: alpha, premultiplied, additive, multiply), target formats.
- **Alpha test** is not pipeline state but a `discard` in the shader.
- **WebGL2 limits are built into the API:** no compute, no `baseVertex`/`firstInstance`, uniform blocks and samplers are bound by name (`UniformBufferBinding`, `TextureBinding`).

### Other

- **The engine does not depend on Qt.** The editor passes it a `SurfaceDesc` saying where to draw: a CSS selector of a `<canvas>` on the web, an `HWND` on Windows.
- **The backend is chosen at build time** (`PARTICLES_RENDER_BACKEND`: `WebGL2` | `DX12`); the device is created by `rhi::CreateDevice()`.
- **On the web** the Qt UI and the engine's rendering live in different page elements (`#qt-ui` and `#viewport`, see [editor/web/index.html](editor/web/index.html)), so their WebGL states do not interfere.
- **Shaders** are GLSL ES 3.00 in the code for now; with DX12 they will move to HLSL with cross-compilation.

```
CMakeLists.txt             root project
CMakePresets.json          web-debug / web-release presets
cmake/                     platform and backend selection, common flags
engine/include/particles   public API: core/, rhi/, scene/, simulation/
engine/src/rhi             RHI implementations (webgl/)
engine/src/render          renderer on top of the RHI: frame constants, grid, meshes, GPU asset cache, particles (a dispatcher, a renderer per type, GPU particles)
engine/src/scene           scene, objects, particle system, mesh and camera components, the scene XML format
engine/src/core            engine, log, XML, Base64, FBX loading, vector fields
engine/third_party/ufbx    ufbx 0.24.0 (FBX reader), built as a separate C library
engine/src/simulation      particle data, modules, system instances, the system XML format
editor/src                 Qt application: particle system panel, parameter table, scene files, demo scene, camera, mouse input, image and model loading, automation for the MCP server
editor/assets              the startup scene (scene.xml) and the editor's built-in textures and models, embedded in the application as Qt resources
editor/web/index.html      the web build page
mcp/                       MCP server for AI models (Node.js), the engine built for Node (engine_tool.cpp), guide, examples
tools/                     bootstrap, build, local server, GitHub Pages publishing, demo model generation (Blender)
```

## Dependencies

Everything is installed locally into `.deps/` (not in git, no admin rights needed):

| Component | Version | Purpose |
|---|---|---|
| CMake, Ninja | 3.31.6, 1.11.1 | build (from pip, in `.deps/venv`) |
| Qt for WebAssembly | 6.10.3 `wasm_singlethread` | UI on the web |
| Qt desktop | 6.10.3 `msvc2022_64` | Qt host tools (moc, rcc), later the desktop editor |
| Emscripten | 4.0.7 | WebAssembly compiler (the version Qt 6.10 is built with) |

In the repository: [ufbx](https://github.com/ufbx/ufbx) 0.24.0 in `engine/third_party/ufbx` (FBX loading; MIT or public domain, see its `LICENSE`). Only to remake the demo models: Blender (made with 5.2).

Required in advance: Windows, Python 3.9+, git; for the MCP server Node.js 22.2+. For the future DX12 build: Visual Studio 2022 and the Windows SDK.

## Build and run (web)

```powershell
powershell -ExecutionPolicy Bypass -File tools/bootstrap.ps1   # once, ~2.5 GB
powershell -ExecutionPolicy Bypass -File tools/build-web.ps1   # -Preset web-debug for debugging
python tools/serve.py                                          # then open http://127.0.0.1:8080/
```

The build output goes to `build/web-release/bin/`. The page shows the Qt UI on the left and the engine viewport on the right.

IDEs can use `CMakePresets.json` directly: the presets point to the toolchain in `.deps`. To build from your own terminal, load the environment first: `. tools/env.ps1`.

When updating Qt or Emscripten, change the versions in `tools/bootstrap.ps1` and the paths in `CMakePresets.json`.

## Creating effects with an AI model (MCP)

[mcp/server.mjs](mcp/server.mjs) is a [Model Context Protocol](https://modelcontextprotocol.io) server: give a model a task ("a poisonous green cauldron with bubbles and smoke") and it builds the effect with the engine's own modules, sees it in the editor and improves it. It is plain Node.js (22.2 or later) without npm packages and uses the web build, so build first.

```powershell
node mcp/server.mjs           # MCP over stdio: for clients that start the server themselves
node mcp/server.mjs --http    # stays running: MCP at http://127.0.0.1:8090/mcp
```

Either way it also serves the editor at http://127.0.0.1:8090/ (the next free port if that one is taken; the server prints it). Open it to watch, or let the model call `open_editor`: effects appear there as they are made, the camera turns to them, and previews are taken there. Without an open editor everything but previews and SVG textures still works.

A client that starts servers (Claude Desktop, Claude Code, Cursor, VS Code, LM Studio and others) is configured like this:

```json
{ "mcpServers": { "particles": { "command": "node", "args": ["C:/Repos/Particles/mcp/server.mjs"] } } }
```

Claude Code: `claude mcp add particles -- node C:/Repos/Particles/mcp/server.mjs`. A client that connects to a URL takes `http://127.0.0.1:8090/mcp` with the server started with `--http`.

What the model can do:

| Tool | |
|---|---|
| `get_guide` | how to build an effect: the workflow, the JSON format, units, recipes, common mistakes ([mcp/guide.md](mcp/guide.md)) |
| `describe_parts` | every emitter setting, renderer and module with its description, parameters, defaults and usual ranges, taken from the engine's reflection |
| `get_example` | a demo effect as JSON ([mcp/examples](mcp/examples)) |
| `list_assets`, `add_texture` | textures and models by file name; new textures from PNG/JPEG or from an SVG the model writes (drawn by the editor) |
| `create_particle_system` | checks the JSON, runs it in the engine, saves it, shows it in the editor; answers with particle counts, extents and advice |
| `edit_particle_system` | step-by-step changes (set, add or remove a module, the renderer, an emitter; rename), all or nothing |
| `preview_particle_system` | plays the effect from the start and returns pictures at chosen times with simple measurements |
| `list_particle_systems`, `get_particle_system`, `delete_particle_system`, `open_editor` | |

An effect is JSON in the engine's terms, only what differs from the defaults:

```json
{ "name": "Sparks", "emitters": [ { "name": "Sparks", "maxParticles": 500,
    "renderer": { "type": "Sprite", "blendMode": "Additive", "intensity": 4 },
    "modules": [ { "type": "SpawnRate", "rate": 100 },
                 { "type": "ConeShape", "angle": 25, "speed": [2, 4] },
                 { "type": "InitSize", "size": [0.02, 0.04] },
                 { "type": "Gravity" },
                 { "type": "ColorOverLife", "gradient": [[0, "#ffe0a0"], [1, "#ff300000"]] } ] } ] }
```

How it works:

- **The engine checks the effects.** `particles_tool` ([mcp/engine_tool.cpp](mcp/engine_tool.cpp)) is the engine built for Node (built with the web build). It lists the modules and renderers with their parameters (`Reflect` and the descriptions in the type registries) and loads an effect with the editor's XML loader, then simulates it for a few seconds: peak particle count, when the emitter runs out of room, where the particles go. So a new module or parameter is available to models without changes to the server. The server translates the JSON to the XML format and back ([mcp/lib/effect.mjs](mcp/lib/effect.mjs)) and reports every mistake at once, with suggestions ("did you mean SpawnRate?"), plus what the engine does not mind but the picture shows: no fade at the end of life, a flipbook without its frame size, a full emitter, modules in an order that does not work.
- **The editor shows them.** The page the server serves gets [mcp/web/bridge.js](mcp/web/bridge.js), which talks to the server (server-sent events one way, POST requests the other) and calls the editor's automation functions ([EditorAutomation](editor/src/EditorAutomation.h): list, load, save, remove, frame, restart, step). New effects stand on a stage of their own, in front of the demo, 9 m apart. A preview restarts the effect and steps it at 1/30 s with `Engine::Step`, without waiting for the browser's frames, so the pictures show the same moments every time, also in a hidden tab. The published page has no bridge and is not affected.
- **Files.** Effects are saved in `effects/` as XML files that the editor's Import opens (textures embedded), so an effect can be taken to the live demo; textures added over MCP go to `effects/textures/`, deleted effects to `effects/deleted/`. To keep an effect in the startup scene, place it in the editor, copy its textures from `effects/textures/` to `editor/assets/textures/` and save the scene (see [Scene file format](#scene-file-format-xml)). A change the user makes in the editor is kept: the server reads the effect from the editor before editing it.
- **Security.** The server listens on 127.0.0.1 only and refuses requests with a foreign `Host` or `Origin`, so a web page cannot reach it through the browser.

Tests that need no browser: `node --test mcp/test.mjs`.

## Publishing to GitHub Pages

The web build is a set of static files and needs no special server: it is single-threaded, so it does not need the cross-origin isolation headers (COOP/COEP) that `SharedArrayBuffer` requires. It only has to be served over HTTP(S): opened from disk (`file://`), the browser does not load the `.wasm`.

```powershell
powershell -ExecutionPolicy Bypass -File tools/publish-pages.ps1   # -NoBuild to publish the current build as is
```

The script builds `web-release` and replaces the `gh-pages` branch of `origin` with one commit holding `index.html`, `particles_editor.js`, `particles_editor.wasm`, `qtloader.js` and `.nojekyll`. The branch keeps no history, so old `.wasm` files do not pile up in the repository. Commit your changes first: the deploy commit names the source commit it was built from.

The repository's Pages source is the `gh-pages` branch, folder `/` (Settings → Pages); the site updates a minute or two after a publish. A multithreaded Qt build would need COOP/COEP headers, which GitHub Pages cannot set.
