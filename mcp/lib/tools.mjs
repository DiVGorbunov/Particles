// The MCP tools: what a model can call. Each has a description and a JSON schema for the model
// and a function that returns text, or a list of MCP content blocks.

import fs from 'node:fs';
import path from 'node:path';
import { applyEdit, EDIT_ACTIONS } from './edits.mjs';
import { EffectError } from './effect.mjs';
import { describeAssets, describeFrames, describeParts, describeSimulation, formatEffect, round } from './text.mjs';

const string = (description) => ({ type: 'string', description });
const numbers = (description) => ({ type: 'array', items: { type: 'number' }, description });
const object = (properties, required = []) => ({ type: 'object', properties, required, additionalProperties: false });
// Parameters are the engine's business: it has them all in describe_parts, and names wrong ones.
const open = (description, properties = {}, required = []) => ({
  type: 'object',
  description,
  properties,
  required,
  additionalProperties: true,
});

const NAME = string('Name of the particle system');

function effectSchema(engine) {
  const module = open(
    'A module: its type and its parameters side by side, e.g. {"type":"InitSize","size":[0.1,0.2]}',
    { type: { type: 'string', enum: [...engine.modules.keys()] }, enabled: { type: 'boolean' } },
    ['type'],
  );
  const renderer = open(
    'How the particles are drawn: its type and its parameters, e.g. {"type":"Sprite","blendMode":"Additive","intensity":3}',
    { type: { type: 'string', enum: [...engine.renderers.keys()] } },
  );
  const emitter = object(
    {
      name: string('Unique within the effect'),
      maxParticles: { type: 'integer', description: 'At least rate x lifetime' },
      simulationSpace: { type: 'string', enum: ['World', 'Local'] },
      simulationTarget: { type: 'string', enum: ['CPU', 'GPU'], description: 'GPU for more than a few thousand sprites' },
      offset: numbers('[x, y, z] in the system'),
      rotation: numbers('[x, y, z] degrees'),
      renderer,
      modules: { type: 'array', items: module, description: 'Run in this order within each stage' },
    },
    ['name', 'renderer', 'modules'],
  );
  return object({ name: string('Name of the effect'), emitters: { type: 'array', items: emitter, minItems: 1 } }, [
    'name',
    'emitters',
  ]);
}

// Some clients pass nested objects as text.
function fromText(value) {
  if (typeof value !== 'string') return value;
  try {
    return JSON.parse(value);
  } catch (error) {
    throw new Error(`not valid JSON: ${error.message}`);
  }
}

