// Tiny Node-only HTTP service for the LDPC teaching workbench.
// It serves the static UI from ./public and persists named experiment
// versions (complete input + schedule) under a data directory as JSON.
//
// No framework, no external service: node:http, node:fs and node:path only.

import { createServer as createHttpServer } from 'node:http';
import { promises as fs } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { validateLDPCInput } from './src/core.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const DEFAULT_PUBLIC_DIR = path.join(HERE, 'public');
const DEFAULT_DATA_DIR = path.join(HERE, 'data');
const MAX_BODY_BYTES = 256 * 1024;

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.ico': 'image/x-icon',
};

function sendJson(res, status, payload) {
  const body = JSON.stringify(payload);
  res.writeHead(status, {
    'content-type': 'application/json; charset=utf-8',
    'content-length': Buffer.byteLength(body),
    'cache-control': 'no-store',
  });
  res.end(body);
}

function sendText(res, status, text) {
  res.writeHead(status, {
    'content-type': 'text/plain; charset=utf-8',
    'content-length': Buffer.byteLength(text),
    'cache-control': 'no-store',
  });
  res.end(text);
}

async function readJsonBody(req) {
  const chunks = [];
  let size = 0;
  for await (const chunk of req) {
    size += chunk.length;
    if (size > MAX_BODY_BYTES) {
      const err = new Error('request body too large');
      err.status = 413;
      throw err;
    }
    chunks.push(chunk);
  }
  if (chunks.length === 0) return {};
  const raw = Buffer.concat(chunks).toString('utf8');
  try {
    return JSON.parse(raw);
  } catch {
    const err = new Error('request body is not valid JSON');
    err.status = 400;
    throw err;
  }
}

function isPlainObject(v) {
  return v !== null && typeof v === 'object' && !Array.isArray(v);
}

// Version ids double as file names, so keep them strictly shaped.
function validVersionId(id) {
  return typeof id === 'string' && /^[A-Za-z0-9_-]{1,64}$/.test(id);
}

async function ensureDataDir(dataDir) {
  await fs.mkdir(dataDir, { recursive: true });
}

async function listVersions(dataDir) {
  await ensureDataDir(dataDir);
  const entries = await fs.readdir(dataDir);
  const versions = [];
  for (const name of entries) {
    if (!name.endsWith('.json')) continue;
    const file = path.join(dataDir, name);
    try {
      const parsed = JSON.parse(await fs.readFile(file, 'utf8'));
      versions.push({
        id: parsed.id,
        name: parsed.name,
        savedAt: parsed.savedAt,
        schedule: parsed.input.schedule,
        summary: parsed.summary,
      });
    } catch {
      // Ignore unreadable files rather than taking down the listing.
    }
  }
  versions.sort((a, b) => (a.savedAt < b.savedAt ? 1 : a.savedAt > b.savedAt ? -1 : 0));
  return versions;
}

async function readVersion(dataDir, id) {
  const file = path.join(dataDir, `${id}.json`);
  try {
    return JSON.parse(await fs.readFile(file, 'utf8'));
  } catch (err) {
    if (err.code === 'ENOENT') return null;
    throw err;
  }
}

async function writeVersion(dataDir, record) {
  await ensureDataDir(dataDir);
  const file = path.join(dataDir, `${record.id}.json`);
  await fs.writeFile(file, JSON.stringify(record, null, 2), 'utf8');
}

function makeVersionId() {
  const stamp = Date.now().toString(36);
  const rand = Math.random().toString(36).slice(2, 8);
  return `v_${stamp}_${rand}`;
}

// Static files come from two places: the UI under ./public, and the shared
// decoder module under ./src (so the browser runs the same code as the tests).
async function serveStatic(publicDir, reqPath, res) {
  let decoded;
  try {
    decoded = decodeURIComponent(reqPath);
  } catch {
    sendText(res, 400, 'bad path');
    return;
  }
  const rel = decoded === '/' ? '/index.html' : decoded;
  let resolved;
  let root;
  if (rel.startsWith('/src/')) {
    resolved = path.resolve(publicDir, '..', `.${rel}`);
    root = path.resolve(publicDir, '..', 'src');
  } else if (rel.startsWith('/public/')) {
    resolved = path.resolve(publicDir, `.${rel.slice('/public'.length)}`);
    root = path.resolve(publicDir);
  } else {
    resolved = path.resolve(publicDir, `.${rel}`);
    root = path.resolve(publicDir);
  }
  if (!resolved.startsWith(root + path.sep) && resolved !== path.join(root, 'index.html')) {
    sendText(res, 403, 'forbidden');
    return;
  }
  try {
    const stat = await fs.stat(resolved);
    if (!stat.isFile()) {
      sendText(res, 404, 'not found');
      return;
    }
    const ext = path.extname(resolved).toLowerCase();
    const body = await fs.readFile(resolved);
    res.writeHead(200, {
      'content-type': MIME[ext] || 'application/octet-stream',
      'content-length': body.length,
      'cache-control': 'no-cache',
    });
    res.end(body);
  } catch (err) {
    if (err.code === 'ENOENT') {
      sendText(res, 404, 'not found');
      return;
    }
    throw err;
  }
}

