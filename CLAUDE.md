# CLAUDE.md

A next-gen particle editor for a portfolio: a C++20 engine (no Qt) plus a Qt 6 Widgets editor, built to
WebAssembly and shown on GitHub Pages (https://divgorbunov.github.io/Particles/). The only working RHI
backend is WebGL2; DX12 is planned and not started. README.md is the full design document. This file is
the map: read it first, and open README sections or code only for the area you are changing.

## Build, run, publish (Windows, PowerShell)

- Toolchain lives in `.deps/` (emsdk, Qt for WASM, CMake/Ninja venv): `tools/bootstrap.ps1` installs it,
  `. tools/env.ps1` puts it on PATH. CMake presets: `web-debug`, `web-release`.
- Build: `powershell -ExecutionPolicy Bypass -File tools/build-web.ps1` (web-release, ~1–2 min, output
  `build/web-release/bin`). Run it with the PowerShell tool. Filter its output with
  `| Select-String -Pattern "error|warning: |Built:|FAILED"`. Warnings are errors in practice: fix them.
- Serve: `python tools/serve.py --preset web-release --port 8080`, then http://localhost:8080 (COOP/COEP
  headers, no-store). Usually already running as a background task: don't start a second one.
- Publish Pages **only when the user asks**: `tools/publish-pages.ps1` (`-NoBuild` to reuse the build).
  It force-replaces `gh-pages` with one commit. Pages caches files for 10 min (`max-age=600`), so a browser
  that had the old site may pair the old `.js` with the new `.wasm` and fail with `LinkError`: it's a cache
  problem, not a bug. The user does **not** want cache-busting.
- No unit tests for the engine; the MCP server has `node --test mcp/test.mjs`. Verify by building, loading the page and reading the console
  (`[particles][error]` lines; shader compile errors print the GLSL line).

## Repository map

