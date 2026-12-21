// What the tools tell a model, as text: short, one thing per line.

export const round = (value) => Math.round(value * 100) / 100;

const describeBounds = ({ min, max }) =>
  ['x', 'y', 'z'].map((axis, i) => `${axis} ${round(min[i])}..${round(max[i])}`).join(', ');

// An effect as JSON with one line per renderer and module.
export function formatEffect(effect) {
  const line = (value) => JSON.stringify(value);
  const emitters = effect.emitters.map(({ renderer, modules, ...settings }) => {
    const list = modules.map((module) => `        ${line(module)}`).join(',\n');
    return `    { ${line(settings).slice(1, -1)},\n      "renderer": ${line(renderer)},\n      "modules": [\n${list}\n      ] }`;
  });
  return `{ "name": ${line(effect.name)},\n  "emitters": [\n${emitters.join(',\n')}\n  ] }`;
}

const TYPE_NAMES = {
  float: 'number',
  uint: 'whole number',
  bool: 'true/false',
  text: 'string',
  range: '[min, max]',
  vector: '[x, y, z]',
  color: 'color',
  curve: '[[time, value], ...]',
  gradient: '[[time, color], ...]',
  texture: 'texture file name',
  mesh: 'model file name',
};

function describeParameter(parameter) {
  const quoted = (names) => names.map((name) => `"${name}"`).join(' | ');
  let type = TYPE_NAMES[parameter.type];
  if (parameter.type === 'choice') type = quoted(parameter.options);
  if (parameter.type === 'vectorField') {
    const { generators, resolution, frequency, seed } = parameter;
    type = `{ "generator": ${quoted(generators)}, "resolution": ${resolution}, "frequency": ${frequency}, "seed": ${seed} }`;
  }
  const limits = parameter.min !== undefined ? `, usually ${parameter.min}..${parameter.max}` : '';
  return `  ${parameter.id}: ${type} = ${JSON.stringify(parameter.default)}${limits} (${parameter.label})`;
}

// The emitter settings, renderers and modules called `names`, or all of them.
export function describeParts(engine, names) {
  const parts = [
    {
      id: 'Emitter',
      heading: 'Emitter settings',
      description: 'besides these an emitter has a "renderer" and "modules".',
      parameters: engine.emitterParameters,
    },
    ...[...engine.renderers.values()].map((part) => ({ ...part, heading: `Renderer ${part.id}` })),
    ...[...engine.modules.values()].map((part) => ({ ...part, heading: `Module ${part.id} (${part.stage})` })),
  ];
  const missing = (names ?? []).filter((name) => !parts.some((part) => part.id === name));
  if (missing.length > 0) {
    throw new Error(`there is no ${missing.join(', ')}. There are: ${parts.map((part) => part.id).join(', ')}`);
  }
  return parts
    .filter((part) => !names?.length || names.includes(part.id))
    .map((part) => [`${part.heading}: ${part.description}`, ...part.parameters.map(describeParameter)].join('\n'))
    .join('\n\n');
}

export function describeAssets(assets) {
  const about = (asset) => (asset.note ? ` - ${asset.note}` : '');
  const textures = [...assets.textures.values()].map((texture) => {
    const { name, width, height, frames } = texture;
    const flipbook = frames
      ? `, flipbook: frameWidth ${frames.width}, frameHeight ${frames.height}, ${frames.count} frames`
      : '';
    return `- ${name}: ${width} x ${height}${flipbook}${about(texture)}`;
  });
  const meshes = [...assets.meshes.values()].map((mesh) => `- ${mesh.name}${about(mesh)}`);
  return [
    'Textures (without one a sprite is a soft round dot):',
    ...textures,
    '',
    'Models for the Mesh renderer (without one it draws cubes):',
    ...meshes,
    '',
    'add_texture makes new textures, also from an SVG you write.',
  ].join('\n');
}

// What an examined effect (Effects.examine) did in the simulation, and what to look at.
export function describeSimulation({ effect, emitters, seconds, notes }) {
  const lines = [`In ${round(seconds)} s of simulation (positions relative to the system, +Y up):`];
  for (const { name, peak, peakTime, lastAlive, bounds } of emitters) {
    const end = peak > 0 && lastAlive < seconds - 0.1 ? `, the last one gone at ${round(lastAlive)} s` : '';
    const space = bounds ? `; they fill ${describeBounds(bounds)}` : '';
    lines.push(`- ${name}: at most ${peak} particles at once (at ${round(peakTime)} s)${end}${space}`);
  }
  if (notes.length > 0) lines.push('Look at these:', ...notes.map((note) => `- ${note}`));
  if (effect.emitters.length === 1) {
    lines.push('Tip: rich effects combine several emitters (core, sparks, smoke, light).');
  }
  return lines.join('\n');
}

export function describeFrames(frames) {
  // The light an effect throws on the floor changes the picture too.
  const list = frames.map(
    ({ time, coveredPercent, averageColor, whitePercent }) =>
      `- ${time} s: covers ${coveredPercent}% of the picture, average color rgb(${averageColor.join(', ')}), ${whitePercent}% of it burnt out to white`,
  );
  return `${list.join('\n')}\n(Light on the floor counts as covered.)`;
}
