#!/usr/bin/env node
// MCP server of the Particles engine: lets an AI model create particle effects for it.
//
//   node mcp/server.mjs           MCP over stdio: for clients that start the server themselves
//   node mcp/server.mjs --http    stays running and takes MCP at http://127.0.0.1:8090/mcp
//
//   --port 8090       first port to try; the editor is served there in both cases
//   --effects <dir>   where the effects are kept (effects/ in the repository)
//   --build <dir>     the web build to use (build/web-release)
//
// Needs Node 22.2 or later and a build of the project (tools/build-web.ps1); no npm packages.

import fs from 'node:fs';
import path from 'node:path';
import readline from 'node:readline';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';
import { AssetLibrary } from './lib/assets.mjs';
import { EditorLink } from './lib/editor-link.mjs';
import { Effects } from './lib/effects.mjs';
import { loadEngine } from './lib/engine.mjs';
import { createProtocol } from './lib/protocol.mjs';
import { describeParts, formatEffect } from './lib/text.mjs';
import { createTools } from './lib/tools.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const REPOSITORY = path.dirname(HERE);
const VERSION = '0.1.0';

const INSTRUCTIONS = `Creates particle effects (fire, smoke, explosions, magic, weather, trails) for the Particles web engine.
Work like this: get_guide, then describe_parts for the modules you need, open_editor, create_particle_system, preview_particle_system, and improve with edit_particle_system until the pictures match what the user asked for.`;

// Standard output belongs to the protocol.
const log = (text) => process.stderr.write(`[particles-mcp] ${text}\n`);

function readExamples() {
  const dir = path.join(HERE, 'examples');
  const effects = fs.readdirSync(dir).map((file) => JSON.parse(fs.readFileSync(path.join(dir, file), 'utf8')));
  return new Map(effects.map((effect) => [effect.name, effect]));
}

function describeResources({ engine, guide, examples }) {
  return [
    {
      uri: 'particles://guide',
      name: 'Guide',
      description: 'How to build an effect',
      mimeType: 'text/markdown',
      read: () => guide,
    },
    {
      uri: 'particles://parts',
      name: 'Parts',
      description: 'Every renderer and module with its parameters',
      mimeType: 'text/plain',
      read: () => describeParts(engine),
    },
    ...[...examples].map(([name, effect]) => ({
      uri: `particles://examples/${encodeURIComponent(name)}`,
      name: `Example: ${name}`,
      description: `The demo effect "${name}" as JSON`,
      mimeType: 'application/json',
      read: () => formatEffect(effect),
    })),
  ];
}

const PROMPTS = [
  {
    name: 'create_effect',
    description: 'Create a particle effect from a description',
    arguments: [{ name: 'description', description: 'What it should look like', required: true }],
    build: ({ description = '' }) =>
      `Create a particle effect for the Particles engine: ${description}\n\n${INSTRUCTIONS}\nLook at the preview critically and make at least one round of improvements.`,
  },
];

// One JSON message per line. The client ends the server by closing its input.
function serveStdio(handle, quit) {
  const lines = readline.createInterface({ input: process.stdin, crlfDelay: Infinity });
  let running = 0;
  let closed = false;
  const quitWhenDone = () => {
    if (closed && running === 0) quit();
  };
  lines.on('line', async (line) => {
    if (!line.trim()) return;
    ++running;
    const answer = await handle(line);
    if (answer !== null) process.stdout.write(`${JSON.stringify(answer)}\n`);
    --running;
    quitWhenDone();
  });
  lines.on('close', () => {
    closed = true;
    quitWhenDone();
  });
}

async function main() {
  const { values: options } = parseArgs({
    options: {
      http: { type: 'boolean', default: false },
      port: { type: 'string', default: '8090' },
      effects: { type: 'string', default: path.join(REPOSITORY, 'effects') },
      build: { type: 'string', default: path.join(REPOSITORY, 'build', 'web-release') },
    },
  });
  const build = path.resolve(options.build);
  const dir = path.resolve(options.effects);

  const engine = await loadEngine(build);
  const assets = new AssetLibrary(path.join(REPOSITORY, 'editor', 'assets'), path.join(dir, 'textures'));
  let handle;
  const link = new EditorLink({
    editorDir: path.join(build, 'bin'),
    bridgeFile: path.join(HERE, 'web', 'bridge.js'),
    onMessage: (text) => handle(text),
  });
  const effects = new Effects({ dir, engine, assets, link });
  const guide = fs.readFileSync(path.join(HERE, 'guide.md'), 'utf8');
  const examples = readExamples();
  handle = createProtocol({
    version: VERSION,
    instructions: INSTRUCTIONS,
    tools: createTools({ engine, assets, effects, link, guide, examples }),
    resources: describeResources({ engine, guide, examples }),
    prompts: PROMPTS,
  });

  await link.listen(Number(options.port));
  log(`editor: ${link.url}`);
  if (options.http) {
    log(`MCP over HTTP: ${link.url}mcp`);
  } else {
    serveStdio(handle, () => {
      link.close();
      process.exit(0);
    });
  }
}

main().catch((error) => {
  log(error.message);
  process.exit(1);
});
