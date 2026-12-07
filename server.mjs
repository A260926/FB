// Rotation workbench HTTP service.
//
// Saves plans and fixed selections, previews candidates and keeps an immutable
// version history. Every applied version stores the crop table that was in
// force when it was applied, so viewing an old version re-evaluates it against
// its own historical table rather than today's table.
//
// No weather, sensors, farm-supply or inventory integration. Synthetic data
// only, straight from fixtures/rotation.json.

import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import { dirname, join, extname, normalize } from 'node:path';
import { randomUUID } from 'node:crypto';
import { planRotation } from './src/core.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));

const JSON_LIMIT = 1_000_000;
const FIXTURE_URL = new URL('./fixtures/rotation.json', import.meta.url);

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.ico': 'image/x-icon',
};

// ---------------------------------------------------------------------------
// Message extraction helpers
// ---------------------------------------------------------------------------

function errorMessages(errors) {
  if (Array.isArray(errors)) {
    return errors
      .map((e) => (typeof e === 'string' ? e : e && typeof e.message === 'string' ? e.message : String(e)))
      .filter(Boolean);
  }
  if (typeof errors === 'string') return [errors];
  return [];
}

class HttpError extends Error {
  constructor(status, message) {
    super(message);
    this.status = status;
  }
}

class ApiError extends HttpError {
  constructor(status, message, messages, extra) {
    super(status, message);
    this.messages = messages;
    this.extra = extra ?? {};
  }
}

// ---------------------------------------------------------------------------
// In-memory state
// ---------------------------------------------------------------------------

/**
 * state = {
 *   current: {
 *     id, baseInput, fixed, plan, result, appliedAt, version (index into history)
 *   } | null,
 *   nextVersion: number,
 *   history: [{ version, input, fixed, plan, result, appliedAt, label, source }]
 * }
 */
function createState() {
  return {
    current: null,
    nextVersion: 1,
    history: [],
  };
}

function deepCopy(value) {
  return JSON.parse(JSON.stringify(value));
}

function isPlainObject(value) {
  return typeof value === 'object' && value !== null && !Array.isArray(value);
}

/** Pull the rotatable "base" portion out of an input, tolerating extra keys. */
function extractBaseInput(input) {
  const base = {};
  const keys = ['seasons', 'nitrogenCap', 'plots', 'crops', 'familyRest', 'waterBudget'];
  for (const key of keys) {
    if (Object.prototype.hasOwnProperty.call(input, key)) base[key] = deepCopy(input[key]);
  }
  return base;
}

function normaliseFixed(fixed) {
  if (fixed === undefined) return [];
  if (!Array.isArray(fixed)) {
    throw new ApiError(400, 'invalid input', ['fixed must be an array'], { reason: 'invalid' });
  }
  return fixed.map((f, index) => {
    if (!isPlainObject(f)) {
      throw new ApiError(400, 'invalid input', [`fixed[${index}] must be an object`], { reason: 'invalid' });
    }
    return {
      plotId: f.plotId,
      season: f.season,
      cropId: f.cropId,
    };
  });
}

// The base table carries no `fixed` key after extraction, so the user's pins
// are the whole fixed set. Keeping duplicates verbatim lets planRotation flag
// same-cell conflicts as invalid instead of the server silently picking one.
function mergeFixed(baseInput, userFixed) {
  const fromBase = Array.isArray(baseInput.fixed) ? deepCopy(baseInput.fixed) : [];
  return [...fromBase, ...userFixed].map((f) => ({ ...f }));
}

function evaluate(baseInput, fixed) {
  const candidate = { ...deepCopy(baseInput), fixed: deepCopy(fixed) };
  const result = planRotation(candidate);
  return { input: candidate, fixed: deepCopy(fixed), result };
}

function publicCurrent(state) {
  if (!state.current) return null;
  return {
    id: state.current.id,
    version: state.current.version,
    input: deepCopy(state.current.input),
    fixed: deepCopy(state.current.fixed),
    plan: deepCopy(state.current.plan),
    result: deepCopy(state.current.result),
    appliedAt: state.current.appliedAt,
  };
}

// ---------------------------------------------------------------------------
// Store operations
// ---------------------------------------------------------------------------

