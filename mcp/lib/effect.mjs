// The JSON form of an effect that the MCP tools speak, and its translation to and from the
// engine's XML. Names, types and defaults all come from the engine (engine.mjs), so a new module
// or parameter needs nothing here.
//
//   { "name": "Sparks", "emitters": [ { "name": "Sparks", "maxParticles": 500,
//       "renderer": { "type": "Sprite", "blendMode": "Additive", "texture": "flame_8x8.png" },
//       "modules": [ { "type": "SpawnRate", "rate": 100 },
//                    { "type": "InitSize", "size": [0.02, 0.04] },
//                    { "type": "SizeOverLife", "curve": [[0, 1], [1, 0]] },
//                    { "type": "ColorOverLife", "gradient": [[0, "#ffffff"], [1, "#ff400000"]] } ] } ] }

import { encodePng } from './assets.mjs';

// ---------------------------------------------------------------------------------------------
// Checking: every problem is collected, with a hint for the model that has to correct it.
// ---------------------------------------------------------------------------------------------

export class EffectError extends Error {
  constructor(problems) {
    super(problems.join('\n'));
    this.problems = problems;
  }
}

const isNumber = (value) => typeof value === 'number' && Number.isFinite(value);
const isObject = (value) => typeof value === 'object' && value !== null && !Array.isArray(value);
const show = (value) => {
  const text = JSON.stringify(value) ?? String(value);
  return text.length > 80 ? `${text.slice(0, 77)}...` : text;
};

function distance(a, b) {
  let row = Array.from({ length: b.length + 1 }, (_, i) => i);
  for (let i = 1; i <= a.length; ++i) {
    const next = [i];
    for (let j = 1; j <= b.length; ++j) {
      next[j] = Math.min(next[j - 1] + 1, row[j] + 1, row[j - 1] + (a[i - 1] === b[j - 1] ? 0 : 1));
    }
    row = next;
  }
  return row[b.length];
}

// "; did you mean X?" or the list of what there is.
function suggest(word, options) {
  const lower = String(word).toLowerCase();
  const ranked = options
    .map((option) => {
      const other = option.toLowerCase();
      const contained = lower.length > 2 && (other.includes(lower) || lower.includes(other));
      return { option, score: contained ? 1 : distance(lower, other) };
    })
    .sort((a, b) => a.score - b.score);
  const best = ranked[0];
  const likely = best && best.score <= Math.max(2, best.option.length / 3);
  return likely ? `did you mean "${best.option}"? All: ${options.join(', ')}` : `use one of: ${options.join(', ')}`;
}

// [r, g, b], [r, g, b, a] with 0..1, or "#rgb", "#rrggbb", "#rrggbbaa" -> [r, g, b, a].
function parseColor(value) {
  if (typeof value === 'string') {
    let hex = /^#([0-9a-f]{3,8})$/i.exec(value.trim())?.[1];
    if (hex && hex.length <= 4) hex = [...hex].map((c) => c + c).join('');
    if (!hex || (hex.length !== 6 && hex.length !== 8)) return null;
    const channels = hex.match(/../g).map((pair) => Math.round((parseInt(pair, 16) / 255) * 1000) / 1000);
    return channels.length === 3 ? [...channels, 1] : channels;
  }
  if (Array.isArray(value) && (value.length === 3 || value.length === 4) && value.every(isNumber)) {
    return value.length === 3 ? [...value, 1] : value;
  }
  return null;
}

// Keys as [time, value] or { time, value } (or { time, color }).
function parseKeys(value, parseValue) {
  if (!Array.isArray(value) || value.length === 0) return null;
  const keys = value.map((key) => {
    const [time, raw] = Array.isArray(key) ? key : [key?.time, key?.value ?? key?.color];
    const parsed = parseValue(raw);
    return isNumber(time) && parsed !== null && !(Array.isArray(key) && key.length !== 2) ? [time, parsed] : null;
  });
  return keys.includes(null) ? null : keys;
}

