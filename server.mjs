// Node service for the offline probability workbench.
//
// Responsibilities:
//   * persist saved network models (each save creates a version)
//   * run inference on request and persist query versions for later review
//   * serve the static browser workbench from ./public
//
// Only Node built-ins are used.

import http from 'node:http';
import path from 'node:path';
import { readFile, mkdir, rename, writeFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import { randomUUID } from 'node:crypto';
import { inferNetwork, validateNetwork } from './src/core.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const PUBLIC_DIR = path.join(HERE, 'public');
const MAX_BODY_BYTES = 4 * 1024 * 1024;

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.ico': 'image/x-icon',
};

class HttpError extends Error {
  constructor(status, message, errors = []) {
    super(message);
    this.status = status;
    this.errors = errors;
  }
}

function clone(value) {
  return JSON.parse(JSON.stringify(value));
}

function nowIso() {
  return new Date().toISOString();
}

// ---------------------------------------------------------------------------
// Persistent store
// ---------------------------------------------------------------------------

export class Store {
  constructor(filePath) {
    this.filePath = filePath;
    this.data = { models: {}, queries: {}, counters: { models: 0, queries: 0 } };
    this.loaded = false;
    this.writeChain = Promise.resolve();
  }

  async load() {
    if (this.loaded) return;
    this.loaded = true;
    if (!this.filePath) return;
    try {
      const raw = await readFile(this.filePath, 'utf8');
      const parsed = JSON.parse(raw);
      if (parsed && typeof parsed === 'object') {
        this.data = {
          models: parsed.models || {},
          queries: parsed.queries || {},
          counters: parsed.counters || { models: 0, queries: 0 },
        };
      }
    } catch (error) {
      if (error.code !== 'ENOENT') throw error;
      // First run: empty store.
    }
  }

  persist() {
    if (!this.filePath) return Promise.resolve();
    this.writeChain = this.writeChain.then(async () => {
      await mkdir(path.dirname(this.filePath), { recursive: true });
      const temp = `${this.filePath}.${randomUUID()}.tmp`;
      await writeFile(temp, JSON.stringify(this.data, null, 2));
      await rename(temp, this.filePath);
    });
    return this.writeChain;
  }

  nextModelVersion() {
    this.data.counters.models += 1;
    return this.data.counters.models;
  }

  nextQueryVersion() {
    this.data.counters.queries += 1;
    return this.data.counters.queries;
  }

  listModels() {
    return Object.values(this.data.models)
      .sort((a, b) => b.updatedAt.localeCompare(a.updatedAt))
      .map((entry) => ({
        id: entry.id,
        version: entry.version,
        name: entry.name,
        updatedAt: entry.updatedAt,
        variableCount: entry.network.variables.length,
        versions: entry.versions.length,
      }));
  }

  getModel(id) {
    return this.data.models[id] || null;
  }

  getModelVersion(id, version) {
    const entry = this.data.models[id];
    if (!entry) return null;
    return entry.versions.find((item) => item.version === version) || null;
  }

  async saveModel(model) {
    const timestamp = nowIso();
    const existing = model.id ? this.data.models[model.id] : null;
    const id = existing ? existing.id : randomUUID();
    const version = (existing ? existing.version : 0) + 1;
    const name = model.name || existing?.name || '未命名模型';
    const snapshot = { version, name, network: clone(model.network), savedAt: timestamp };
    const entry = {
      id,
      version,
      name,
      network: snapshot.network,
      versions: existing ? existing.versions.concat(snapshot) : [snapshot],
      createdAt: existing ? existing.createdAt : timestamp,
      updatedAt: timestamp,
    };
    this.data.models[id] = entry;
    await this.persist();
    return entry;
  }

  listQueries(modelId) {
    return Object.values(this.data.queries)
      .filter((entry) => (modelId ? entry.modelId === modelId : true))
      .sort((a, b) => b.createdAt.localeCompare(a.createdAt))
      .map((entry) => ({
        id: entry.id,
        modelId: entry.modelId,
        modelVersion: entry.modelVersion,
        sequence: entry.sequence,
        status: entry.result.status,
        query: entry.request.query,
        createdAt: entry.createdAt,
      }));
  }

  getQuery(id) {
    return this.data.queries[id] || null;
  }

  async saveQuery(modelEntry, request, result) {
    const sequence = this.data.counters.queries + 1;
    this.data.counters.queries = sequence;
    const entry = {
      id: randomUUID(),
      modelId: modelEntry.id,
      modelVersion: modelEntry.version,
      sequence,
      request: clone(request),
      result,
      createdAt: nowIso(),
    };
    this.data.queries[entry.id] = entry;
    await this.persist();
    return entry;
  }
}

// ---------------------------------------------------------------------------
// Inference request handling
// ---------------------------------------------------------------------------