function savePlan(state, body) {
  if (!isPlainObject(body)) {
    throw new ApiError(400, 'invalid input', ['body must be a JSON object'], { reason: 'invalid' });
  }
  const record = state.current;
  let baseInput;
  let userFixed;
  if (isPlainObject(body.input)) {
    baseInput = extractBaseInput(body.input);
    userFixed = normaliseFixed(body.fixed !== undefined ? body.fixed : body.input.fixed);
  } else if (record) {
    baseInput = extractBaseInput(record.input);
    userFixed = normaliseFixed(body.fixed !== undefined ? body.fixed : record.fixed);
  } else {
    throw new ApiError(400, 'invalid input', ['body.input must be a JSON object'], { reason: 'invalid' });
  }

  const evaluated = evaluate(baseInput, mergeFixed(baseInput, userFixed));
  if (evaluated.result.status !== 'ok') {
    // Never store an illegal plan or pretend a partial plan succeeded.
    throw new ApiError(
      422,
      evaluated.result.status === 'invalid' ? 'invalid input' : 'no legal plan',
      errorMessages(evaluated.result.errors),
      { reason: evaluated.result.status, result: evaluated.result },
    );
  }

  const version = state.nextVersion++;
  const entry = {
    version,
    id: randomUUID(),
    input: deepCopy(evaluated.input),
    fixed: deepCopy(evaluated.fixed),
    plan: deepCopy(evaluated.result.plan),
    result: deepCopy(evaluated.result),
    appliedAt: new Date().toISOString(),
    label: typeof body.label === 'string' ? body.label : `方案 v${version}`,
    source: 'save',
  };

  state.history.push(entry);
  state.current = {
    id: entry.id,
    version: entry.version,
    input: deepCopy(entry.input),
    fixed: deepCopy(entry.fixed),
    plan: deepCopy(entry.plan),
    result: deepCopy(entry.result),
    appliedAt: entry.appliedAt,
  };

  return { saved: true, current: publicCurrent(state), history: publicHistory(state) };
}

/**
 * Preview never mutates the applied plan: it plans the current input under the
 * supplied fixed set and returns a candidate plus a diff against the applied
 * plan (if any). The applied plan stays exactly as it was.
 */
function previewPlan(state, body) {
  if (!isPlainObject(body)) {
    throw new ApiError(400, 'invalid input', ['body must be a JSON object'], { reason: 'invalid' });
  }
  const record = state.current;

  let baseInput;
  if (isPlainObject(body.input)) {
    baseInput = extractBaseInput(body.input);
  } else if (record) {
    baseInput = extractBaseInput(record.input);
  } else {
    throw new ApiError(400, 'invalid input', ['body.input must be a JSON object when no plan is applied'], {
      reason: 'invalid',
    });
  }
  const userFixed = normaliseFixed(
    body.fixed !== undefined
      ? body.fixed
      : isPlainObject(body.input)
        ? body.input.fixed
        : record
          ? record.fixed
          : [],
  );

  const evaluated = evaluate(baseInput, mergeFixed(baseInput, userFixed));
  return {
    applied: record
      ? {
          version: record.version,
          plan: deepCopy(record.plan),
          totalYield: record.result.totalYield,
          totalWater: record.result.totalWater,
          fixed: deepCopy(record.fixed),
        }
      : null,
    candidate: {
      status: evaluated.result.status,
      plan: deepCopy(evaluated.result.plan),
      totalYield: evaluated.result.totalYield,
      totalWater: evaluated.result.totalWater,
      fixed: deepCopy(evaluated.fixed),
      errors: errorMessages(evaluated.result.errors),
      input: deepCopy(evaluated.input),
    },
    diff: record ? diffPlans(record.plan, evaluated.result.plan) : null,
  };
}