```
engine/include/particles/   public API
  core/        Engine, Math/Matrix (Float3, Quat, Float4x4), Random (PCG32), Curve (FloatCurve,
               ColorGradient, FloatRange), Image, Mesh, Transform, Fbx, VectorField, Xml, Log, Base64
  rhi/         Types.h (Format, enums, IsDepthFormat), Descs.h (BufferDesc, TextureDesc,
               PipelineDesc, RenderPassDesc), Device.h (IDevice, DeviceCaps), CommandList.h, Handle.h
  scene/       Scene (+ `lighting`), SceneObject (transform + hierarchy), CameraComponent
               (+ PostProcessSettings, Tonemapper, OIT switch), Lighting.h (LightingSettings: sun,
               ambient, shadows, fog), TranslateGizmo.h (move gizmo state + ray picking, `Scene::gizmo`),
               ParticleSystemComponent, MeshComponent, SceneXml.h (scene files: objects with particle
               systems, meshes, children; asset files once each at the end, or `library="path"` refs)
  simulation/  ParticleSystemAsset/EmitterAsset, EmitterModule (base classes per stage),
               Modules.h (all module classes + GetModuleTypes registry), Renderers.h (RendererDesc
               types + BlendMode), Parameters.h (ParameterVisitor reflection), ParticleData (SoA),
               ParticleSystemInstance, GpuSimulation.h (GpuSimulationDesc), ParticleSystemXml
               (+ XmlFileTable and Write/ReadParticleSystemElement for documents with many assets)
engine/src/
  core/        Engine.cpp (Init/Tick/Shutdown; Step(dt) = one fixed step, Tick calls it), Fbx.cpp (ufbx), Xml.cpp, VectorField.cpp
  simulation/  Modules.cpp (module logic + Reflect + registry), Renderers.cpp (type registry,
               Reflect), ParticleSystemInstance.cpp (CPU sim, spawn, GPU slot bookkeeping),
               ParticleSystemXml.cpp (load/save), ParticleSystemAsset.cpp (ChangeRendererType)
  render/      Renderer.cpp      frame orchestration (passes listed below)
               PostProcess.*     scene targets, distortion apply, bloom chain, tonemap composite
               SceneTargets.h    scene color/depth/distortion formats
               FrameConstants.h  per-frame UBO + shared GLSL (PARTICLES_GLSL_FRAME_CONSTANTS / _COLOR)
               Lighting.h        LightingConstants UBO (slot 2), texture slots 8-10, shadow formats,
                                 kLightingGlsl (SunShadow, ParticleTransmittance, PointLight,
                                 SurfaceLight, VolumeLight, ApplyFog)
               BlendModes.h      BlendMode → blend state, PixelShaderVariant (Opaque, Translucent,
                                 Distortion, Oit, ShadowDensity) + LIT define, OIT/density blend
                                 states, MakePixelShaderSource, MakePipelineTextures/UniformBuffers
                                 (add scene depth, lighting block and lighting textures)
               SpriteCommon.h    shared sprite GLSL (billboarding, DistortionFrame, PS body),
                                 flipbook timing (GetFrameSample; GLSL twin SampleFrames in
                                 GpuParticleRenderer), frame blending (SampleSprite in the PS),
                                 default dot / distortion-ring textures
               ParticleRenderer.*      dispatches emitters to type renderers; opaque /
                                       translucent / OIT / distortion / shadow-depth /
                                       shadow-density draw lists; collects CPU particle lights
               ParticleTypeRenderer.h  interface: BeginFrame, Submit, Upload, SupportsPass,
                                       DrawBatch(..., ParticlePass)
               SpriteRenderer.*  RibbonRenderer.*  MeshParticleRenderer.* (+ MeshDrawer.*)
               GpuParticleRenderer.*   GPU sim (state in float textures, render-pass "compute"),
                                       GPU particle lights (32x2 RGBA32F texture) and drawing of
                                       GPU emitters (always sprites)
               GpuAssetCache.*   GPU copies of Image (sRGB or Linear), Mesh, VectorField
               GridRenderer.cpp  reference grid
               GizmoRenderer.*   move gizmo, own pass into the swapchain after post (clears depth)
  rhi/webgl/   WebGLDevice (resources, framebuffer cache, caps), WebGLCommandList, WebGLResources.h
               (format tables), HandlePool.h
editor/src/    main.cpp, EngineHost (rAF/QTimer tick), MainWindow, ParticleSystemEditor (tree +
               buttons, Camera node), ParameterTable (one editor widget per visitor type),
               SceneFile (scene files with editor/assets as the library; CreateStartupScene loads
               ":/scene.xml", else the code demo), DemoScene.cpp (CreateStage = ground; CreateDemoScene =
               the 12 systems built in code, shown with ?demo; CreateDemoShots finds shots by object
               name), ViewportCameraController/ViewportInput
               (orbit camera, DOM mouse + touch events: 1 finger orbit/gizmo, 2 fingers pinch
               zoom + pan; left press on a gizmo handle goes to ViewportGizmo),
               CinematicCamera (flight over a list of shots, `CreateDemoShots` in DemoScene.cpp; drives
               the camera controller each EngineHost::FrameStarting, user input ends it),
               ViewportGizmo (drag along axis/plane; target = selected system or emitter, set by
               ParticleSystemEditor::UpdateGizmoTarget), ImageLoader/MeshLoader, EditableParticleSystem.h
               EditorAutomation (embind functions editor* on the page's module, used by
               mcp/web/bridge.js: list/load/save/remove/frame/restart/step/report, saveScene/openScene;
               stage at z=26)
editor/web/index.html  page: #qt-ui (Qt) and #viewport (engine canvas) are separate elements;
                       #viewport has touch-action: none; under 900px wide the layout stacks;
                       #toggle-ui hides the panel (class ui-hidden on #app)
mcp/           MCP server for AI models, plain Node (no npm): server.mjs (stdio, or --http; serves the
               editor at :8090 with web/bridge.js injected), lib/ (protocol, tools, effect.mjs JSON<->XML
               + checks, effects.mjs storage in effects/ + lint, editor-link.mjs HTTP/SSE, assets, edits,
               text), engine_tool.cpp (engine built for Node, target particles_tool: describeEngine,
               checkParticleSystem = load + simulate), guide.md (what models read), examples/*.json
               (demo effects, regenerate via get_particle_system), test.mjs
editor/assets/  scene.xml (the startup scene, saved by the editor), textures/ (demo sheets, heat_haze.png,
                the MCP effects' solstice_*, violet_*, star_glint.png), models/*.fbx (made by
                tools/make-demo-models.py in Blender). All globbed into Qt resources at configure time.
```