function buildInferenceInput(modelEntry, body) {
  const spec = body && typeof body === 'object' ? body : {};
  const network = clone(modelEntry.network);
  const merged = {
    ...network,
    query: spec.query !== undefined ? spec.query : network.query,
    evidence: spec.evidence !== undefined ? spec.evidence : network.evidence,
    eliminationOrder:
      spec.eliminationOrder !== undefined ? spec.eliminationOrder : network.eliminationOrder,
    maxFactorEntries:
      spec.maxFactorEntries !== undefined ? spec.maxFactorEntries : network.maxFactorEntries,
  };
  return merged;
}

function summarizeResult(result) {
  return {
    status: result.status,
    joint: result.joint,
    marginals: result.marginals,
    evidenceMass: result.evidenceMass,
    trace: result.trace,
    errors: result.errors,
    reason: result.reason,
  };
}

// ---------------------------------------------------------------------------
// HTTP plumbing
// ---------------------------------------------------------------------------

async function readJsonBody(req) {
  let total = 0;
  const chunks = [];
  for await (const chunk of req) {
    total += chunk.length;
    if (total > MAX_BODY_BYTES) {
      throw new HttpError(413, 'request body is too large');
    }
    chunks.push(chunk);
  }
  if (chunks.length === 0) return {};
  const text = Buffer.concat(chunks).toString('utf8');
  try {
    const parsed = JSON.parse(text);
    if (parsed === null || typeof parsed !== 'object' || Array.isArray(parsed)) {
      throw new HttpError(400, 'request body must be a JSON object');
    }
    return parsed;
  } catch (error) {
    if (error instanceof HttpError) throw error;
    throw new HttpError(400, 'request body must be valid JSON', [error.message]);
  }
}

function sendJson(res, status, payload) {
  const body = JSON.stringify(payload);
  res.statusCode = status;
  res.setHeader('content-type', 'application/json; charset=utf-8');
  res.setHeader('content-length', Buffer.byteLength(body));
  res.setHeader('cache-control', 'no-store');
  res.end(body);
}

function sendError(res, error) {
  const status = error instanceof HttpError ? error.status : 500;
  sendJson(res, status, {
    error: error instanceof HttpError ? error.message : 'internal server error',
    errors: error instanceof HttpError ? error.errors : [],
  });
}

async function sendStatic(res, urlPath) {
  let relative = urlPath === '/' ? '/index.html' : urlPath;
  const resolved = path.join(PUBLIC_DIR, path.normalize(relative));
  if (!resolved.startsWith(PUBLIC_DIR)) {
    throw new HttpError(403, 'forbidden path');
  }
  let filePath = resolved;
  try {
    await readFile(filePath);
  } catch (error) {
    if (error.code !== 'ENOENT') throw error;
    throw new HttpError(404, 'not found');
  }
  const body = await readFile(filePath);
  res.statusCode = 200;
  res.setHeader('content-type', MIME[path.extname(filePath)] || 'application/octet-stream');
  res.setHeader('content-length', body.length);
  res.setHeader('cache-control', 'no-cache');
  res.end(body);
}

// -----------------------------------------------------------------------------------------------------------------------------------------
// Route table.  Every route receives (req, res, context) and may throw an
// HttpError; the dispatcher converts those into JSON error responses.
// -----------------------------------------------------------------------------------------------------------------------------------------