// Reads one parameter's value; returns { value } or { problem }. `value` undefined: leave out.
function parseValue(parameter, value, assets) {
  const expected = (what) => ({ problem: `expected ${what}, got ${show(value)}` });
  switch (parameter.type) {
    case 'float':
      return isNumber(value) ? { value } : expected('a number');
    case 'uint':
      if (!Number.isInteger(value)) return expected('a whole number');
      return value >= parameter.min && value <= parameter.max
        ? { value }
        : expected(`a whole number from ${parameter.min} to ${parameter.max}`);
    case 'bool':
      return typeof value === 'boolean' ? { value } : expected('true or false');
    case 'text':
      return typeof value === 'string' ? { value } : expected('a string');
    case 'range':
      if (isNumber(value)) return { value: [value, value] };
      return Array.isArray(value) && value.length === 2 && value.every(isNumber)
        ? { value }
        : expected('[min, max] or one number');
    case 'vector':
      return Array.isArray(value) && value.length === 3 && value.every(isNumber) ? { value } : expected('[x, y, z]');
    case 'color': {
      const color = parseColor(value);
      return color ? { value: color } : expected('[r, g, b, a] with values from 0 to 1, or "#rrggbb"');
    }
    case 'curve': {
      const keys = parseKeys(value, (v) => (isNumber(v) ? v : null));
      return keys ? { value: keys } : expected('keys [[time, value], ...] with time from 0 to 1');
    }
    case 'gradient': {
      const keys = parseKeys(value, parseColor);
      return keys ? { value: keys } : expected('keys [[time, [r, g, b, a]], ...] with time from 0 to 1');
    }
    case 'choice':
      return parameter.options.includes(value)
        ? { value }
        : { problem: `${show(value)} is not an option; ${suggest(value, parameter.options)}` };
    case 'texture':
    case 'mesh': {
      if (value === null || value === '') return {};
      const known = parameter.type === 'texture' ? assets.textures : assets.meshes;
      return known.has(value)
        ? { value }
        : { problem: `there is no ${parameter.type} ${show(value)}; ${suggest(value, [...known.keys()])}` };
    }
    case 'vectorField': {
      if (value === null) return {};
      const field = typeof value === 'string' ? { generator: value } : value;
      if (isObject(field) && assets.fields.has(field.file)) return { value: { file: field.file } };
      if (!isObject(field) || !parameter.generators.includes(field.generator)) {
        return expected(`{ "generator": "${parameter.generators.join('" | "')}", "resolution", "frequency", "seed" }`);
      }
      const { generator, resolution = parameter.resolution, frequency = parameter.frequency, seed = parameter.seed } = field;
      if (!Number.isInteger(resolution) || resolution < 4 || resolution > parameter.maxResolution) {
        return { problem: `resolution must be a whole number from 4 to ${parameter.maxResolution}` };
      }
      if (![frequency, seed].every((n) => Number.isInteger(n) && n >= 0)) {
        return { problem: 'frequency and seed must be whole numbers' };
      }
      return { value: { generator, resolution, frequency, seed } };
    }
    default:
      throw new Error(`unknown parameter type ${parameter.type}`);
  }
}

// Checks the parameters in `given` against the engine's list; returns them in the engine's order.
function parseParameters(given, parameters, reserved, where, context) {
  const known = new Map(parameters.map((parameter) => [parameter.id, parameter]));
  for (const key of Object.keys(given)) {
    if (!known.has(key) && !reserved.includes(key)) {
      context.problems.push(`${where}: unknown parameter "${key}"; ${suggest(key, [...known.keys()])}`);
    }
  }
  const result = {};
  for (const [id, parameter] of known) {
    if (given[id] === undefined) continue;
    const { value, problem } = parseValue(parameter, given[id], context.assets);
    if (problem) {
      context.problems.push(`${where}, ${id}: ${problem}`);
    } else if (value !== undefined) {
      result[id] = value;
      noteUnusual(parameter, value, `${where}, ${id}`, context.notes);
    }
  }
  return result;
}

// The ranges are those of the editor's sliders: values outside work, but are rarely meant.
function noteUnusual(parameter, value, where, notes) {
  if (!['float', 'range', 'vector', 'curve'].includes(parameter.type)) return;
  const numbers = parameter.type === 'curve' ? value.map((key) => key[1]) : [value].flat();
  if (numbers.some((n) => n < parameter.min || n > parameter.max)) {
    notes.push(`${where}: ${show(value)} is outside the usual ${parameter.min}..${parameter.max}`);
  }
  if (parameter.type === 'range' && value[0] > value[1]) notes.push(`${where}: min is greater than max`);
}

