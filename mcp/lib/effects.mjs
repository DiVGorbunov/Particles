// The effects themselves: XML files in one folder, each also shown in the editor when one is
// open. The editor's copy wins when an effect is read, since the user may have changed it there.

import fs from 'node:fs';
import path from 'node:path';
import { effectFromDocument, effectToXml, parseEffect } from './effect.mjs';

const ENTITIES = { lt: '<', gt: '>', quot: '"', apos: "'", amp: '&' };
const unescapeXml = (text) =>
  text.replace(/&(#\d+|lt|gt|quot|apos|amp);/g, (_, e) => (e[0] === '#' ? String.fromCodePoint(Number(e.slice(1))) : ENTITIES[e]));

export class Effects {
  constructor({ dir, engine, assets, link }) {
    Object.assign(this, { dir, engine, assets, link });
    this.session = new Map(); // name -> XML of the effects made or changed since the server started
    // An editor opened later shows them too.
    link.onNewPage = async () => {
      for (const [name, xml] of this.session) {
        await link.call('load', { xml, replace: name }).catch(() => {});
      }
    };
  }

  // [{ name, file }]
  listSaved() {
    if (!fs.existsSync(this.dir)) return [];
    return fs
      .readdirSync(this.dir)
      .filter((file) => file.endsWith('.xml'))
      .flatMap((file) => {
        const head = fs.readFileSync(path.join(this.dir, file)).subarray(0, 4096).toString('utf8');
        const name = /<ParticleSystem\b[^>]*?\sname="([^"]*)"/.exec(head)?.[1];
        return name === undefined ? [] : [{ name: unescapeXml(name), file: path.join(this.dir, file) }];
      });
  }

  async listInEditor() {
    return this.link.connected ? this.link.call('list') : [];
  }

  // Every name there is, saved or only in the editor.
  async names() {
    return [...new Set([...this.listSaved(), ...(await this.listInEditor())].map((effect) => effect.name))];
  }

  // The effect as JSON.
  async read(name) {
    let xml = this.link.connected ? await this.link.call('save', { name }) : '';
    if (!xml) {
      const saved = this.listSaved().find((effect) => effect.name === name);
      if (!saved) {
        const names = await this.names();
        throw new Error(`there is no particle system "${name}". There are: ${names.join(', ') || 'none yet'}`);
      }
      xml = fs.readFileSync(saved.file, 'utf8');
    }
    const checked = this.engine.check(xml, 0);
    if (checked.error) throw new Error(`"${name}" cannot be read: ${checked.error}`);
    return effectFromDocument(checked.document, this.engine, this.assets);
  }

  // Checks an effect, runs it in the engine and measures it. Throws an EffectError if it is wrong.
  examine(effect) {
    const notes = [];
    const parsed = parseEffect(effect, this.engine, this.assets, notes);
    const seconds = simulationSeconds(parsed);
    const checked = this.engine.check(effectToXml(parsed, this.engine, this.assets), seconds);
    if (checked.error) throw new Error(checked.error);
    notes.push(...checked.warnings, ...review(parsed, checked.emitters, this.assets));
    return { effect: parsed, xml: checked.xml, emitters: checked.emitters, seconds, notes };
  }

  // Saves the effect and shows it in the editor, in place of the one called `replace`.
  // Returns { file, shown }: `shown` is null when no editor is open.
  async write(examined, { replace = examined.effect.name, position } = {}) {
    const { effect, xml } = examined;
    const previous = this.listSaved().find((other) => other.name === replace);
    const file = previous && replace === effect.name ? previous.file : this.#newFile(effect.name);
    fs.mkdirSync(this.dir, { recursive: true });
    fs.writeFileSync(file, xml);
    if (previous && previous.file !== file) this.#retire(previous.file); // renamed
    this.session.delete(replace);
    this.session.set(effect.name, xml);

    if (!this.link.connected) return { file, shown: null };
    const shown = await this.link.call('load', { xml, replace, position });
    if (shown.error) throw new Error(`the editor could not load it: ${shown.error}`);
    await this.link.call('frame', { name: effect.name, ...this.framing(examined) });
    await this.link.call('report', { message: `MCP: ${shown.replaced ? 'changed' : 'added'} '${effect.name}'` });
    return { file, shown };
  }

  // Makes sure the editor has the effect: one saved in an earlier session is loaded from its file.
  async show(name) {
    if ((await this.listInEditor()).some((effect) => effect.name === name)) return;
    const saved = this.listSaved().find((effect) => effect.name === name);
    if (!saved) throw new Error(`there is no particle system "${name}". There are: ${(await this.names()).join(', ')}`);
    const shown = await this.link.call('load', { xml: fs.readFileSync(saved.file, 'utf8'), replace: name });
    if (shown.error) throw new Error(`the editor could not load it: ${shown.error}`);
  }

  async remove(name) {
    const saved = this.listSaved().find((effect) => effect.name === name);
    if (saved) this.#retire(saved.file);
    this.session.delete(name);
    const shown = this.link.connected && (await this.link.call('remove', { name }));
    if (!saved && !shown) throw new Error(`there is no particle system "${name}"`);
    return { file: saved?.file, shown };
  }

  // Where the camera has to look to see the whole effect: a sphere in the system's space.
  framing({ emitters }) {
    const boxes = emitters.map((emitter) => emitter.bounds).filter(Boolean);
    if (boxes.length === 0) return { center: [0, 0.5, 0], radius: 1.5, yaw: 0, pitch: -8 };
    const low = [0, 1, 2].map((axis) => Math.min(...boxes.map((box) => box.min[axis])));
    const high = [0, 1, 2].map((axis) => Math.max(...boxes.map((box) => box.max[axis])));
    const half = low.map((value, axis) => (high[axis] - value) / 2);
    return {
      center: low.map((value, axis) => value + half[axis]),
      radius: Math.min(Math.max(half[1], Math.hypot(half[0], half[2]), 0.25) * 1.05, 25),
      yaw: 0,
      pitch: -8,
    };
  }

  #newFile(name) {
    let stem = name.replace(/[^\p{L}\p{N}_-]+/gu, '_').slice(0, 60);
    if (!stem || /^(con|prn|aux|nul|com\d|lpt\d)$/i.test(stem)) stem = `effect_${stem}`;
    for (let i = 1; ; ++i) {
      const file = path.join(this.dir, `${stem}${i === 1 ? '' : `-${i}`}.xml`);
      if (!fs.existsSync(file)) return file;
    }
  }

  // Deleted effects are kept aside: a model may misunderstand what it was asked to delete.
  #retire(file) {
    const trash = path.join(this.dir, 'deleted');
    fs.mkdirSync(trash, { recursive: true });
    fs.renameSync(file, path.join(trash, `${Date.now()}-${path.basename(file)}`));
  }
}

