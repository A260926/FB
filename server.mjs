// 离线配额工作台服务：只做配额模拟与方案/版本持久化，不部署容器、不采集生产指标。
// 仅使用 Node 内置模块。HTTP handler 同时导出，测试可注入 mock req/res，无需真实端口。

import http from 'node:http';
import fs from 'node:fs';
import fsp from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { allocateFairly } from './src/core.mjs';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const PUBLIC_DIR = path.join(__dirname, 'public');
const FIXTURE_PATH = path.join(__dirname, 'fixtures', 'fairness.json');
const DEFAULT_STATE_PATH = path.join(__dirname, 'data', 'state.json');

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
};

function createStore(stateFile = DEFAULT_STATE_PATH) {
  let state = { version: 0, applied: null, plans: [], history: [] };
  let loaded = false;

  async function load() {
    if (loaded) return state;
    try {
      const raw = await fsp.readFile(stateFile, 'utf8');
      const parsed = JSON.parse(raw);
      state = {
        version: Number.isInteger(parsed.version) ? parsed.version : 0,
        applied: parsed.applied ?? null,
        plans: Array.isArray(parsed.plans) ? parsed.plans : [],
        history: Array.isArray(parsed.history) ? parsed.history : [],
      };
    } catch (err) {
      if (err.code !== 'ENOENT') throw err;
      state = { version: 0, applied: null, plans: [], history: [] };
    }
    loaded = true;
    return state;
  }

  async function persist() {
    await fsp.mkdir(path.dirname(stateFile), { recursive: true });
    const tmp = `${stateFile}.tmp-${process.pid}-${Date.now()}-${Math.random().toString(36).slice(2)}`;
    await fsp.writeFile(tmp, JSON.stringify(state, null, 2), 'utf8');
    await fsp.rename(tmp, stateFile);
  }

  return {
    async getState() {
      await load();
      // 返回副本，避免调用方直接改内部状态。
      return JSON.parse(JSON.stringify(state));
    },
    async savePlan(plan) {
      await load();
      const record = {
        id: `plan_${Date.now()}_${Math.random().toString(36).slice(2, 8)}`,
        name: plan.name,
        input: plan.input,
        result: plan.result,
        createdAt: new Date().toISOString(),
      };
      state.plans.push(record);
      await persist();
      return JSON.parse(JSON.stringify(record));
    },
    // 乐观并发：expectedVersion 必须等于当前版本，否则 409 冲突。
    async apply(expectedVersion, input, result) {
      await load();
      if (!Number.isInteger(expectedVersion) || expectedVersion !== state.version) {
        return {
          conflict: true,
          currentVersion: state.version,
          applied: state.applied ? JSON.parse(JSON.stringify(state.applied)) : null,
        };
      }
      const record = {
        version: state.version + 1,
        input,
        result,
        appliedAt: new Date().toISOString(),
      };
      state.version += 1;
      state.applied = record;
      state.history.push(record);
      if (state.history.length > 50) state.history = state.history.slice(-50);
      await persist();
      return { conflict: false, applied: JSON.parse(JSON.stringify(record)) };
    },
  };
}

function sendJson(res, statusCode, body) {
  const payload = JSON.stringify(body);
  res.statusCode = statusCode;
  res.setHeader('content-type', MIME['.json']);
  res.setHeader('content-length', Buffer.byteLength(payload));
  res.end(payload);
}

function readBody(req) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let size = 0;
    req.on('data', (chunk) => {
      size += chunk.length;
      if (size > 2 * 1024 * 1024) {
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

async function serveStatic(req, res) {
  const url = new URL(req.url, 'http://localhost');
  let rel = decodeURIComponent(url.pathname);
  if (rel === '/') rel = '/index.html';
  const filePath = path.normalize(path.join(PUBLIC_DIR, rel));
  if (!filePath.startsWith(PUBLIC_DIR + path.sep) && filePath !== PUBLIC_DIR) {
    sendJson(res, 404, { error: 'not-found' });
    return;
  }
  try {
    const data = await fsp.readFile(filePath);
    res.statusCode = 200;
    res.setHeader('content-type', MIME[path.extname(filePath)] ?? 'application/octet-stream');
    res.setHeader('content-length', data.length);
    res.end(data);
  } catch {
    sendJson(res, 404, { error: 'not-found' });
  }
}

export function createApp({ stateFile = DEFAULT_STATE_PATH } = {}) {
  const store = createStore(stateFile);

  async function handler(req, res) {
    const url = new URL(req.url, 'http://localhost');
    const route = `${req.method} ${url.pathname}`;

    try {
      if (req.method === 'GET' && !url.pathname.startsWith('/api/')) {
        await serveStatic(req, res);
        return;
      }

      if (route === 'GET /api/state') {
        sendJson(res, 200, await store.getState());
        return;
      }

      if (route === 'GET /api/fixture') {
        const raw = await fsp.readFile(FIXTURE_PATH, 'utf8');
        res.statusCode = 200;
        res.setHeader('content-type', MIME['.json']);
        res.end(raw);
        return;
      }

      if (route === 'POST /api/preview') {
        // 预览只计算、不落盘；失败结果原样返回，绝不动到已应用版本。
        let body;
        try {
          body = JSON.parse(await readBody(req));
        } catch {
          sendJson(res, 400, { error: 'bad-json', message: '请求体不是合法 JSON' });
          return;
        }
        const result = allocateFairly(body?.input ?? body);
        sendJson(res, 200, { result });
        return;
      }

      if (route === 'POST /api/plans') {
        let body;
        try {
          body = JSON.parse(await readBody(req));
        } catch {
          sendJson(res, 400, { error: 'bad-json', message: '请求体不是合法 JSON' });
          return;
        }
        const input = body?.input;
        const result = allocateFairly(input);
        if (result.status !== 'ok') {
          // 非法/不可行方案不能保存，更不会产生部分候选。
          sendJson(res, 422, { error: `plan-${result.status}`, result });
          return;
        }
        const plan = await store.savePlan({
          name: typeof body.name === 'string' && body.name.trim() ? body.name.trim() : '未命名方案',
          input,
          result,
        });
        sendJson(res, 201, { plan });
        return;
      }

      if (route === 'POST /api/apply') {
        let body;
        try {
          body = JSON.parse(await readBody(req));
        } catch {
          sendJson(res, 400, { error: 'bad-json', message: '请求体不是合法 JSON' });
          return;
        }
        const { version, input } = body ?? {};
        const result = allocateFairly(input);
        if (result.status !== 'ok') {
          // 预览/计算失败不能覆盖旧应用值。
          sendJson(res, 422, { error: `apply-${result.status}`, result });
          return;
        }
        const outcome = await store.apply(version, input, result);
        if (outcome.conflict) {
          sendJson(res, 409, {
            error: 'version-conflict',
            message: `方案已过期：当前版本为 ${outcome.currentVersion}，请基于最新应用值重新计算后再确认`,
            currentVersion: outcome.currentVersion,
            current: outcome.applied,
          });
          return;
        }
        sendJson(res, 200, { version: outcome.applied.version, result, appliedAt: outcome.applied.appliedAt });
        return;
      }

      sendJson(res, 404, { error: 'not-found', route });
    } catch (err) {
      sendJson(res, 500, { error: 'server-error', message: String(err?.message ?? err) });
    }
  }

  return { handler, store };
}

const isMain = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (isMain) {
  const port = Number(process.env.PORT) || 3000;
  const { handler } = createApp();
  const server = http.createServer(handler);
  server.listen(port, () => {
    console.log(`fairness workbench listening on http://127.0.0.1:${port}`);
  });
}
