// The engine compiled for Node (mcp/engine_tool.cpp): what modules there are, and checking an
// effect with the engine's own loader and simulation.

import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

export async function loadEngine(buildDir) {
  const file = path.join(buildDir, 'mcp', 'particles_tool.mjs');
  if (!fs.existsSync(file)) {
    throw new Error(`${file} not found. Build the project first: tools/build-web.ps1`);
  }
  const { default: create } = await import(pathToFileURL(file).href);
  // The engine logs to the console, and over stdio the console is the protocol: keep it silent.
  const module = await create({ print: () => {}, printErr: () => {} });
  const schema = JSON.parse(module.describeEngine());
  const byId = (items) => new Map(items.map((item) => [item.id, item]));
  return {
    emitterParameters: schema.emitter,
    renderers: byId(schema.renderers),
    modules: byId(schema.modules),
    // { error } or { warnings, xml, document, emitters }, see engine_tool.cpp.
    check: (xml, seconds) => JSON.parse(module.checkParticleSystem(xml, seconds)),
  };
}
