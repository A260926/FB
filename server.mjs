// server.mjs — 运输箱二维铺装原型的 Node 内置模块 HTTP 服务。
//
// 职责：保存物件、候选、箱定义与用户固定条件（JSON 文件持久化），
// 提供 /api/state、/api/input、/api/fix、/api/plan、/api/reset，
// 并托管 public/index.html（SVG + 原生浏览器能力，无外部依赖）。
// 不接库存/物流账号，不引入任何第三方模块或求解器。
//
// 直接运行：node server.mjs  （可用环境变量 PACKING_PORT / PACKING_HOST /
// PACKING_DATA 覆盖端口、监听地址与状态文件路径）。
// 作为模块导入时导出 createStore / createHandler / createServer，便于测试
// 在不绑定端口的情况下驱动真实 HTTP 请求处理函数与持久化逻辑。

import http from 'node:http';
import { readFile, writeFile, mkdir, rename } from 'node:fs/promises';
import { existsSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { planPacking, buildReport } from './src/core.mjs';

const ROOT = path.dirname(fileURLToPath(import.meta.url));
export const PUBLIC_DIR = path.join(ROOT, 'public');
export const DEFAULT_FIXTURE = path.join(ROOT, 'fixtures', 'packing.json');
export const DEFAULT_DATA_FILE = process.env.PACKING_DATA || path.join(ROOT, 'data', 'state.json');
export const DEFAULT_PORT = Number(process.env.PACKING_PORT || 8787);
export const DEFAULT_HOST = process.env.PACKING_HOST || '127.0.0.1';

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.ico': 'image/x-icon',
};

function sendJson(res, status, obj) {
  const body = JSON.stringify(obj);
  res.writeHead(status, {
    'content-type': 'application/json; charset=utf-8',
    'cache-control': 'no-store',
  });
  res.end(body);
}

function readRequestBody(req, limitBytes = 4 * 1024 * 1024) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let size = 0;
    req.on('data', (chunk) => {
      size += chunk.length;
      if (size > limitBytes) {
        reject(new Error('请求体过大'));
        req.destroy();
        return;
      }
      chunks.push(chunk);
    });
    req.on('end', () => resolve(Buffer.concat(chunks).toString('utf8')));
    req.on('error', reject);
  });
}

async function readJsonBody(req) {
  const text = await readRequestBody(req);
  if (!text.trim()) return {};
  return JSON.parse(text);
}

// 持久化状态仓库。state 形状：{ input, result, report, savedAt }。
export function createStore(dataFile = DEFAULT_DATA_FILE, options = {}) {
  const fixtureFile = options.fixtureFile || DEFAULT_FIXTURE;
  let state = null;

  async function persist() {
    await mkdir(path.dirname(dataFile), { recursive: true });
    const tmp = `${dataFile}.tmp-${process.pid}`;
    await writeFile(tmp, JSON.stringify(state, null, 2), 'utf8');
    await rename(tmp, dataFile);
  }

  function runPlan() {
    const result = planPacking(state.input);
    state.result = result;
    state.report = buildReport(state.input, result.placements);
    state.savedAt = new Date().toISOString();
    return { input: state.input, result, report: state.report };
  }

  async function load() {
    if (existsSync(dataFile)) {
      const txt = await readFile(dataFile, 'utf8');
      state = JSON.parse(txt);
      if (!state || typeof state !== 'object' || !state.input) {
        throw new Error(`状态文件 ${dataFile} 内容缺少 input`);
      }
      // 旧状态文件可能没有 result/report，补算一次（纯函数，结果确定）。
      if (!state.result) runPlan();
      return state;
    }
    const input = JSON.parse(await readFile(fixtureFile, 'utf8'));
    state = { input, result: null, report: [], savedAt: null };
    runPlan();
    await persist();
    return state;
  }

  function getState() {
    return state;
  }

  async function saveInput(input) {
    if (!input || typeof input !== 'object' || Array.isArray(input) ||
        !Array.isArray(input.boxes) || !Array.isArray(input.items)) {
      const err = new Error('输入必须是含 boxes 与 items 数组的对象');
      err.status = 400;
      throw err;
    }
    state.input = input;
    const payload = runPlan();
    await persist();
    return payload;
  }

  async function setFix(itemId, candidateIndex) {
    if (typeof itemId !== 'string' || !itemId) {
      const err = new Error('itemId 必须是非空字符串');
      err.status = 400;
      throw err;
    }
    const item = state.input.items.find((it) => it && it.id === itemId);
    if (!item) {
      const err = new Error(`未知物件 '${itemId}'，无法固定`);
      err.status = 400;
      throw err;
    }
    if (!state.input.fixed || typeof state.input.fixed !== 'object' || Array.isArray(state.input.fixed)) {
      state.input.fixed = {};
    }
    if (candidateIndex === null || candidateIndex === undefined) {
      delete state.input.fixed[itemId];
    } else {
      if (!Number.isInteger(candidateIndex) || candidateIndex < 0) {
        const err = new Error('candidateIndex 必须是非负整数或 null（取消固定）');
        err.status = 400;
        throw err;
      }
      state.input.fixed[itemId] = candidateIndex;
    }
    const payload = runPlan();
    await persist();
    return payload;
  }

  async function plan() {
    const payload = runPlan();
    await persist();
    return payload;
  }

  async function reset() {
    const input = JSON.parse(await readFile(fixtureFile, 'utf8'));
    state = { input, result: null, report: [], savedAt: null };
    runPlan();
    await persist();
    return { input: state.input, result: state.result, report: state.report };
  }

  return { dataFile, load, getState, saveInput, setFix, plan, reset };
}

