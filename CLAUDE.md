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
- No unit tests. Verify by building, loading the page and reading the console
  (`[particles][error]` lines; shader compile errors print the GLSL line).

## Repository map

```
engine/include/particles/   public API
  core/        Engine, Math/Matrix (Float3, Quat, Float4x4), Random (PCG32), Curve (FloatCurve,
               ColorGradient, FloatRange), Image, Mesh, Transform, Fbx, VectorField, Xml, Log, Base64
  rhi/         Types.h (Format, enums, IsDepthFormat), Descs.h (BufferDesc, TextureDesc,
               PipelineDesc, RenderPassDesc), Device.h (IDevice, DeviceCaps), CommandList.h, Handle.h
  scene/       Scene, SceneObject (transform + hierarchy), CameraComponent (+ PostProcessSettings,
               Tonemapper), ParticleSystemComponent, MeshComponent
  simulation/  ParticleSystemAsset/EmitterAsset, EmitterModule (base classes per stage),
               Modules.h (all module classes + GetModuleTypes registry), Renderers.h (RendererDesc
               types + BlendMode), Parameters.h (ParameterVisitor reflection), ParticleData (SoA),
               ParticleSystemInstance, GpuSimulation.h (GpuSimulationDesc), ParticleSystemXml
engine/src/
  core/        Engine.cpp (Init/Tick/Shutdown), Fbx.cpp (ufbx), Xml.cpp, VectorField.cpp
  simulation/  Modules.cpp (module logic + Reflect + registry), Renderers.cpp (type registry,
               Reflect), ParticleSystemInstance.cpp (CPU sim, spawn, GPU slot bookkeeping),
               ParticleSystemXml.cpp (load/save), ParticleSystemAsset.cpp (ChangeRendererType)
  render/      Renderer.cpp      frame orchestration (passes listed below)
               PostProcess.*     scene targets, distortion apply, bloom chain, tonemap composite
               SceneTargets.h    scene color/depth/distortion formats
               FrameConstants.h  per-frame UBO + shared GLSL (PARTICLES_GLSL_FRAME_CONSTANTS / _COLOR)
               BlendModes.h      BlendMode → blend state, pixel-shader variants, soft-fade GLSL,
                                 MakePixelShaderSource, MakePipelineTextures (adds scene depth)
               SpriteCommon.h    shared sprite GLSL (billboarding, DistortionFrame, PS body),
                                 default dot / distortion-ring textures
               ParticleRenderer.*      dispatches emitters to type renderers; opaque /
                                       translucent / distortion draw lists
               ParticleTypeRenderer.h  interface: BeginFrame, Submit, Upload, DrawBatch
               SpriteRenderer.*  RibbonRenderer.*  MeshParticleRenderer.* (+ MeshDrawer.*)
               GpuParticleRenderer.*   GPU sim (state in float textures, render-pass "compute")
                                       and drawing of GPU emitters (always sprites)
               GpuAssetCache.*   GPU copies of Image (sRGB or Linear), Mesh, VectorField
               GridRenderer.cpp  reference grid
  rhi/webgl/   WebGLDevice (resources, framebuffer cache, caps), WebGLCommandList, WebGLResources.h
               (format tables), HandlePool.h
editor/src/    main.cpp, EngineHost (rAF/QTimer tick), MainWindow, ParticleSystemEditor (tree +
               buttons, Camera node), ParameterTable (one editor widget per visitor type),
               DemoScene.cpp (all demo assets and placement), ViewportCameraController/ViewportInput
               (orbit camera, DOM events), ImageLoader/MeshLoader, EditableParticleSystem.h
editor/web/index.html  page: #qt-ui (Qt) and #viewport (engine canvas) are separate elements
editor/assets/  textures/*.png, models/*.fbx (made by tools/make-demo-models.py in Blender)
```

## How a frame is drawn (Renderer::RenderFrame)

1. GPU particle simulation passes (into their own state textures).
2. **Opaque** pass into HDR scene color (RGBA16F, RGBA8 fallback) + D24S8 depth: scene meshes,
   opaque particles. Clear color is converted to linear on the CPU.
3. `CopyTexture` depth → depthCopy, bound at `kSceneDepthSlot` (7) for the rest of the frame.
4. **Translucent** pass: grid (after the copy, so particles don't soft-fade against it), translucent
   particles (soft fade reads depthCopy).
5. **Distortion** pass (only if any emitter uses it): signed UV offsets, additive, into RGBA16F.
6. **PostProcess::Execute** → swapchain: distortion apply → bloom (prefilter + down/up chain) →
   composite (exposure, tonemapper AgX default / ACES / Neutral / None, vignette, sRGB, dither).
   Settings: `CameraComponent::postProcess`.

Color pipeline: textures sampled as `RGBA8UnormSrgb`; vertex colors → linear with `pow(c, 2.2)`
(`SrgbToLinear`) × renderer `intensity`. Data textures (vector fields, distortion maps) use
`ImageColorSpace::Linear`.

## Recipes

- **New module:** class in `Modules.h` deriving `SpawnModule` / `InitializeModule` / `UpdateModule`;
  implement in `Modules.cpp` with `Reflect` (stable `id`s!) and add it to the `GetModuleTypes()` table.
  Editor and XML pick it up automatically. For GPU emitters an Update module must implement
  `AppendToGpuSimulation` (and GpuParticleRenderer's update shader must support the op), otherwise it is
  skipped with a log line.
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
- **Demo content:** everything is in `editor/src/DemoScene.cpp` (`Create*Asset` functions, `place(...)`
  list at the bottom with positions: front row z=0, fire/explosion row z=±4, crystals row z=-8).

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