const find = (emitter, type) => emitter.modules.find((module) => module.type === type && module.enabled !== false);

// Long enough to see every emitter start, fill up and, for bursts, come round again.
function simulationSeconds(effect) {
  const needed = effect.emitters.map((emitter) => {
    const lifetime = Math.max(...[find(emitter, 'InitLifetime')?.lifetime ?? 1].flat());
    const bursts = emitter.modules.filter((module) => module.type === 'SpawnBurst');
    return Math.max(0, ...bursts.map((burst) => (burst.time ?? 0) + (burst.interval ?? 0))) + lifetime * 1.5;
  });
  return Math.min(Math.max(4, ...needed), 15);
}

// Mistakes the engine does not mind but the picture shows.
function review(effect, measured, assets) {
  const notes = [];
  let cpuParticles = 0;
  let lights = 0;
  effect.emitters.forEach((emitter, index) => {
    const { renderer, modules, maxParticles = 1000 } = emitter;
    const { peak, fullSince, bounds } = measured[index];
    const note = (text) => notes.push(`emitter "${emitter.name}": ${text}`);
    const order = (type) => modules.findIndex((module) => module.type === type && module.enabled !== false);
    const gpu = emitter.simulationTarget === 'GPU';
    const light = find(emitter, 'Light');
    if (!gpu) cpuParticles += peak;
    if (light) lights += Math.min(light.maxLights ?? 8, peak);

    if (!find(emitter, 'SpawnRate') && !find(emitter, 'SpawnBurst')) {
      note('nothing is emitted: add SpawnRate or SpawnBurst');
    } else if (peak === 0) {
      note('no particle appeared in the simulation: check the spawn time, rate and lifetime');
    }
    if (fullSince >= 0) {
      note(`maxParticles ${maxParticles} is reached after ${fullSince.toFixed(1)} s and new particles are dropped: raise it, or lower the rate or lifetime`);
    }
    if (gpu && renderer.type !== 'Sprite') note(`a GPU emitter draws sprites only, not ${renderer.type}`);
    if (find(emitter, 'SizeOverVelocity')) {
      if (renderer.type === 'Sprite' && renderer.alignment !== 'Velocity') {
        note('SizeOverVelocity needs the renderer\'s alignment "Velocity"');
      }
      if (['SizeOverLife', 'Gravity', 'Drag'].some((type) => order(type) > order('SizeOverVelocity'))) {
        note('put SizeOverVelocity after SizeOverLife, Gravity and Drag');
      }
    }
    if (light && ['SizeOverLife', 'ColorOverLife'].some((type) => order(type) > order('Light'))) {
      note('put Light after SizeOverLife and ColorOverLife');
    }

    const gradient = find(emitter, 'ColorOverLife')?.gradient;
    const curve = find(emitter, 'SizeOverLife')?.curve;
    const fades = (gradient && gradient.at(-1)[1][3] < 0.05) || (curve && curve.at(-1)[1] < 0.05);
    const texture = assets.textures.get(renderer.texture);
    if (renderer.type === 'Sprite' && !fades && !texture?.frames) {
      note('particles vanish abruptly at the end of their life: end ColorOverLife with alpha 0 or SizeOverLife with 0');
    }
    if (texture && renderer.type === 'Sprite') {
      const { frameWidth = 0, frameHeight = 0 } = renderer;
      const { frames } = texture;
      if (frames && (frameWidth !== frames.width || frameHeight !== frames.height)) {
        note(`${texture.name} is a flipbook: set frameWidth ${frames.width} and frameHeight ${frames.height}`);
      } else if ((frameWidth && texture.width % frameWidth) || (frameHeight && texture.height % frameHeight)) {
        note(`frames of ${frameWidth} x ${frameHeight} do not divide the ${texture.width} x ${texture.height} texture`);
      }
    }
    if (bounds && bounds.lowestCenter < -0.2 && renderer.blendMode !== 'Distortion') {
      note(`particles go down to y = ${bounds.lowestCenter.toFixed(1)}; the floor is at y = 0 when the system stands on it, and nothing collides with it`);
    }
  });
  if (cpuParticles > 10000) {
    notes.push(`${cpuParticles} particles are simulated on the CPU: above a few thousand use simulationTarget "GPU" (sprites)`);
  }
  if (lights > 16) notes.push(`up to ${lights} particle lights; the scene shows 32 in all: lower maxLights`);
  return notes;
}
