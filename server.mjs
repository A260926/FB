import { readFile } from 'node:fs/promises';
import { createServer as createHttpServer } from 'node:http';
import { dirname, extname, join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { createSimulation, viewOf } from './src/sim.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const PUBLIC_DIR = join(HERE, 'public');
const FIXTURE_PATH = join(HERE, 'fixtures', 'cues.json');

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
};

export async function loadFixture() {
  return JSON.parse(await readFile(FIXTURE_PATH, 'utf8'));
}

export function createSession(fixture) {
  let show = fixture.show;
  let deviceReplies = fixture.deviceReplies || [];
  let baseGeneration = 0;
  let simulation = makeSimulation();
  let lastCommands = [];
  let lastEventCommands = [];

  function makeSimulation() {
    const sim = createSimulation(show, deviceReplies);
    if (baseGeneration > 0) sim.state.generation = baseGeneration;
    return sim;
  }  // A reload is a new run generation: the old simulation is discarded, so
  // pending receipts from the previous run can never reach the new one.
  function reload() {
    baseGeneration = simulation.state.generation + 1;
    simulation = makeSimulation();
    lastCommands = [];
    lastEventCommands = [];
  }

  function snapshot(extra = {}) {    return {
      view: simulation.view(),
      commands: lastCommands,
      eventCommands: lastEventCommands,
      pendingJobs: simulation.pendingJobs,
      ...extra,
    };
  }

  return {
    get simulation() {
      return simulation;
    },
    state() {
      return snapshot();
    },
    reset(payload = {}) {
      if (payload.show) show = payload.show;
      if (payload.deviceReplies) deviceReplies = payload.deviceReplies;
      reload();
      return snapshot({ reloaded: true, generation: simulation.state.generation });
    },
    load(payload = {}) {
      if (!payload.show) throw new Error('show is required');
      show = payload.show;
      if (payload.deviceReplies) deviceReplies = payload.deviceReplies;
      reload();
      return snapshot({ reloaded: true, generation: simulation.state.generation });
    },
    event(payload = {}) {
      if (!payload.event || typeof payload.event !== 'object') {
        throw new Error('event is required');
      }
      const result = simulation.apply(payload.event);
      lastCommands = result.commands;
      lastEventCommands = result.eventCommands;
      return snapshot({ event: payload.event });
    },
    device(payload = {}) {
      if (!payload.device) throw new Error('device is required');
      simulation.setDeviceFailure(payload.device, payload.fail === true);
      lastCommands = [];
      lastEventCommands = [];
      return snapshot();
    },
  };
}

/**
 * Plain request dispatcher, separated from the socket so it can be exercised
 * without binding a port (useful in restricted test sandboxes).
 */
export async function handleRequest(session, request) {
  const method = (request.method || 'GET').toUpperCase();
  const url = new URL(request.url || '/', 'http://localhost');
  const path = url.pathname;
  let body = request.body ?? {};
  if (typeof body === 'string') {
    try {
      body = body.length ? JSON.parse(body) : {};
    } catch {
      return { status: 400, body: { error: 'invalid JSON body' } };
    }
  }

  try {
    if (path === '/api/state' && method === 'GET') {
      return { status: 200, body: session.state() };
    }
    if (path === '/api/reset' && method === 'POST') {
      return { status: 200, body: session.reset(body) };
    }
    if (path === '/api/load' && method === 'POST') {
      return { status: 200, body: session.load(body) };
    }
    if (path === '/api/event' && method === 'POST') {
      return { status: 200, body: session.event(body) };
    }
    if (path === '/api/device' && method === 'POST') {
      return { status: 200, body: session.device(body) };
    }
    if (path === '/fixtures/cues.json' && method === 'GET') {
      return { status: 200, body: await loadFixture() };
    }
    if (path === '/' || path === '/index.html') {
      return { status: 200, file: join(PUBLIC_DIR, 'index.html') };
    }
    if (path.startsWith('/public/') || path.startsWith('/src/')) {
      const parts = path.slice(1).split('/').filter(Boolean);
      if (parts.some((part) => part.includes('..'))) {
        return { status: 404, body: { error: 'not found' } };
      }
      return { status: 200, file: join(HERE, ...parts) };
    }
    if (path === '/app.js' || path === '/style.css') {
      return { status: 200, file: join(PUBLIC_DIR, path.slice(1)) };
    }
    return { status: 404, body: { error: `no route for ${method} ${path}` } };
  } catch (error) {
    return { status: 400, body: { error: error.message } };
  }
}

export function createServer(session = null) {
  return createHttpServer(async (req, res) => {
    const chunks = [];
    for await (const chunk of req) chunks.push(chunk);
    const raw = Buffer.concat(chunks).toString('utf8');
    const current = session || (await defaultSession());
    const result = await handleRequest(current, {
      method: req.method,
      url: req.url,
      body: raw,
    });
    res.statusCode = result.status;
    if (result.file) {
      try {
        const data = await readFile(result.file);
        res.setHeader('Content-Type', MIME[extname(result.file)] || 'application/octet-stream');
        res.end(data);
      } catch {
        res.statusCode = 404;
        res.end('not found');
      }
      return;
    }
    res.setHeader('Content-Type', 'application/json; charset=utf-8');
    res.end(JSON.stringify(result.body));
  });
}

let cachedDefault = null;
async function defaultSession() {
  if (!cachedDefault) cachedDefault = createSession(await loadFixture());
  return cachedDefault;
}

const isMain =
  process.argv[1] && import.meta.url === pathToFileURL(resolve(process.argv[1])).href;
if (isMain) {
  const port = Number(process.env.PORT || 4173);
  const session = createSession(await loadFixture());
  const server = createServer(session);
  server.listen(port, '127.0.0.1', () => {
    console.log(`Prompt console: http://127.0.0.1:${port}/`);
  });
  const shutdown = () => server.close(() => process.exit(0));
  process.on('SIGINT', shutdown);
  process.on('SIGTERM', shutdown);
}

export { viewOf };