function parseModule(module, where, context) {
  if (!isObject(module) || typeof module.type !== 'string') {
    context.problems.push(`${where}: a module is an object with a "type" and its parameters, got ${show(module)}`);
    return null;
  }
  const description = context.engine.modules.get(module.type);
  if (!description) {
    context.problems.push(`${where}: no module type "${module.type}"; ${suggest(module.type, [...context.engine.modules.keys()])}`);
    return null;
  }
  // Some models nest the parameters.
  const given = isObject(module.params) ? { ...module, ...module.params, params: undefined } : module;
  if (given.enabled !== undefined && typeof given.enabled !== 'boolean') {
    context.problems.push(`${where}, enabled: expected true or false`);
  }
  return {
    type: module.type,
    ...(given.enabled === false ? { enabled: false } : {}),
    ...parseParameters(given, description.parameters, ['type', 'enabled', 'params'], `${where} (${module.type})`, context),
  };
}

function parseRenderer(renderer, where, context) {
  if (!isObject(renderer)) {
    context.problems.push(`${where}: the renderer is an object with a "type" and its parameters`);
    return { type: 'Sprite' };
  }
  const type = renderer.type ?? 'Sprite';
  const description = context.engine.renderers.get(type);
  if (!description) {
    context.problems.push(`${where}: no renderer type ${show(type)}; ${suggest(type, [...context.engine.renderers.keys()])}`);
    return { type: 'Sprite' };
  }
  return { type, ...parseParameters(renderer, description.parameters, ['type'], where, context) };
}

// Checks an effect given as JSON and brings it into the form effectToXml and the edits take.
// Throws an EffectError listing everything that is wrong; `notes` collects what is only odd.
export function parseEffect(effect, engine, assets, notes = []) {
  const problems = [];
  const context = { engine, assets, problems, notes };
  if (!isObject(effect)) throw new EffectError(['the effect must be an object { "name", "emitters": [...] }']);
  for (const key of Object.keys(effect)) {
    if (!['name', 'emitters'].includes(key)) {
      problems.push(`unknown key "${key}": an effect has a "name" and "emitters"`);
    }
  }
  if (typeof effect.name !== 'string' || !effect.name.trim()) problems.push('the effect needs a "name"');
  if (!Array.isArray(effect.emitters) || effect.emitters.length === 0) {
    throw new EffectError([...problems, 'the effect needs a list of "emitters" with at least one']);
  }

  const names = new Set();
  const emitters = effect.emitters.map((emitter, index) => {
    const label = isObject(emitter) && typeof emitter.name === 'string' && emitter.name ? emitter.name : `Emitter ${index + 1}`;
    const where = `emitter "${label}"`;
    if (!isObject(emitter)) {
      problems.push(`${where}: an emitter is an object { "name", "maxParticles", "renderer", "modules" }`);
      return null;
    }
    if (names.has(label)) problems.push(`${where}: two emitters have this name; give each its own`);
    names.add(label);
    if (emitter.modules !== undefined && !Array.isArray(emitter.modules)) problems.push(`${where}: "modules" is a list`);
    const modules = Array.isArray(emitter.modules) ? emitter.modules : [];
    return {
      ...parseParameters({ ...emitter, name: label }, engine.emitterParameters, ['renderer', 'modules'], where, context),
      renderer: parseRenderer(emitter.renderer ?? {}, `${where} renderer`, context),
      modules: modules.map((module, i) => parseModule(module, `${where} module ${i + 1}`, context)),
    };
  });
  if (problems.length > 0) throw new EffectError(problems);
  return { name: effect.name.trim(), emitters };
}

// ---------------------------------------------------------------------------------------------
// To the engine's XML and back
// ---------------------------------------------------------------------------------------------

