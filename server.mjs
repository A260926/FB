// 统一设置中心后端：仅使用 Node 内置模块。
// 每个窗口持有独立的运行时 state（window 层随窗口隔离），进程内保存全部代次。
// handleRequest 同时供 HTTP 监听与测试中的进程内调用使用，保证同一条路由/状态码/JSON 管线。

import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import {
  LAYERS,
  createSettingsRuntime,
  applySettings,
  restartSettings,
} from './src/core.mjs';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const FIXTURE_PATH = path.join(__dirname, 'fixtures', 'settings.json');
const PUBLIC_DIR = path.join(__dirname, 'public');
const DEFAULT_WINDOW = 'main';

function loadFixture() {
  return JSON.parse(fs.readFileSync(FIXTURE_PATH, 'utf8'));
}

// windowId -> runtime state
const runtimes = new Map();

function getState(windowId) {
  const id = windowId || DEFAULT_WINDOW;
  if (!runtimes.has(id)) {
    const { state, errors } = createSettingsRuntime(loadFixture());
    if (errors.length) {
      throw new Error(`初始化运行时失败: ${JSON.stringify(errors)}`);
    }
    runtimes.set(id, state);
  }
  return runtimes.get(id);
}

function listWindows() {
  return [...runtimes.keys()];
}

// 逐键追溯：每层是否覆盖、值是什么、谁最终生效、当前模式是否适用。
function buildTrace(state) {
  const trace = {};
  for (const [key, spec] of Object.entries(state.schema)) {
    const stack = {};
    for (const layer of LAYERS) {
      const bag = state.layers[layer] || {};
      stack[layer] = Object.prototype.hasOwnProperty.call(bag, key)
        ? { present: true, value: structuredClone(bag[key]) }
        : { present: false };
    }
    const applicability = state.applicability[key] || { applicable: true, reason: null };
    trace[key] = {
      key,
      effect: spec.effect,
      type: spec.type,
      nullable: spec.nullable === true,
      allowedLayers: structuredClone(spec.layers),
      enum: spec.enum ? structuredClone(spec.enum) : undefined,
      min: spec.min,
      max: spec.max,
      when: spec.when ? structuredClone(spec.when) : undefined,
      applicable: applicability.applicable,
      notApplicableReason: applicability.reason,
      stack,
      activeLayer: state.activeProvenance[key] ?? null,
      activeValue: Object.prototype.hasOwnProperty.call(state.active, key)
        ? structuredClone(state.active[key]) : undefined,
      pendingLayer: state.provenance[key] ?? null,
      pendingValue: Object.prototype.hasOwnProperty.call(state.pendingRestart, key)
        ? structuredClone(state.pendingRestart[key]) : undefined,
    };
  }
  return trace;
}

function envelope(windowId, state) {
  return {
    window: windowId,
    windows: listWindows(),
    generation: state.generation,
    schema: structuredClone(state.schema),
    constraints: structuredClone(state.constraints),
    layers: structuredClone(state.layers),
    active: structuredClone(state.active),
    activeProvenance: structuredClone(state.activeProvenance),
    pendingRestart: structuredClone(state.pendingRestart),
    provenance: structuredClone(state.provenance),
    applicability: structuredClone(state.applicability),
    history: structuredClone(state.history),
    trace: buildTrace(state),
  };
}

function diffValues(before, after, schema) {
  const changed = [];
  const keys = new Set([...Object.keys(before), ...Object.keys(after), ...Object.keys(schema)]);
  for (const key of keys) {
    const had = Object.prototype.hasOwnProperty.call(before, key);
    const has = Object.prototype.hasOwnProperty.call(after, key);
    if (had && has && JSON.stringify(before[key]) === JSON.stringify(after[key])) continue;
    changed.push({
      key,
      effect: schema[key] ? schema[key].effect : undefined,
      before: had ? structuredClone(before[key]) : undefined,
      after: has ? structuredClone(after[key]) : undefined,
      removed: had && !has,
    });
  }
  return changed;
}

function sendJson(res, status, payload) {
  const body = JSON.stringify(payload);
  res.writeHead(status, {
    'content-type': 'application/json; charset=utf-8',
    'cache-control': 'no-store',
  });
  res.end(body);
}

function readBody(req) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    req.on('data', (chunk) => chunks.push(chunk));
    req.on('end', () => resolve(Buffer.concat(chunks).toString('utf8')));
    req.on('error', reject);
  });
}

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
};

function serveStatic(res, urlPath) {
  const rel = urlPath === '/' ? 'index.html' : urlPath.replace(/^\/+/, '');
  const filePath = path.normalize(path.join(PUBLIC_DIR, rel));
  if (!filePath.startsWith(PUBLIC_DIR)) {
    res.writeHead(403);
    return res.end('forbidden');
  }
  fs.readFile(filePath, (err, data) => {
    if (err) {
      res.writeHead(404, { 'content-type': 'text/plain; charset=utf-8' });
      return res.end('not found');
    }
    res.writeHead(200, {
      'content-type': MIME[path.extname(filePath)] || 'application/octet-stream',
      'cache-control': 'no-store',
    });
    res.end(data);
  });
}