// 真实 HTTP 请求处理函数（与 http.createServer 共用），也可在测试中直接驱动。
export function createHandler(store, options = {}) {
  const publicDir = options.publicDir || PUBLIC_DIR;

  async function serveStatic(res, urlPath) {
    let rel = decodeURIComponent(urlPath.split('?')[0]);
    if (rel === '/' || rel === '') rel = '/index.html';
    // 防路径穿越：归一化后必须仍在 publicDir 内。
    const filePath = path.normalize(path.join(publicDir, rel));
    if (filePath !== publicDir && !filePath.startsWith(publicDir + path.sep)) {
      sendJson(res, 403, { ok: false, error: '禁止访问 public 目录之外的资源' });
      return;
    }
    try {
      const data = await readFile(filePath);
      const ext = path.extname(filePath).toLowerCase();
      res.writeHead(200, { 'content-type': MIME[ext] || 'application/octet-stream' });
      res.end(data);
    } catch {
      sendJson(res, 404, { ok: false, error: `资源不存在: ${rel}` });
    }
  }

  return async function handler(req, res) {
    try {
      const url = new URL(req.url || '/', 'http://packing.local');
      const route = url.pathname;

      if (req.method === 'GET' && route === '/api/health') {
        sendJson(res, 200, { ok: true, service: 'packing-prototype' });
        return;
      }

      if (req.method === 'GET' && route === '/api/state') {
        const s = store.getState();
        if (!s) {
          sendJson(res, 503, { ok: false, error: '状态尚未加载' });
          return;
        }
        sendJson(res, 200, { ok: true, input: s.input, result: s.result, report: s.report });
        return;
      }

      if (req.method === 'POST' && route === '/api/input') {
        let body;
        try {
          body = await readJsonBody(req);
        } catch (e) {
          sendJson(res, 400, { ok: false, error: `请求体不是合法 JSON：${e.message}` });
          return;
        }
        const payload = await store.saveInput(body);
        sendJson(res, 200, { ok: true, ...payload });
        return;
      }

      if (req.method === 'POST' && route === '/api/fix') {
        let body;
        try {
          body = await readJsonBody(req);
        } catch (e) {
          sendJson(res, 400, { ok: false, error: `请求体不是合法 JSON：${e.message}` });
          return;
        }
        const payload = await store.setFix(body.itemId, body.candidateIndex);
        sendJson(res, 200, { ok: true, ...payload });
        return;
      }

      if (req.method === 'POST' && route === '/api/plan') {
        const payload = await store.plan();
        sendJson(res, 200, { ok: true, ...payload });
        return;
      }

      if (req.method === 'POST' && route === '/api/reset') {
        const payload = await store.reset();
        sendJson(res, 200, { ok: true, ...payload });
        return;
      }

      if (req.method === 'GET' && (route === '/' || route === '/index.html')) {
        await serveStatic(res, '/index.html');
        return;
      }
      if (req.method === 'GET' && route === '/favicon.ico') {
        res.writeHead(204);
        res.end();
        return;
      }
      if (route.startsWith('/api/')) {
        sendJson(res, 404, { ok: false, error: `未知 API 路由: ${req.method} ${route}` });
        return;
      }
      if (req.method === 'GET') {
        await serveStatic(res, route);
        return;
      }
      sendJson(res, 405, { ok: false, error: `不支持的方法: ${req.method}` });
    } catch (e) {
      const status = e && e.status ? e.status : 500;
      sendJson(res, status, { ok: false, error: e && e.message ? e.message : String(e) });
    }
  };
}

export function createServer(store, options = {}) {
  return http.createServer(createHandler(store, options));
}

// 仅在直接执行本文件时监听端口；被测试/其他模块导入时不产生监听。
const invokedDirectly =
  process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);

if (invokedDirectly) {
  const store = createStore(DEFAULT_DATA_FILE);
  store
    .load()
    .then(() => {
      const server = createServer(store);
      server.on('error', (e) => {
        console.error(`[server] 监听失败: ${e.code || ''} ${e.message}`);
        process.exitCode = 1;
      });
      server.listen(DEFAULT_PORT, DEFAULT_HOST, () => {
        console.log(`运输箱二维铺装原型已启动: http://${DEFAULT_HOST}:${DEFAULT_PORT}/`);
        console.log(`状态文件: ${store.dataFile}（不存在时从 fixtures/packing.json 初始化）`);
      });
    })
    .catch((e) => {
      console.error('[server] 初始化失败:', e);
      process.exit(1);
    });
}