export function createServer(options = {}) {
  const publicDir = path.resolve(options.publicDir || DEFAULT_PUBLIC_DIR);
  const dataDir = path.resolve(options.dataDir || DEFAULT_DATA_DIR);

  const server = createHttpServer((req, res) => {
    handleRequest(req, res, { publicDir, dataDir }).catch((err) => {
      const status = err && err.status ? err.status : 500;
      sendJson(res, status, { error: err && err.message ? err.message : 'internal error' });
    });
  });
  return server;
}

// The raw request handler, exported so tests can drive the API end to end
// without binding a socket (some sandboxes forbid local port binding).
export async function handleRequest(req, res, { publicDir, dataDir }) {
  const url = new URL(req.url || '/', 'http://localhost');
  const pathname = url.pathname;
  // Exposed for tests that exercise the HTTP layer without binding a socket.

  if (pathname === '/api/versions') {
    if (req.method === 'GET') {
      sendJson(res, 200, { versions: await listVersions(dataDir) });
      return;
    }
    if (req.method === 'POST') {
      const body = await readJsonBody(req);
      if (!isPlainObject(body) || !isPlainObject(body.input)) {
        sendJson(res, 400, { error: 'body must be {name?, input}' });
        return;
      }
      const check = validateLDPCInput(body.input);
      if (!check.ok) {
        sendJson(res, 400, { error: 'invalid input', errors: check.errors });
        return;
      }
      const name = typeof body.name === 'string' && body.name.trim() ? body.name.trim().slice(0, 120) : '未命名实验';
      const record = {
        id: makeVersionId(),
        name,
        savedAt: new Date().toISOString(),
        // Bind the full input, including schedule, to the saved version.
        input: body.input,
        summary: isPlainObject(body.summary) ? body.summary : null,
      };
      await writeVersion(dataDir, record);
      sendJson(res, 201, { version: record });
      return;
    }
    sendJson(res, 405, { error: 'method not allowed' });
    return;
  }

  const versionMatch = pathname.match(/^\/api\/versions\/([^/]+)$/);
  if (versionMatch) {
    const id = versionMatch[1];
    if (!validVersionId(id)) {
      sendJson(res, 400, { error: 'bad version id' });
      return;
    }
    if (req.method === 'GET') {
      const record = await readVersion(dataDir, id);
      if (!record) {
        sendJson(res, 404, { error: 'version not found' });
        return;
      }
      sendJson(res, 200, { version: record });
      return;
    }
    if (req.method === 'DELETE') {
      const file = path.join(dataDir, `${id}.json`);
      try {
        await fs.unlink(file);
        sendJson(res, 200, { ok: true });
      } catch (err) {
        if (err.code === 'ENOENT') sendJson(res, 404, { error: 'version not found' });
        else throw err;
      }
      return;
    }
    sendJson(res, 405, { error: 'method not allowed' });
    return;
  }

  if (pathname.startsWith('/api/')) {
    sendJson(res, 404, { error: 'unknown endpoint' });
    return;
  }

  if (req.method !== 'GET' && req.method !== 'HEAD') {
    sendText(res, 405, 'method not allowed');
    return;
  }
  await serveStatic(publicDir, pathname, res);
}

const isMain = (() => {
  try {
    return process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
  } catch {
    return false;
  }
})();

if (isMain) {
  const port = Number(process.env.PORT || 3000);
  const host = process.env.HOST || '127.0.0.1';
  const dataDir = process.env.LDPC_DATA_DIR ? path.resolve(process.env.LDPC_DATA_DIR) : DEFAULT_DATA_DIR;
  const server = createServer({ dataDir });
  server.listen(port, host, () => {
    // eslint-disable-next-line no-console
    console.log(`LDPC workbench http://${host}:${port}`);
  });
}