// 纯路由处理：输入 req 与原始 body 文本，返回 {status, payload}，不依赖真实 socket。
export async function handleRequest(req, bodyText = '') {
  const url = new URL(req.url, 'http://settings-center.local');
  const route = `${req.method} ${url.pathname}`;
  const windowId = url.searchParams.get('window') || DEFAULT_WINDOW;

  if (req.method === 'GET' && (url.pathname === '/' || url.pathname.startsWith('/assets/'))) {
    return { static: true, path: url.pathname };
  }

  if (route === 'GET /api/state') {
    const state = getState(windowId);
    return { status: 200, payload: { ok: true, errors: [], data: envelope(windowId, state) } };
  }

  if (route === 'GET /api/inspect') {
    const key = url.searchParams.get('key');
    const state = getState(windowId);
    const trace = buildTrace(state);
    if (!key || !trace[key]) {
      return {
        status: 404,
        payload: { ok: false, errors: [{ code: 'UNKNOWN_KEY', message: `键 ${String(key)} 不存在` }] },
      };
    }
    return { status: 200, payload: { ok: true, errors: [], data: trace[key] } };
  }

  if (req.method === 'POST') {
    let body;
    try {
      body = bodyText ? JSON.parse(bodyText) : {};
    } catch (err) {
      return {
        status: 400,
        payload: { ok: false, errors: [{ code: 'INVALID_REQUEST', message: err.message }] },
      };
    }
    const targetWindow = body.window || windowId;

    if (url.pathname === '/api/apply') {
      const before = getState(targetWindow);
      const result = applySettings(before, { layer: body.layer, changes: body.changes || {} });
      if (result.errors.length) {
        // 整次应用失败：运行时原样保留，返回原 state 与分类错误。
        return {
          status: 422,
          payload: { ok: false, errors: result.errors, data: envelope(targetWindow, before) },
        };
      }
      runtimes.set(targetWindow, result.state);
      return {
        status: 200,
        payload: { ok: true, errors: [], data: envelope(targetWindow, result.state) },
      };
    }

    if (url.pathname === '/api/restart') {
      const before = getState(targetWindow);
      const result = restartSettings(before);
      if (result.errors.length) {
        return {
          status: 422,
          payload: { ok: false, errors: result.errors, data: envelope(targetWindow, before) },
        };
      }
      runtimes.set(targetWindow, result.state);
      return {
        status: 200,
        payload: { ok: true, errors: [], data: envelope(targetWindow, result.state) },
      };
    }

    if (url.pathname === '/api/preview') {
      // 草稿预览：不落盘，只推演假设 apply 后的 live / restart 差异与错误。
      const before = getState(targetWindow);
      const result = applySettings(before, { layer: body.layer, changes: body.changes || {} });
      const allChanges = diffValues(before.pendingRestart, result.state.pendingRestart, before.schema);
      const liveEffects = [];
      const restartEffects = [];
      for (const item of allChanges) {
        if (item.effect === 'live') liveEffects.push(item);
        else restartEffects.push(item);
      }
      return {
        status: result.errors.length ? 422 : 200,
        payload: {
          ok: result.errors.length === 0,
          errors: result.errors,
          data: {
            window: targetWindow,
            liveEffects,
            restartEffects,
            hypothetical: envelope(targetWindow, result.state),
          },
        },
      };
    }
  }

  return {
    status: 404,
    payload: { ok: false, errors: [{ code: 'INVALID_REQUEST', message: `没有路由 ${route}` }] },
  };
}

export function createAppServer() {
  return http.createServer(async (req, res) => {
    try {
      const bodyText = await readBody(req);
      const result = await handleRequest(req, bodyText);
      if (result.static) {
        return serveStatic(res, result.path);
      }
      return sendJson(res, result.status, result.payload);
    } catch (err) {
      return sendJson(res, 500, {
        ok: false,
        errors: [{ code: 'INVALID_REQUEST', message: err.message }],
      });
    }
  });
}

// 仅在直接启动时监听；测试通过 handleRequest 走同一套路由，无需绑定端口。
if (import.meta.url === `file://${process.argv[1]}`) {
  const port = Number(process.env.PORT) || 8765;
  const server = createAppServer();
  server.on('error', (err) => {
    if (err.code === 'EADDRINUSE' || err.code === 'EPERM') {
      console.error(`无法监听端口 ${port}（${err.code}）: ${err.message}`);
      process.exit(1);
    }
    throw err;
  });
  server.listen(port, '127.0.0.1', () => {
    console.log(`设置中心服务运行于 http://127.0.0.1:${port}`);
  });
}