function diffPlans(appliedPlan, candidatePlan) {
  const diff = { changed: [], added: [], removed: [] };
  const applied = appliedPlan ?? [];
  const candidate = candidatePlan ?? [];
  const appliedByCell = new Map();
  for (const cell of applied) appliedByCell.set(`${cell.plotId}\u0000${cell.season}`, cell);
  const candidateByCell = new Map();
  for (const cell of candidate) candidateByCell.set(`${cell.plotId}\u0000${cell.season}`, cell);

  for (const [key, cell] of candidateByCell) {
    if (!appliedByCell.has(key)) {
      diff.added.push(deepCopy(cell));
      continue;
    }
    const before = appliedByCell.get(key);
    if (
      before.cropId !== cell.cropId ||
      before.nitrogenBefore !== cell.nitrogenBefore ||
      before.nitrogenAfter !== cell.nitrogenAfter
    ) {
      diff.changed.push({
        plotId: cell.plotId,
        season: cell.season,
        from: { cropId: before.cropId, nitrogenBefore: before.nitrogenBefore, nitrogenAfter: before.nitrogenAfter },
        to: { cropId: cell.cropId, nitrogenBefore: cell.nitrogenBefore, nitrogenAfter: cell.nitrogenAfter },
      });
    }
  }
  for (const [key, cell] of appliedByCell) {
    if (!candidateByCell.has(key)) diff.removed.push(deepCopy(cell));
  }
  return diff;
}

/**
 * Apply the previewed fixed set (or a supplied one) as a new immutable version.
 * With no plan yet, a supplied input becomes the first version. The applied
 * version keeps the crop table used at apply time.
 */
function applyPlan(state, body) {
  if (!isPlainObject(body)) {
    throw new ApiError(400, 'invalid input', ['body must be a JSON object'], { reason: 'invalid' });
  }
  const record = state.current;

  let baseInput;
  if (isPlainObject(body.input)) {
    baseInput = extractBaseInput(body.input);
  } else if (record) {
    baseInput = extractBaseInput(record.input);
  } else {
    throw new ApiError(400, 'invalid input', ['body.input must be a JSON object when no plan is applied'], {
      reason: 'invalid',
    });
  }
  const userFixed = normaliseFixed(body.fixed !== undefined ? body.fixed : (record ? record.fixed : []));
  const evaluated = evaluate(baseInput, mergeFixed(baseInput, userFixed));

  if (evaluated.result.status !== 'ok') {
    throw new ApiError(
      422,
      evaluated.result.status === 'invalid' ? 'invalid input' : 'no legal plan',
      errorMessages(evaluated.result.errors),
      { reason: evaluated.result.status, result: evaluated.result },
    );
  }

  const version = state.nextVersion++;
  const entry = {
    version,
    id: randomUUID(),
    input: deepCopy(evaluated.input),
    fixed: deepCopy(evaluated.fixed),
    plan: deepCopy(evaluated.result.plan),
    result: deepCopy(evaluated.result),
    appliedAt: new Date().toISOString(),
    label: typeof body.label === 'string' ? body.label : `方案 v${version}`,
    source: 'apply',
  };
  state.history.push(entry);
  state.current = {
    id: entry.id,
    version: entry.version,
    input: deepCopy(entry.input),
    fixed: deepCopy(entry.fixed),
    plan: deepCopy(entry.plan),
    result: deepCopy(entry.result),
    appliedAt: entry.appliedAt,
  };

  return {
    applied: true,
    current: publicCurrent(state),
    history: publicHistory(state),
  };
}

/**
 * Undo the most recent applied change. Once the stack is empty the state is
 * empty too: there is no original immutable plan to fall back to, and inventing
 * one would misrepresent history.
 */
function undo(state) {
  if (state.history.length === 0) {
    throw new ApiError(409, 'nothing to undo', ['没有可撤销的已应用更改'], { reason: 'nothing_to_undo' });
  }
  if (state.history.length === 1) {
    const removed = state.history.pop();
    state.current = null;
    return {
      undone: true,
      removedVersion: removed.version,
      current: null,
      history: [],
      note: '已撤销最后一个方案，工作区为空',
    };
  }
  const removed = state.history.pop();
  const previous = state.history[state.history.length - 1];
  state.current = {
    id: previous.id,
    version: previous.version,
    input: deepCopy(previous.input),
    fixed: deepCopy(previous.fixed),
    plan: deepCopy(previous.plan),
    result: deepCopy(previous.result),
    appliedAt: previous.appliedAt,
  };
  return {
    undone: true,
    removedVersion: removed.version,
    current: publicCurrent(state),
    history: publicHistory(state),
  };
}