async function route(req, res, context) {
  const url = new URL(req.url, 'http://localhost');
  const segments = url.pathname.split('/').filter(Boolean);

  if (url.pathname === '/api/health') {
    return sendJson(res, 200, { ok: true });
  }

  if (segments[0] !== 'api') {
    if (req.method !== 'GET' && req.method !== 'HEAD') {
      throw new HttpError(405, 'method not allowed');
    }
    return sendStatic(res, url.pathname);
  }

  const store = context.store;
  await store.load();

  // POST /api/infer  -- run without persisting
  if (segments.length === 2 && segments[1] === 'infer' && req.method === 'POST') {
    const body = await readJsonBody(req);
    const network = body.network;
    if (!network || typeof network !== 'object') {
      throw new HttpError(400, 'body.network is required', ['body.network: must be an object']);
    }
    const result = inferNetwork(network);
    return sendJson(res, 200, { result: summarizeResult(result) });
  }

  // /api/models
  if (segments.length === 2 && segments[1] === 'models') {
    if (req.method === 'GET') {
      return sendJson(res, 200, { models: store.listModels() });
    }
    if (req.method === 'POST') {
      const body = await readJsonBody(req);
      const network = body.network;
      if (!network || typeof network !== 'object') {
        throw new HttpError(400, 'body.network is required', ['body.network: must be an object']);
      }
      const errors = validateNetwork(network);
      if (errors.length > 0) {
        throw new HttpError(400, 'network is invalid', errors);
      }
      if (body.id !== undefined) {
        if (typeof body.id !== 'string' || !store.getModel(body.id)) {
          throw new HttpError(404, `model "${body.id}" not found`);
        }
      }
      const entry = await store.saveModel({
        id: body.id,
        name: typeof body.name === 'string' ? body.name : undefined,
        network,
      });
      return sendJson(res, 201, { model: entry });
    }
    throw new HttpError(405, 'method not allowed');
  }

  // /api/models/:id
  if (segments.length === 3 && segments[1] === 'models' && req.method === 'GET') {
    const entry = store.getModel(segments[2]);
    if (!entry) throw new HttpError(404, 'model not found');
    return sendJson(res, 200, { model: entry });
  }

  // /api/models/:id/versions/:version
  if (segments.length === 5 && segments[1] === 'models' && segments[3] === 'versions' && req.method === 'GET') {
    const version = Number(segments[4]);
    const entry = store.getModelVersion(segments[2], version);
    if (!entry) throw new HttpError(404, 'model version not found');
    return sendJson(res, 200, { model: store.getModel(segments[2]), version: entry });
  }

  // /api/models/:id/infer  -- run against a saved model without persisting
  if (segments.length === 4 && segments[1] === 'models' && segments[3] === 'infer' && req.method === 'POST') {
    const entry = store.getModel(segments[2]);
    if (!entry) throw new HttpError(404, 'model not found');
    const body = await readJsonBody(req);
    const input = buildInferenceInput(entry, body);
    const result = inferNetwork(input);
    return sendJson(res, 200, {
      modelId: entry.id,
      modelVersion: entry.version,
      input,
      result: summarizeResult(result),
    });
  }

  // /api/models/:id/queries -- run and persist a query version
  if (segments.length === 4 && segments[1] === 'models' && segments[3] === 'queries') {
    const entry = store.getModel(segments[2]);
    if (!entry) throw new HttpError(404, 'model not found');
    if (req.method === 'POST') {
      const body = await readJsonBody(req);
      const input = buildInferenceInput(entry, body);
      const result = inferNetwork(input);
      const saved = await store.saveQuery(entry, input, summarizeResult(result));
      return sendJson(res, 201, {
        query: {
          id: saved.id,
          modelId: saved.modelId,
          modelVersion: saved.modelVersion,
          sequence: saved.sequence,
          request: saved.request,
          result: saved.result,
          createdAt: saved.createdAt,
        },
      });
    }
    if (req.method === 'GET') {
      return sendJson(res, 200, { queries: store.listQueries(entry.id) });
    }
    throw new HttpError(405, 'method not allowed');
  }

  // /api/queries  -- list all saved query versions
  if (segments.length === 2 && segments[1] === 'queries' && req.method === 'GET') {
    return sendJson(res, 200, { queries: store.listQueries(url.searchParams.get('modelId') || undefined) });
  }

  // /api/queries/:id -- review a saved query version
  if (segments.length === 3 && segments[1] === 'queries' && req.method === 'GET') {
    const entry = store.getQuery(segments[2]);
    if (!entry) throw new HttpError(404, 'query version not found');
    return sendJson(res, 200, { query: entry });
  }

  throw new HttpError(404, 'not found');
}

/**
 * Build the request handler.  `storePath` may be null to keep the store
 * in memory (used by tests).
 */
export function createRequestHandler({ storePath = null } = {}) {
  const store = new Store(storePath);
  return async function handler(req, res) {
    try {
      await route(req, res, { store });
    } catch (error) {
      if (res.headersSent) {
        res.destroy();
        return;
      }
      sendError(res, error);
    }
  };
}

export function createServer(options = {}) {
  return http.createServer(createRequestHandler(options));
}

export function defaultStorePath() {
  return path.join(HERE, 'data', 'store.json');
}

const isMain = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);

if (isMain) {
  const port = Number(process.env.PORT || 8787);
  const host = process.env.HOST || '127.0.0.1';
  const storePath = process.env.STORE_PATH || defaultStorePath();
  const server = createServer({ storePath });
  server.on('error', (error) => {
    if (error.code === 'EPERM' || error.code === 'EACCES') {
      console.error(
        `cannot listen on ${host}:${port} (${error.code}). ` +
          'If this machine or sandbox forbids local port binding, allow it in the environment ' +
          'or start the server where listening is permitted; the tests drive the same handler in memory.',
      );
    } else {
      console.error(`server error: ${error.code || ''} ${error.message}`);
    }
    process.exitCode = 1;
  });
  server.listen(port, host, () => {
    // eslint-disable-next-line no-console
    console.log(`probability workbench listening on http://${host}:${port}`);
    console.log(`model store: ${storePath}`);
  });
}
