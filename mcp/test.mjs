// Checks of the MCP server that need no browser: node --test mcp/test.mjs
// (the web build has to be there: tools/build-web.ps1).

import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import readline from 'node:readline';
import { after, before, test } from 'node:test';
import { fileURLToPath } from 'node:url';
import { AssetLibrary, encodePng, readImageInfo } from './lib/assets.mjs';
import { effectFromDocument, effectToXml, parseEffect } from './lib/effect.mjs';
import { loadEngine } from './lib/engine.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const effectsDir = fs.mkdtempSync(path.join(os.tmpdir(), 'particles-mcp-'));

// A client that starts the server and talks to it over stdio, as real ones do.
let server;
let editorUrl;
let nextId = 1;
const waiting = new Map();

function request(method, params) {
  const id = nextId++;
  server.stdin.write(`${JSON.stringify({ jsonrpc: '2.0', id, method, params })}\n`);
  return new Promise((resolve) => waiting.set(id, resolve));
}

async function callTool(name, parameters = {}) {
  const { result } = await request('tools/call', { name, arguments: parameters });
  return { text: result.content[0].text, isError: result.isError === true };
}

before(async () => {
  server = spawn(process.execPath, [path.join(HERE, 'server.mjs'), '--port', '8290', '--effects', effectsDir]);
  // Everything on standard output has to be the protocol: JSON.parse throws on anything else.
  readline.createInterface({ input: server.stdout }).on('line', (line) => {
    const message = JSON.parse(line);
    waiting.get(message.id)(message);
  });
  editorUrl = await new Promise((resolve, reject) => {
    let log = '';
    server.stderr.on('data', (data) => {
      log += data;
      const url = /editor: (\S+)/.exec(log)?.[1];
      if (url) resolve(url);
    });
    server.on('exit', () => reject(new Error(log)));
  });
  const { result } = await request('initialize', { protocolVersion: '2025-06-18', capabilities: {} });
  assert.equal(result.protocolVersion, '2025-06-18');
});

after(async () => {
  const exited = new Promise((resolve) => server.on('exit', resolve));
  server.stdin.end();
  assert.equal(await exited, 0);
  fs.rmSync(effectsDir, { recursive: true });
});

const DOTS = {
  name: 'Dots "1" <&>',
  emitters: [
    {
      name: 'Dots',
      renderer: { type: 'Sprite', blendMode: 'Additive' },
      modules: [
        { type: 'SpawnRate', rate: 20 },
        { type: 'InitColor', colorA: '#ff8000', colorB: [1, 1, 1] },
        { type: 'SizeOverLife', curve: [[0, 1], { time: 1, value: 0 }] },
      ],
    },
  ],
};

test('examples survive the way to the engine and back', async () => {
  const engine = await loadEngine(path.join(path.dirname(HERE), 'build', 'web-release'));
  const assets = new AssetLibrary(path.join(HERE, '..', 'editor', 'assets'), effectsDir);
  for (const file of fs.readdirSync(path.join(HERE, 'examples'))) {
    const example = JSON.parse(fs.readFileSync(path.join(HERE, 'examples', file), 'utf8'));
    const checked = engine.check(effectToXml(parseEffect(example, engine, assets), engine, assets), 2);
    assert.equal(checked.error, undefined, file);
    assert.deepEqual(checked.warnings, [], file);
    assert.ok(checked.emitters.every((emitter) => emitter.peak > 0), file);
    assert.deepEqual(effectFromDocument(checked.document, engine, assets), example, file);
  }
});

test('images are recognized and written', () => {
  const png = encodePng(3, 2, Buffer.alloc(24, 200));
  assert.deepEqual(readImageInfo(png), { type: 'png', width: 3, height: 2 });
  assert.equal(readImageInfo(Buffer.from('not an image, whatever it is called')), null);
});

test('the lists a client asks for', async () => {
  const { tools } = (await request('tools/list')).result;
  assert.ok(tools.some((tool) => tool.name === 'create_particle_system'));
  for (const tool of tools) assert.equal(tool.inputSchema.type, 'object');
  const { resources } = (await request('resources/list')).result;
  for (const { uri } of resources) {
    assert.ok((await request('resources/read', { uri })).result.contents[0].text.length > 100, uri);
  }
  assert.equal((await request('no/such/method')).error.code, -32601);
});