/**
 * View an old version exactly as it was: its own stored input (including the
 * crop table from that time) is re-planned, never the current table.
 */
function viewVersion(state, version) {
  const entry = state.history.find((h) => h.version === version);
  if (!entry) {
    throw new ApiError(404, 'version not found', [`版本 ${version} 不存在`], { reason: 'not_found' });
  }
  // Evaluate against the stored historical table on every view, so the
  // reported numbers are produced by the old table rather than copied or
  // recomputed from today's crops.
  const evaluated = planRotation(deepCopy(entry.input));
  return {
    version: entry.version,
    id: entry.id,
    appliedAt: entry.appliedAt,
    label: entry.label,
    source: entry.source,
    input: deepCopy(entry.input),
    recordedPlan: deepCopy(entry.plan),
    recordedResult: deepCopy(entry.result),
    replay: {
      status: evaluated.status,
      plan: evaluated.plan,
      totalYield: evaluated.totalYield,
      totalWater: evaluated.totalWater,
      errors: errorMessages(evaluated.errors),
    },
  };
}

function publicHistory(state) {
  return state.history.map((entry) => ({
    version: entry.version,
    id: entry.id,
    appliedAt: entry.appliedAt,
    label: entry.label,
    source: entry.source,
    totalYield: entry.result.totalYield,
    totalWater: entry.result.totalWater,
    fixed: deepCopy(entry.fixed),
  }));
}

function resetState(state) {
  state.current = null;
  state.nextVersion = 1;
  state.history = [];
  return { reset: true };
}

// ---------------------------------------------------------------------------
// Fixture
// ---------------------------------------------------------------------------

async function loadFixture() {
  const text = await readFile(FIXTURE_URL, 'utf8');
  return JSON.parse(text);
}

// ---------------------------------------------------------------------------
// HTTP plumbing
// ---------------------------------------------------------------------------

function sendJson(res, status, payload) {
  const body = JSON.stringify(payload);
  res.statusCode = status;
  res.setHeader('content-type', 'application/json; charset=utf-8');
  res.setHeader('cache-control', 'no-store');
  res.setHeader('content-length', Buffer.byteLength(body));
  res.end(body);
}

async function readJsonBody(req) {
  const chunks = [];
  let size = 0;
  for await (const chunk of req) {
    size += chunk.length;
    if (size > JSON_LIMIT) {
      throw new ApiError(413, 'payload too large', ['请求体过大'], { reason: 'too_large' });
    }
    chunks.push(chunk);
  }
  if (chunks.length === 0) return {};
  const text = Buffer.concat(chunks).toString('utf8');
  if (text.trim() === '') return {};
  try {
    return JSON.parse(text);
  } catch {
    throw new ApiError(400, 'invalid json', ['请求体不是合法 JSON'], { reason: 'invalid_json' });
  }
}

function sendApiError(res, err) {
  const status = err.status ?? 500;
  const payload = {
    error: err.message || 'error',
    messages: err.messages ?? [err.message || 'error'],
    ...(err.extra ?? {}),
  };
  sendJson(res, status, payload);
}

async function serveStatic(req, res, pathname) {
  let rel = pathname === '/' ? '/index.html' : pathname;
  // Guard against traversal; only serve files under public/.
  const normalised = normalize(rel).replace(/^(\.\.?\/)+/, '');
  if (normalised.includes('..')) {
    throw new ApiError(404, 'not found', ['未找到资源'], {});
  }
  const safe = normalised.startsWith('/') ? normalised.slice(1) : normalised;
  const full = join(HERE, 'public', safe);
  let data;
  try {
    data = await readFile(full);
  } catch {
    throw new ApiError(404, 'not found', [`未找到资源 ${pathname}`], {});
  }
  res.statusCode = 200;
  res.setHeader('content-type', MIME[extname(full)] ?? 'application/octet-stream');
  res.setHeader('cache-control', 'no-cache');
  res.setHeader('content-length', Buffer.byteLength(data));
  res.end(data);
}