## How a frame is drawn (Renderer::RenderFrame)

1. GPU particle simulation passes (into their own state textures), then the GPU light pass.
   CPU particle lights are collected (32 strongest kept).
2. `ComputeLighting` fits the sun shadow camera (a second FrameConstants buffer, so the normal
   sprite/mesh vertex shaders render from the sun) and fills LightingConstants. **Shadow depth**
   pass (depth-only D32F 2048²: opaque meshes + mesh particles), **shadow density** pass (RGBA16F
   512²: lit alpha-blended sprites add density moments).
3. Lighting UBO (slot 2) and textures (8 shadow depth, 9 density, 10 GPU lights; a black 1x1 when
   missing) are bound for the rest of the frame.
4. **Opaque** pass into HDR scene color (RGBA16F, RGBA8 fallback) + D24S8 depth: scene meshes (lit),
   opaque particles. Clear color is converted to linear on the CPU (it is also the fog color).
5. `CopyTexture` depth → depthCopy, bound at `kSceneDepthSlot` (7) for the rest of the frame.
6. **Translucent** pass: grid (after the copy, so particles don't soft-fade against it), translucent
   particles (soft fade reads depthCopy). With OIT on, alpha-blended sprites are not here.
7. **OIT** pass (weighted blended, two RGBA16F targets) + resolve over scene color
   (`PostProcess::ResolveOit`).
8. **Distortion** pass (only if any emitter uses it): signed UV offsets, additive, into RGBA16F.
9. **PostProcess::Execute** → swapchain: distortion apply → bloom (prefilter + down/up chain) →
   composite (exposure, tonemapper AgX default / ACES / Neutral / None, vignette, sRGB, dither).
   Settings: `CameraComponent::postProcess`.
10. **Gizmo** (`Scene::gizmo.visible`): GizmoRenderer into the swapchain, sRGB colors, own depth.

Color pipeline: textures sampled as `RGBA8UnormSrgb`; vertex colors → linear with `pow(c, 2.2)`
(`SrgbToLinear`) × renderer `intensity`. Data textures (vector fields, distortion maps) use
`ImageColorSpace::Linear`.

## Recipes

- **New module:** class in `Modules.h` deriving `SpawnModule` / `InitializeModule` / `UpdateModule`;
  implement in `Modules.cpp` with `Reflect` (stable `id`s!) and add it to the `GetModuleTypes()` table.
  Give it a description in the `Describe<T>` table (models read it over MCP). Editor, XML and MCP pick
  it up automatically. For GPU emitters an Update module must implement
  `AppendToGpuSimulation` (and GpuParticleRenderer's update shader must support the op), otherwise it is
  skipped with a log line.
- **Lit renderers:** `RendererDesc::lit` (sprites and meshes reflect it). A type renderer keeps
  shaders/pipelines per `[variant or blend][lit]`, builds the PS with `MakePixelShaderSource(body,
  variant, lit)` and pipelines with `MakePipelineTextures/UniformBuffers(..., lit)`; the PS body
  calls `SurfaceLight` / `VolumeLight` + `ApplyFog` under `#ifdef LIT` and needs world position and
  normal varyings. New pass support: `SupportsPass` + a branch in `DrawBatch`.
- **Particle lights:** `LightModule` (Update, does nothing on the CPU; `ParticleRenderer::CollectLights`
  reads it; on GPU it sets `GpuSimulationDesc::light`).
- **New renderer parameter:** field on the `RendererDesc` subclass in `Renderers.h`, add to its `Reflect`
  in `Renderers.cpp`; copy shared fields in `ChangeRendererType`. Then feed it to the type renderer
  (instance/vertex data or a uniform) — CPU and GPU paths are separate (`SpriteRenderer` vs
  `GpuParticleRenderer`).
- **New renderer type:** `RendererDesc` subclass with `kTypeId`/`kTypeName`/`Reflect`, register in
  `Renderers.cpp`, write a `ParticleTypeRenderer`, create it in `ParticleRenderer`'s constructor.
- **New blend mode:** `BlendMode` enum + names in Renderers, `kBlendModes` / `GetPixelShaderVariant` in
  `BlendModes.h`, a pipeline per mode in every type renderer (or skip and return `kNoBatch`), and the
  pass routing in `ParticleRenderer`.
- **New parameter kind:** a `ParameterVisitor` method, its widget in `ParameterTable.cpp`, its XML
  read/write in `ParticleSystemXml.cpp`.
- **New post effect / setting:** `PostProcessSettings` (+ `Reflect`) in CameraComponent, constants and
  shader in `PostProcess.cpp`. The Camera node in the editor shows `Reflect` output automatically.
- **Startup scene:** the editor starts with `editor/assets/scene.xml` (16 systems, their positions are
  there). To change it: arrange the systems in the editor, `Save scene...` (or `editorSaveScene()` on the
  page), replace the file, build. Put new textures into `editor/assets/textures/` first, so the scene
  refers to them (a library file is found by its bytes) instead of embedding them.
- **Demo content:** the 12 systems built in code are in `editor/src/DemoScene.cpp` (`Create*Asset`,
  `place(...)`: front row z=0, fire/explosion row z=±4, crystals row z=-8), seen with `?demo`. A change
  there reaches the startup scene only when that is saved again (or edited by hand: it is text).
  `CreateDemoShots` has the cinematic camera's shot of each system by name (the MCP effects too): add
  or adjust one when a system is added or moved.

## Gotchas (learned the hard way)

- GLSL ES 3.00. A uniform block shared by VS and PS must have the same precision in both: pixel shaders
  start with `precision highp` for the shared blocks, then switch to `mediump` for the body
  (`MakePixelShaderSource`). Sampler and block member names must not collide.
- Depth textures must be sampled with Nearest filtering (`texelFetch`). A pass cannot sample a texture it
  renders into: copy it first (`CopyTexture`, outside passes, same size and format).
- `glBlitFramebuffer` obeys scissor and write masks: CopyTexture disables scissor and opens masks, and
  marks pipeline state dirty.
- Designated initializers: give new struct members default initializers, or
  `-Wmissing-designated-field-initializers` fires at every `{ .x = ... }` site.
- Handles have `explicit operator bool`: use `static_cast<bool>(handle)`.
- Distortion is sprite-only (CPU and GPU); ribbons/meshes skip it (`SupportsDistortion()`).
- Shadow-map texture slots 8-10 need `rhi::kMaxTextures` = 16. A pipeline that reads lighting must
  list the lighting block and textures (`MakePipeline*` with lit/variant), or the bind is missing.
- Shadow density moments are half floats: their depth is remapped around the particles
  (`LightingConstants::particleDepth`, and `FrameConstants::depthParams` of the sun's constants). Raw
  shadow-map depth there makes smoke shadows flicker.
- Coordinates: +Y up, right-handed, clip depth [-1,1] on WebGL (`DeviceCaps::clipSpaceDepthZeroToOne`).
  Texture row 0 is the top.

## Testing in the built-in browser pane

- The pane renders WebGL in software: FPS there (1–3) means nothing; judge performance only in real Chrome.
- When the pane/window is hidden, `requestAnimationFrame` throttles to ~1 Hz and the sim barely advances.
- The Qt UI is a canvas: `find`/`read_page` can't see its widgets. Screenshots work; with an emulated
  viewport, clicks land at ~1.28× screenshot coordinates.
- Full-resolution captures: copy `#viewport` into a 2D canvas inside a rAF callback and `toBlob` it
  (the WebGL canvas has no preserveDrawingBuffer). To post images to a local helper the page must be
  http (localhost), not the https Pages site.

## Working agreements

- Code style: `.clang-format` (Allman, 4 spaces, 120 cols), comments explain *why*, English everywhere in
  the repo. Keep README.md in sync when behaviour or architecture changes.
- Commit or push only when asked; never rewrite pushed history without asking. Commits use the GitHub
  noreply address already in git config, and end with the Co-Authored-By line for Claude.
- Don't touch other repositories or Pages sites of the user.