test('create, read, edit and delete an effect', async () => {
  const created = await callTool('create_particle_system', { system: DOTS });
  assert.ok(!created.isError, created.text);
  assert.match((await callTool('create_particle_system', { system: DOTS })).text, /there already is/);

  const read = JSON.parse((await callTool('get_particle_system', { name: DOTS.name })).text);
  assert.equal(read.name, DOTS.name);
  assert.deepEqual(read.emitters[0].modules[2].curve, [[0, 1], [1, 0]]);

  const edited = await callTool('edit_particle_system', {
    name: DOTS.name,
    edits: [
      { action: 'set_module', emitter: 'Dots', module: 'SpawnRate', set: { rate: 5000 } },
      { action: 'remove_module', emitter: 'Dots', module: 'SizeOverLife' },
      { action: 'add_module', emitter: 'Dots', add: { type: 'Gravity', acceleration: [0, -2, 0] } },
      { action: 'rename', newName: 'More dots' },
    ],
  });
  assert.match(edited.text, /maxParticles 1000 is reached/);
  assert.match(edited.text, /vanish abruptly/);

  const failed = await callTool('edit_particle_system', {
    name: 'More dots',
    edits: [
      { action: 'set_emitter', emitter: 'Dots', set: { maxParticles: 5 } },
      { action: 'set_module', emitter: 'Dots', module: 'Drag', set: { drag: 1 } },
    ],
  });
  assert.ok(failed.isError);
  const after = JSON.parse((await callTool('get_particle_system', { name: 'More dots' })).text);
  assert.equal(after.emitters[0].maxParticles, undefined); // the first edit was not kept
  assert.deepEqual(after.emitters[0].modules.map((module) => module.type), ['SpawnRate', 'InitColor', 'Gravity']);

  assert.ok(!(await callTool('delete_particle_system', { name: 'More dots' })).isError);
  assert.match((await callTool('list_particle_systems')).text, /No particle systems yet/);
});

test('mistakes are all reported, with suggestions', async () => {
  const emitter = { name: 'A', renderer: { type: 'Sprit' }, modules: [{ type: 'SpawnRte' }, { type: 'InitSize', sise: 2 }] };
  const { text, isError } = await callTool('create_particle_system', { system: { name: 'X', emitters: [emitter] } });
  assert.ok(isError);
  for (const suggestion of ['Sprite', 'SpawnRate', 'size']) assert.match(text, new RegExp(`did you mean "${suggestion}"`));
});

test('a texture file name cannot leave its folder', async () => {
  const base64 = encodePng(4, 4, Buffer.alloc(64, 255)).toString('base64');
  assert.match((await callTool('add_texture', { name: '../../dot', base64 })).text, /"_dot\.png"/);
  assert.ok(fs.existsSync(path.join(effectsDir, 'textures', '_dot.png')));
});

function get(url, headers) {
  return new Promise((resolve, reject) => {
    http.get(url, { headers }, (response) => {
      response.resume();
      resolve(response.statusCode);
    }).on('error', reject);
  });
}

test('over HTTP: MCP and the editor, for this computer only', async () => {
  const post = (body, headers = {}) => fetch(`${editorUrl}mcp`, { method: 'POST', body: JSON.stringify(body), headers });
  const answer = await (await post({ jsonrpc: '2.0', id: 1, method: 'ping' })).json();
  assert.deepEqual(answer, { jsonrpc: '2.0', id: 1, result: {} });
  assert.equal((await post({ jsonrpc: '2.0', method: 'notifications/initialized' })).status, 202);

  assert.match(await (await fetch(editorUrl)).text(), /bridge\.js/);
  assert.equal(await get(editorUrl, { Host: 'attacker.example:8290' }), 403);
  assert.equal(await get(editorUrl, { Origin: 'https://attacker.example' }), 403);
  assert.equal(await get(`${editorUrl}..%2f..%2fCMakeCache.txt`), 404);
});