export function createTools({ engine, assets, effects, link, guide, examples }) {
  const exampleNames = [...examples.keys()];
  const partNames = ['Emitter', ...engine.renderers.keys(), ...engine.modules.keys()].join(', ');

  function describeWritten(examined, { file, shown }, verb) {
    const lines = [`${verb} "${examined.effect.name}", saved as ${file}`];
    lines.push(
      shown
        ? `It is shown in the editor at (${shown.position.map(round).join(', ')}).`
        : `No editor is open: call open_editor, or open ${link.url} in a browser, to see it.`,
    );
    lines.push(describeSimulation(examined));
    if (shown) lines.push('Now look at it with preview_particle_system and improve it with edit_particle_system.');
    return lines.join('\n');
  }

  async function rasterize(svg, size) {
    if (!link.connected) throw new Error('an SVG is drawn by the editor, and none is open: call open_editor first');
    const box = /\bviewBox=["']\s*[-\d.]+[\s,]+[-\d.]+[\s,]+([\d.]+)[\s,]+([\d.]+)/.exec(svg);
    const [width, height] = box ? [Number(box[1]), Number(box[2])] : [1, 1];
    const scale = size / Math.max(width, height);
    const pixels = (length) => Math.max(1, Math.round(length * scale));
    return Buffer.from(await link.call('rasterize', { svg, width: pixels(width), height: pixels(height) }), 'base64');
  }

  const tools = [
    {
      name: 'get_guide',
      description:
        'How to build a good effect with this engine: the workflow, the JSON format, units, recipes for fire, smoke, explosions, magic, rain and trails, and common mistakes. Read it first.',
      inputSchema: object({}),
      annotations: { readOnlyHint: true },
      run: () => guide,
    },
    {
      name: 'describe_parts',
      description:
        'Every emitter setting, renderer and module with what it does and its parameters: type, default, usual range. Without names: all of them.',
      inputSchema: object({ names: { type: 'array', items: { type: 'string' }, description: `Only these: ${partNames}` } }),
      annotations: { readOnlyHint: true },
      run: ({ names }) => describeParts(engine, names),
    },
    {
      name: 'get_example',
      description: 'A finished effect of the demo scene as JSON, to learn from or to start from.',
      inputSchema: object({ name: { type: 'string', enum: exampleNames } }, ['name']),
      annotations: { readOnlyHint: true },
      run: ({ name }) => {
        if (!examples.has(name)) throw new Error(`there is no example "${name}". There are: ${exampleNames.join(', ')}`);
        return formatEffect(examples.get(name));
      },
    },
    {
      name: 'list_assets',
      description: 'Textures (with their flipbook frame sizes) and 3D models that renderers can use by file name.',
      inputSchema: object({}),
      annotations: { readOnlyHint: true },
      run: () => describeAssets(assets),
    },
    {
      name: 'add_texture',
      description:
        'Adds a texture for sprites or ribbons from exactly one of: "svg", a picture you write (drawn by the open editor; best for shapes such as stars, leaves, snowflakes, rings), "path", a PNG or JPEG file on this computer, or "base64", the contents of one. Draw light shapes on a transparent background: the particle color multiplies the texture. Name a flipbook "name_COLUMNSxROWS".',
      inputSchema: object(
        {
          name: string('File name for the texture, without an extension'),
          svg: string('A complete <svg xmlns="http://www.w3.org/2000/svg" viewBox="..."> document'),
          size: { type: 'integer', minimum: 16, maximum: 2048, description: 'For svg: pixels of the longer side, 256 by default' },
          path: string('Full path of a PNG or JPEG file'),
          base64: string('Contents of a PNG or JPEG file'),
        },
        ['name'],
      ),
      run: async ({ name, svg, size = 256, path: file, base64 }) => {
        if ([svg, file, base64].filter((source) => source !== undefined).length !== 1) {
          throw new Error('give exactly one of svg, path and base64');
        }
        if (!(size >= 16 && size <= 2048)) throw new Error('size must be from 16 to 2048');
        let bytes;
        if (svg !== undefined) bytes = await rasterize(svg, size);
        else if (file !== undefined) bytes = fs.readFileSync(path.resolve(file));
        else bytes = Buffer.from(base64.replace(/^data:[^,]*,/, ''), 'base64');
        const texture = assets.saveTexture(name, bytes);
        return `Added texture "${texture.name}" (${texture.width} x ${texture.height}). Use it as a renderer's "texture".`;
      },
    },
    {
      name: 'list_particle_systems',
      description: 'The particle systems there are: saved ones and those in the open editor (the demo effects included).',
      inputSchema: object({}),
      annotations: { readOnlyHint: true },
      run: async () => {
        const saved = effects.listSaved();
        const shown = await effects.listInEditor();
        const lines = (await effects.names()).map((name) => {
          const inEditor = shown.find((effect) => effect.name === name);
          const file = saved.find((effect) => effect.name === name)?.file;
          const place = inEditor ? `, in the editor at (${inEditor.position.map(round).join(', ')})` : '';
          return `- ${name}${place}${file ? `, saved as ${file}` : ''}`;
        });
        const editor = link.connected ? 'The editor is open.' : `No editor is open (${link.url}).`;
        return `${editor}\n${lines.join('\n') || 'No particle systems yet.'}`;
      },
    },
    {
      name: 'get_particle_system',
      description:
        'A particle system as JSON, with the changes the user made to it in the editor. Parameters at their defaults are left out.',
      inputSchema: object({ name: NAME }, ['name']),
      annotations: { readOnlyHint: true },
      run: async ({ name }) => formatEffect(await effects.read(name)),
    },
    {
      name: 'create_particle_system',
      description:
        'Creates a particle system from JSON: checks it, runs it in the engine, saves it and shows it in the open editor. Returns particle counts, extents and advice. Read get_guide and describe_parts first.',
      inputSchema: object(
        {
          system: effectSchema(engine),
          position: numbers('[x, y, z] in the scene; y = 0 is the floor. Left out: a free place on an empty stage'),
          overwrite: { type: 'boolean', description: 'Replace a system of the same name' },
        },
        ['system'],
      ),
      run: async ({ system, position, overwrite = false }) => {
        const place = fromText(position);
        if (place !== undefined && !(Array.isArray(place) && place.length === 3 && place.every(Number.isFinite))) {
          throw new Error('position must be [x, y, z]');
        }
        const examined = effects.examine(fromText(system));
        const { name } = examined.effect;
        if (!overwrite && (await effects.names()).includes(name)) {
          throw new Error(
            `there already is a particle system "${name}": choose another name, change it with edit_particle_system, or pass overwrite: true`,
          );
        }
        return describeWritten(examined, await effects.write(examined, { position: place }), 'Created');
      },
    },
    {
      name: 'edit_particle_system',
      description:
        "Changes a particle system step by step; everything else stays, the user's own changes too. All edits are applied together or, if one is wrong, none.",
      inputSchema: object(
        {
          name: NAME,
          edits: {
            type: 'array',
            minItems: 1,
            items: object(
              {
                action: { type: 'string', enum: EDIT_ACTIONS },
                emitter: string('Name of the emitter to change (not for add_emitter and rename)'),
                module: string('set_module, remove_module: the type of the module; "Gravity#2" is the second Gravity'),
                set: open('set_*: the parameters to change; null goes back to the default'),
                add: open('add_module: the module; add_emitter: the emitter; both as in create_particle_system'),
                index: { type: 'integer', description: 'add_module: place in the list, from 0; left out: at the end' },
                newName: string('rename: the new name of the particle system'),
              },
              ['action'],
            ),
          },
        },
        ['name', 'edits'],
      ),
      run: async ({ name, edits }) => {
        const effect = await effects.read(name);
        const list = fromText(edits);
        if (!Array.isArray(list) || list.length === 0) throw new Error('"edits" is a list with at least one edit');
        list.forEach((edit, index) => {
          try {
            applyEdit(effect, edit, engine);
          } catch (error) {
            throw new Error(`edit ${index + 1} (${edit?.action}): ${error.message}. Nothing was changed.`);
          }
        });
        const examined = effects.examine(effect);
        const newName = examined.effect.name;
        if (newName !== name && (await effects.names()).includes(newName)) {
          throw new Error(`there already is a particle system "${newName}"`);
        }
        return describeWritten(examined, await effects.write(examined, { replace: name }), 'Changed');
      },
    },
    {
      name: 'preview_particle_system',
      description:
        'Plays a particle system from its start in the open editor and returns pictures of it at the given times, with measurements (how much of the picture it covers, its average color, how much is burnt out to white). Use it after every change to judge the result.',
      inputSchema: object(
        {
          name: NAME,
          times: {
            type: 'array',
            items: { type: 'number', minimum: 0, maximum: 20 },
            minItems: 1,
            maxItems: 9,
            description:
              'Seconds from the start; [0.25, 1, 2, 4] by default. For bursts take close times, such as [0.05, 0.15, 0.3, 0.6, 1, 1.6]',
          },
          yaw: { type: 'number', description: 'Degrees around the effect; 0 is the front' },
          pitch: { type: 'number', description: 'Degrees the camera looks up (positive) or down; -8 by default, -60 from above' },
          zoom: { type: 'number', description: '2 is twice as close; 1 fits the whole effect' },
        },
        ['name'],
      ),
      annotations: { readOnlyHint: true },
      run: async ({ name, times, yaw = 0, pitch = -8, zoom = 1 }) => {
        if (!link.connected) throw new Error(`no editor is open: call open_editor, or open ${link.url} in a browser`);
        const moments = fromText(times) ?? [0.25, 1, 2, 4];
        if (!Array.isArray(moments) || moments.length < 1 || moments.length > 9 || !moments.every((t) => t >= 0 && t <= 20)) {
          throw new Error('times is a list of 1 to 9 numbers from 0 to 20');
        }
        if (!(zoom > 0)) throw new Error('zoom must be greater than 0');
        await effects.show(name);
        const { center, radius } = effects.framing(effects.examine(await effects.read(name)));
        const view = { center, radius: radius / zoom, yaw, pitch };
        const { frames, image, mimeType } = await link.call(
          'preview',
          { name, ...view, times: [...moments].sort((a, b) => a - b) },
          120000,
        );
        const text = `"${name}", pictures left to right, top to bottom; each is about ${round(2 * view.radius)} units wide:\n${describeFrames(frames)}`;
        return [
          { type: 'text', text },
          { type: 'image', data: image, mimeType },
        ];
      },
    },
    {
      name: 'delete_particle_system',
      description: 'Removes a particle system from the editor and moves its file to the "deleted" folder.',
      inputSchema: object({ name: NAME }, ['name']),
      annotations: { destructiveHint: true },
      run: async ({ name }) => {
        const { file } = await effects.remove(name);
        return `Removed "${name}"${file ? '; its file is in the "deleted" folder' : ' from the editor'}`;
      },
    },
    {
      name: 'open_editor',
      description:
        "Opens the particle editor in the user's browser, if it is not open yet, and waits until it is ready. Needed for previews.",
      inputSchema: object({}),
      run: async () => {
        await link.open();
        return `The editor is open at ${link.url}`;
      },
    },
  ];

  return {
    list: tools.map(({ run, ...description }) => description),

    // The tool's result, or null if there is no such tool. What goes wrong is a result too: the
    // model reads it and tries again.
    async call(name, parameters) {
      const tool = tools.find((item) => item.name === name);
      if (!tool) return null;
      try {
        const { properties, required } = tool.inputSchema;
        const missing = required.filter((key) => parameters[key] === undefined);
        if (missing.length > 0) throw new Error(`missing: ${missing.join(', ')}`);
        const unknown = Object.keys(parameters).filter((key) => !Object.hasOwn(properties, key));
        if (unknown.length > 0) {
          throw new Error(`unknown: ${unknown.join(', ')}. ${name} takes: ${Object.keys(properties).join(', ') || 'nothing'}`);
        }
        const result = await tool.run(parameters);
        return { content: typeof result === 'string' ? [{ type: 'text', text: result }] : result };
      } catch (error) {
        const text =
          error instanceof EffectError
            ? `Nothing was saved. Correct this and call again:\n- ${error.problems.join('\n- ')}`
            : `Error: ${error.message}`;
        return { content: [{ type: 'text', text }], isError: true };
      }
    },
  };
}
