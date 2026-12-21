# Making particle effects for the Particles engine

## Workflow

1. `describe_parts` with the modules you plan to use (or all of them), `list_assets` for textures, `get_example` for a finished effect close to what you want.
2. `open_editor`, then `create_particle_system`.
3. `preview_particle_system` and look: is the shape right, does it read against the dark scene, is it burnt out to white, does it start and end softly?
4. `edit_particle_system`, preview again. Two or three rounds make the difference between a sketch and an effect.

## The format

An effect has a name and emitters. An emitter has settings, one renderer and a list of modules:

```json
{ "name": "Torch", "emitters": [
  { "name": "Flames", "maxParticles": 60,
    "renderer": { "type": "Sprite", "blendMode": "Additive", "intensity": 1.6, "texture": "flame_8x8.png", "frameWidth": 192, "frameHeight": 192, "framesPerSecond": 40 },
    "modules": [
      { "type": "SpawnRate", "rate": 22 },
      { "type": "ConeShape", "angle": 6, "radius": 0.06, "speed": [0.3, 0.6] },
      { "type": "InitLifetime", "lifetime": [0.6, 1.0] },
      { "type": "InitSize", "size": [0.35, 0.5] },
      { "type": "ColorOverLife", "gradient": [[0, [1, 1, 1, 0]], [0.2, "#ffffff"], [1, "#ff602000"]] },
      { "type": "Light", "color": "#ff9a50", "intensity": 3, "radiusScale": 6, "maxLights": 2 }
    ] },
  { "name": "Embers", "maxParticles": 40,
    "renderer": { "type": "Sprite", "blendMode": "Additive", "intensity": 5 },
    "modules": [
      { "type": "SpawnRate", "rate": 10 },
      { "type": "ConeShape", "angle": 20, "radius": 0.08, "speed": [0.6, 1.4] },
      { "type": "InitLifetime", "lifetime": [0.8, 1.6] },
      { "type": "InitSize", "size": [0.012, 0.025] },
      { "type": "InitColor", "colorA": "#ffb050", "colorB": "#ff6020" },
      { "type": "VectorField", "field": { "generator": "CurlNoise" }, "intensity": 2, "scale": 1.5, "tileX": true, "tileY": true, "tileZ": true },
      { "type": "SizeOverLife", "curve": [[0, 1], [1, 0]] }
    ] } ] }
```

- Only what differs from the defaults has to be given.
- Ranges are `[min, max]` or one number. Curves are `[[time, value], ...]`, gradients `[[time, color], ...]`, with time from 0 (birth) to 1 (death) of a particle.
- Colors are `[r, g, b, a]` from 0 to 1 or `"#rrggbb"` / `"#rrggbbaa"`.
- Modules run stage by stage (Spawn, Initialize, Update) and in the order given within a stage.

## The scene

- Units are metres and seconds, +Y is up. The system stands on the floor, y = 0; particles do not collide with it. For an effect in the air give the emitters an `offset` such as `[0, 1.2, 0]`.
- Shapes shoot along the emitter's +Y: `"rotation": [0, 0, 90]` turns that to -X, `[180, 0, 0]` points it down.
- The scene is dark, rendered in HDR with bloom: `intensity` above 1 glows. 1 to 2 for textured fire, 2 to 6 for small sparks and magic. Many additive sprites on top of each other add up: lower intensity or alpha when the middle turns white.
- Sizes to compare with: spark 0.01 to 0.05, flame tongue 0.3 to 0.8, smoke puff 0.5 to 1.5, explosion 1.5 to 3.

## Recipes

- **Fire:** `flame_8x8.png`, Additive, small cone, rate 10 to 30, lifetime around 1 s, fade in and out; plus embers (small dots, curl noise), a little lit smoke above, a Light with maxLights 2 to 4, and a faint Distortion emitter with `heat_haze.png` for the hot air (see the example Fire).
- **Smoke, dust, steam:** `smoke_5x5.png`, AlphaBlend, `"lit": true`, playback OverLifetime, few big slow puffs, random InitRotation, slow RotationOverLife, SizeOverLife growing 0.5 to 1.5, alpha at most 0.5 and 0 at both ends.
- **Sparks:** Additive, alignment Velocity, ConeShape or SphereShape with speed 2 to 6, Gravity, a little Drag, SizeOverVelocity last, color from yellow-white to red.
- **Explosion, impact:** everything in SpawnBurst at time 0 (with an `interval` to repeat it): one or a few big flipbook sprites (`explosion_8x6.png` or `fireball_5x4.png`, OverLifetime), a flash (one big soft dot, lifetime 0.1 to 0.2, a Light), 30 to 80 streaking sparks with Drag and Gravity, a Distortion shock ring that grows fast, smoke that stays.
- **Magic, portal, aura:** OrbitLocation with Ribbon trails (rate 60, lifetime 0.5 to 1.5, World space), motes drawn up by a Vortex field or CurlNoise, saturated colors with intensity 2 to 5, a Light in the same color.
- **Rain, snow:** ConeShape with angle 0 and radius 3, turned down with `"rotation": [180, 0, 0]` at an offset of 4 to 5 up. Rain: speed 8, thin, SizeOverVelocity. Snow: speed 0.5 to 1, CurlNoise with intensity 0.5, slow rotation. Choose the lifetime so that particles end at the floor: height / speed.
- **Trail:** a Ribbon with SpawnRate 60 and OrbitLocation; particle size is the width; SizeOverLife to 0.1 and alpha to 0 thin it out.
- **Swarms of tens of thousands:** `"simulationTarget": "GPU"`, small sprites, VectorField. Not sorted, so use Additive.

## Common mistakes

- `maxParticles` smaller than rate x lifetime: emission stutters.
- No fade at the end of life: particles blink out. End with alpha 0 or size 0.
- A flipbook texture without `frameWidth` and `frameHeight`: the whole sheet is drawn on each sprite.
- AlphaBlend for fire, or Additive for smoke: fire looks like paper, smoke like fog lamps.
- One emitter for everything. Layers with different sizes and speeds look rich: a core, details, an afterglow.
- Uniform values. Give lifetimes, sizes and speeds a range of at least 1 : 1.5.
- Everything looks like dots: that is the default sprite. For stars, leaves, snowflakes, petals, runes write an SVG and `add_texture`.