function parseVersionParam(raw) {
  const n = Number.parseInt(raw, 10);
  return Number.isInteger(n) && String(n) === raw ? n : null;
}

/**
 * Build a request handler bound to a mutable store. Exported so tests (and
 * embeddings) can drive the service over a real HTTP connection.
 */
export function createApp() {
  const state = createState();

  async function handle(req, res) {
    try {
      const url = new URL(req.url, 'http://localhost');
      const pathname = url.pathname;
      const method = req.method || 'GET';

      if (pathname.startsWith('/api/')) {
        await handleApi(req, res, method, pathname, url, state);
        return;
      }
      await serveStatic(req, res, pathname);
    } catch (err) {
      sendApiError(res, err instanceof HttpError ? err : new HttpError(500, err?.message ?? 'internal error'));
    }
  }

  return { handle, state };
}

async function handleApi(req, res, method, pathname, url, state) {
  if (method === 'GET' && pathname === '/api/health') {
    sendJson(res, 200, { ok: true, service: 'rotation-workbench' });
    return;
  }

  if (method === 'GET' && pathname === '/api/fixture') {
    sendJson(res, 200, await loadFixture());
    return;
  }

  if (method === 'POST' && pathname === '/api/plan') {
    const body = await readJsonBody(req);
    sendJson(res, 200, planRotation(body));
    return;
  }

  if (pathname === '/api/plans' || pathname === '/api/plans/current') {
    if (method === 'GET') {
      sendJson(res, 200, { current: publicCurrent(state), history: publicHistory(state) });
      return;
    }
    if (method === 'POST' && pathname === '/api/plans') {
      const body = await readJsonBody(req);
      sendJson(res, 200, savePlan(state, body));
      return;
    }
    throw new ApiError(405, 'method not allowed', [`${method} ${pathname} 不支持`], {});
  }

  if (pathname === '/api/plans/preview' && method === 'POST') {
    sendJson(res, 200, previewPlan(state, await readJsonBody(req)));
    return;
  }

  if (pathname === '/api/plans/apply' && method === 'POST') {
    sendJson(res, 200, applyPlan(state, await readJsonBody(req)));
    return;
  }

  if (pathname === '/api/plans/undo' && method === 'POST') {
    sendJson(res, 200, undo(state));
    return;
  }

  if (method === 'GET' && pathname === '/api/plans/versions') {
    sendJson(res, 200, { history: publicHistory(state) });
    return;
  }

  const versionMatch = pathname.match(/^\/api\/plans\/versions\/(\d+)$/);
  if (versionMatch && method === 'GET') {
    const version = parseVersionParam(versionMatch[1]);
    if (version === null) {
      throw new ApiError(404, 'version not found', ['版本号不合法'], {});
    }
    sendJson(res, 200, viewVersion(state, version));
    return;
  }

  if (pathname === '/api/plans/reset' && method === 'POST') {
    sendJson(res, 200, resetState(state));
    return;
  }

  throw new ApiError(404, 'not found', [`未知接口 ${method} ${pathname}`], {});
}

/**
 * Start a listening server. Resolves to the server once it has bound.
 * Note: some sandboxes block local port binding; callers may instead drive
 * `createApp().handle` directly over a connection.
 */
export function startServer(options = {}) {
  const app = options.app ?? createApp();
  const server = createServer((req, res) => {
    app.handle(req, res);
  });
  const port = options.port ?? Number(process.env.PORT ?? 0);
  const host = options.host ?? '127.0.0.1';
  return new Promise((resolve, reject) => {
    server.once('error', reject);
    server.listen(port, host, () => {
      server.removeListener('error', reject);
      resolve({ server, app, port: server.address().port, host });
    });
  });
}

const invokedDirectly = process.argv[1] && fileURLToPath(import.meta.url) === normalize(process.argv[1]);

if (invokedDirectly) {
  const port = Number(process.env.PORT ?? 8080);
  startServer({ port })
    .then(({ port: actual }) => {
      console.log(`rotation workbench listening on http://127.0.0.1:${actual}`);
    })
    .catch((err) => {
      console.error(`failed to start server: ${err.message}`);
      process.exitCode = 1;
    });
}