const escapeXml = (text) =>
  String(text).replace(/[&<>"\n\r\t]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c] ?? `&#${c.charCodeAt(0)};`);
const attributes = (values) => Object.entries(values).map(([key, value]) => ` ${key}="${escapeXml(value)}"`).join('');

function parametersToXml(given, parameters, assets) {
  const values = {};
  let children = '';
  const file = (tag, id, asset) => {
    children += `<${tag}${attributes({ id, name: asset.name, encoding: 'file' })}>${asset.bytes.toString('base64')}</${tag}>`;
  };
  for (const { id, type } of parameters) {
    const value = given[id];
    if (value === undefined) continue;
    if (type === 'curve' || type === 'gradient') {
      const [tag, attribute] = type === 'curve' ? ['Curve', 'value'] : ['Gradient', 'color'];
      const keys = value.map(([time, v]) => `<Key${attributes({ time, [attribute]: [v].flat().join(' ') })}/>`);
      children += `<${tag} id="${id}">${keys.join('')}</${tag}>`;
    } else if (type === 'texture') {
      file('Texture', id, assets.textures.get(value));
    } else if (type === 'mesh') {
      file('Mesh', id, assets.meshes.get(value));
    } else if (type === 'vectorField') {
      if (value.file) file('VectorField', id, assets.fields.get(value.file));
      else children += `<VectorField${attributes({ id, name: value.generator, ...value })}/>`;
    } else {
      values[id] = Array.isArray(value) ? value.join(' ') : value;
    }
  }
  return { values, children };
}

export function effectToXml(effect, engine, assets) {
  const element = (tag, extra, given, parameters, more = '') => {
    const { values, children } = parametersToXml(given, parameters, assets);
    return `<${tag}${attributes({ ...extra, ...values })}>${children}${more}</${tag}>`;
  };
  const emitters = effect.emitters.map((emitter) => {
    const { type } = emitter.renderer;
    const parts = [element('Renderer', { type }, emitter.renderer, engine.renderers.get(type).parameters)];
    for (const module of emitter.modules) {
      const extra = { type: module.type, enabled: module.enabled ?? true };
      parts.push(element('Module', extra, module, engine.modules.get(module.type).parameters));
    }
    return element('Emitter', {}, emitter, engine.emitterParameters, parts.join(''));
  });
  return `<ParticleSystem version="1"${attributes({ name: effect.name })}>${emitters.join('')}</ParticleSystem>`;
}

// Values that are the defaults are left out, unless `all`: shorter to read and to send back.
function parametersFromXml(element, parameters, assets, all = false) {
  const result = {};
  const numbers = (text) => text.trim().split(/\s+/).map((n) => Math.round(Number(n) * 1e5) / 1e5);
  for (const parameter of parameters) {
    const { id, type } = parameter;
    const child = element.children.find((c) => c.attributes.id === id);
    const text = element.attributes[id];
    let value;
    if (type === 'curve' || type === 'gradient') {
      value = child?.children.map((key) => {
        const v = numbers(key.attributes.value ?? key.attributes.color);
        return [numbers(key.attributes.time)[0], type === 'curve' ? v[0] : v];
      });
    } else if (type === 'texture' || type === 'mesh') {
      if (child) {
        const { name, encoding, width, height } = child.attributes;
        let bytes = Buffer.from(child.text, 'base64');
        if (encoding === 'rgba8') bytes = encodePng(Number(width), Number(height), bytes);
        value = type === 'texture' ? assets.keepTexture(name, bytes) : assets.keepMesh(name, bytes);
      }
    } else if (type === 'vectorField') {
      if (child?.attributes.generator) {
        const { generator, resolution, frequency, seed } = child.attributes;
        value = { generator, resolution: Number(resolution), frequency: Number(frequency), seed: Number(seed) };
      } else if (child) {
        value = { file: assets.keepField(child.attributes.name, Buffer.from(child.text, 'base64')) };
      }
    } else if (text === undefined) {
      continue;
    } else if (type === 'bool') {
      value = text === 'true';
    } else if (type === 'text' || type === 'choice') {
      value = text;
    } else {
      const list = numbers(text);
      value = list.length === 1 ? list[0] : list;
    }
    if (value !== undefined && (all || id === 'name' || JSON.stringify(value) !== JSON.stringify(parameter.default))) {
      result[id] = value;
    }
  }
  return result;
}

function moduleFromXml(element, engine, assets) {
  const { type, enabled } = element.attributes;
  const { parameters } = engine.modules.get(type);
  let values = parametersFromXml(element, parameters, assets);
  // { "type": "Gravity" } alone says too little.
  if (Object.keys(values).length === 0) values = parametersFromXml(element, parameters, assets, true);
  return { type, ...(enabled === 'false' ? { enabled: false } : {}), ...values };
}

// `document` is the tree the engine's check returns: everything is there, defaults included.
export function effectFromDocument(document, engine, assets) {
  return {
    name: document.attributes.name,
    emitters: document.children.map((emitter) => {
      const renderer = emitter.children.find((child) => child.name === 'Renderer');
      const { type } = renderer.attributes;
      return {
        ...parametersFromXml(emitter, engine.emitterParameters, assets),
        // A mesh is Opaque and a sprite Additive when nothing is said: always say it.
        renderer: {
          type,
          blendMode: renderer.attributes.blendMode,
          ...parametersFromXml(renderer, engine.renderers.get(type).parameters, assets),
        },
        modules: emitter.children
          .filter((child) => child.name === 'Module')
          .map((module) => moduleFromXml(module, engine, assets)),
      };
    }),
  };
}
