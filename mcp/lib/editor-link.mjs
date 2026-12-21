// The web side: serves the editor with a script added to its page (web/bridge.js), and talks to
// that page: commands go to it as server-sent events, its answers come back as POST requests.
// Also takes MCP requests over HTTP at /mcp.
//
// Listens on this computer only, and refuses requests that a web page elsewhere could send
// through the browser (foreign Host or Origin).

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';

const HOST = '127.0.0.1';
const PORTS_TO_TRY = 20;
const MAX_BODY_BYTES = 64 * 1024 * 1024;
const TYPES = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript',
  '.wasm': 'application/wasm',
  '.svg': 'image/svg+xml',
};

export class EditorLink {
  // `onMessage(text)` answers an MCP message sent over HTTP (null: nothing to answer).
  constructor({ editorDir, bridgeFile, onMessage }) {
    this.editorDir = editorDir;
    this.bridgeFile = bridgeFile;
    this.onMessage = onMessage;
    this.onNewPage = () => {}; // a freshly loaded editor connected (not one that reconnected)
    this.seenPages = new Set(); // ids of the pages that have connected before
    this.pages = []; // open editors, the last one opened last: that one is used
    this.pending = new Map(); // command id -> { page, resolve, reject, timer }
    this.nextId = 1;
  }

  async listen(port) {
    this.server = http.createServer((request, response) => {
      this.#serve(request, response).catch((error) => {
        if (!response.headersSent) response.writeHead(500);
        response.end(String(error.message));
      });
    });
    // Another client's server may already have the port: every client starts its own.
    for (let candidate = port; ; ++candidate) {
      try {
        await new Promise((resolve, reject) => {
          this.server.once('error', reject);
          this.server.listen(candidate, HOST, () => {
            this.server.off('error', reject);
            resolve();
          });
        });
        this.port = candidate;
        this.url = `http://${HOST}:${candidate}/`;
        return;
      } catch (error) {
        if (error.code !== 'EADDRINUSE' || candidate >= port + PORTS_TO_TRY) throw error;
      }
    }
  }

  close() {
    for (const page of this.pages) page.end();
    this.server?.close();
    this.server?.closeAllConnections();
  }

  get connected() {
    return this.pages.length > 0;
  }

  // Runs a command of web/bridge.js in the editor and returns its answer.
  call(command, parameters = {}, timeoutMs = 60000) {
    const page = this.pages.at(-1);
    if (!page) return Promise.reject(new Error('no editor is open'));
    const id = this.nextId++;
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(id);
        reject(new Error(`the editor did not answer "${command}" in ${timeoutMs / 1000} s; is its page still open?`));
      }, timeoutMs);
      this.pending.set(id, { page, resolve, reject, timer });
      page.write(`data: ${JSON.stringify({ id, command, parameters })}\n\n`);
    });
  }

  // Opens the editor in the default browser and waits until it has started.
  async open(timeoutMs = 45000) {
    if (this.connected) return;
    const [program, ...args] = {
      win32: ['cmd', '/c', 'start', '', this.url],
      darwin: ['open', this.url],
    }[process.platform] ?? ['xdg-open', this.url];
    spawn(program, args, { stdio: 'ignore', detached: true }).on('error', () => {}).unref();
    const deadline = Date.now() + timeoutMs;
    while (!this.connected) {
      if (Date.now() > deadline) throw new Error(`the editor did not start; open ${this.url} in a browser with WebGL 2`);
      await new Promise((resolve) => setTimeout(resolve, 200));
    }
  }

  async #serve(request, response) {
    const own = [`${HOST}:${this.port}`, `localhost:${this.port}`];
    const { origin, host } = request.headers;
    if (!own.includes(host) || (origin && !own.includes(origin.replace(/^http:\/\//, '')))) {
      response.writeHead(403).end('Only for pages and programs on this computer');
      return;
    }
    const { pathname, searchParams } = new URL(request.url, this.url);
    if (pathname === '/mcp') await this.#serveMcp(request, response);
    else if (pathname === '/bridge/events') this.#connectPage(searchParams.get('page'), response);
    else if (pathname === '/bridge/answer') await this.#takeAnswer(request, response);
    else this.#serveFile(pathname, response);
  }

  // MCP's "Streamable HTTP" without sessions: every POST is answered with plain JSON.
  async #serveMcp(request, response) {
    if (request.method !== 'POST') {
      response.writeHead(405, { Allow: 'POST' }).end();
      return;
    }
    const answer = await this.onMessage(await readBody(request));
    if (answer === null) response.writeHead(202).end();
    else response.writeHead(200, { 'Content-Type': 'application/json' }).end(JSON.stringify(answer));
  }

  #connectPage(pageId, response) {
    response.writeHead(200, { 'Content-Type': 'text/event-stream', 'Cache-Control': 'no-store' });
    // When the server is started again, the page comes back within this many milliseconds.
    response.write('retry: 2000\n: connected\n\n');
    this.pages.push(response);
    // A proxy or a sleeping computer may drop a silent connection.
    const heartbeat = setInterval(() => response.write(': still here\n\n'), 20000);
    response.on('close', () => {
      clearInterval(heartbeat);
      this.pages = this.pages.filter((page) => page !== response);
      for (const [id, { page, reject, timer }] of this.pending) {
        if (page !== response) continue;
        clearTimeout(timer);
        this.pending.delete(id);
        reject(new Error('the editor was closed or reloaded'));
      }
    });
    if (!this.seenPages.has(pageId)) this.onNewPage();
    this.seenPages.add(pageId);
  }

  async #takeAnswer(request, response) {
    const { id, result, error } = JSON.parse(await readBody(request));
    response.writeHead(204).end();
    const waiting = this.pending.get(id);
    if (!waiting) return;
    clearTimeout(waiting.timer);
    this.pending.delete(id);
    if (error) waiting.reject(new Error(error));
    else waiting.resolve(result);
  }

  #serveFile(pathname, response) {
    const file = pathname === '/bridge.js' ? this.bridgeFile : path.join(this.editorDir, pathname === '/' ? 'index.html' : pathname);
    const allowed = file === this.bridgeFile || path.dirname(file) === path.normalize(this.editorDir);
    if (!allowed || !fs.existsSync(file) || !fs.statSync(file).isFile()) {
      response.writeHead(404).end('Not found');
      return;
    }
    let body = fs.readFileSync(file);
    if (path.basename(file) === 'index.html') {
      // Only the page served here has the bridge; the published one never talks to this server.
      body = body.toString('utf8').replace('</body>', '  <script src="bridge.js"></script>\n</body>');
    }
    response.writeHead(200, {
      'Content-Type': TYPES[path.extname(file)] ?? 'application/octet-stream',
      'Cache-Control': 'no-store',
    });
    response.end(body);
  }
}

async function readBody(request) {
  const chunks = [];
  let size = 0;
  for await (const chunk of request) {
    size += chunk.length;
    if (size > MAX_BODY_BYTES) throw new Error('the request is too big');
    chunks.push(chunk);
  }
  return Buffer.concat(chunks).toString('utf8');
}
