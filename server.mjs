// server.mjs
// 针织说明校对原型的 Node 服务：
//   - 托管 public/ 原生浏览器页面（无第三方依赖）
//   - POST /api/simulate            无状态试算（编辑器实时预览）
//   - POST /api/versions            保存一个说明版本，并为各尺码固化试算结果
//   - GET  /api/versions            版本历史列表
//   - GET  /api/versions/:id        回看某个版本及其绑定的试算结果（来源路径属于该版本）
//   - POST /api/versions/:id/simulate 针对已保存版本重算某个尺码并写回
//
// 只使用 Node 内置模块。可用 PORT / HOST / KNITTING_STORE 环境变量覆盖监听与存储位置。

import http from 'node:http';
import { readFile, writeFile, mkdir, rename } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import crypto from 'node:crypto';
import { simulatePattern, simulateAllSizes } from './src/core.mjs';

const MODULE_DIR = path.dirname(fileURLToPath(import.meta.url));
export const REPO_ROOT = path.resolve(MODULE_DIR, '.');
export const PUBLIC_DIR = path.join(REPO_ROOT, 'public');
export const DEFAULT_STORE_FILE = process.env.KNITTING_STORE || path.join(REPO_ROOT, 'data', 'store.json');
export const DEFAULT_PORT = Number(process.env.PORT || 8787);
export const DEFAULT_HOST = process.env.HOST || '127.0.0.1';
const MAX_BODY_BYTES = 4 * 1024 * 1024;

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.ico': 'image/x-icon',
  '.map': 'application/json; charset=utf-8',
};

function newVersionId() {
  return `v-${Date.now().toString(36)}-${crypto.randomBytes(5).toString('hex')}`;
}

async function readJsonBody(req) {
  return new Promise((resolve, reject) => {
    let size = 0;
    const chunks = [];
    req.on('data', (chunk) => {
      size += chunk.length;
      if (size > MAX_BODY_BYTES) {
        reject(Object.assign(new Error('请求体过大'), { statusCode: 413, code: 'BODY_TOO_LARGE' }));
        req.destroy();
        return;
      }
      chunks.push(chunk);
    });
    req.on('end', () => {
      if (chunks.length === 0) return resolve({});
      const text = Buffer.concat(chunks).toString('utf8');
      try {
        resolve(JSON.parse(text));
      } catch (err) {
        reject(Object.assign(new Error(`JSON 解析失败：${err.message}`), { statusCode: 400, code: 'BAD_JSON' }));
      }
    });
    req.on('error', reject);
  });
}

function sendJson(res, statusCode, payload) {
  const body = JSON.stringify(payload);
  res.writeHead(statusCode, {
    'content-type': 'application/json; charset=utf-8',
    'cache-control': 'no-store',
  });
  res.end(body);
}

function sendError(res, statusCode, code, message, extra = {}) {
  sendJson(res, statusCode, { error: { code, message, ...extra } });
}

async function loadStore(storeFile) {
  try {
    const text = await readFile(storeFile, 'utf8');
    const data = JSON.parse(text);
    if (!data || !Array.isArray(data.versions)) return { versions: [] };
    return data;
  } catch (err) {
    if (err.code === 'ENOENT') return { versions: [] };
    throw err;
  }
}

async function persistStore(storeFile, store) {
  await mkdir(path.dirname(storeFile), { recursive: true });
  const tmp = path.join(
    path.dirname(storeFile),
    `.store-${process.pid}-${crypto.randomBytes(6).toString('hex')}.tmp`,
  );
  await writeFile(tmp, JSON.stringify(store, null, 2), 'utf8');
  await rename(tmp, storeFile);
}

function summarizeVersion(version) {
  const errorCounts = {};
  const statuses = {};
  for (const [size, entry] of Object.entries(version.simulations || {})) {
    const result = entry?.result;
    errorCounts[size] = result?.errors?.length ?? 0;
    statuses[size] = result?.ok ? 'ok' : 'error';
  }
  return {
    id: version.id,
    createdAt: version.createdAt,
    label: version.label,
    note: version.note || '',
    sizes: version.sizes || [],
    pattern: version.pattern,
    errorCounts,
    statuses,
  };
}

function validatePattern(pattern) {
  if (!pattern || typeof pattern !== 'object' || Array.isArray(pattern)) {
    return 'pattern 必须是对象 { castOn, rows }';
  }
  if (!pattern.castOn || typeof pattern.castOn !== 'object' || Array.isArray(pattern.castOn)) {
    return 'pattern.castOn 必须是按尺码给出针数的对象';
  }
  if (!Array.isArray(pattern.rows)) {
    return 'pattern.rows 必须是数组';
  }
  return null;
}

/**
 * 创建 HTTP 请求处理器（也可供测试以 mock req/res 直接调用）。
 * @param {{storeFile?: string, publicDir?: string}} [options]
 */
export function createRequestHandler(options = {}) {
  const storeFile = options.storeFile || DEFAULT_STORE_FILE;
  const publicDir = options.publicDir || PUBLIC_DIR;
  let storePromise = loadStore(storeFile);
  let writeChain = Promise.resolve();

  const mutateStore = (mutator) => {
    const run = writeChain.then(async () => {
      const store = await storePromise;
      const value = await mutator(store);
      await persistStore(storeFile, store);
      storePromise = Promise.resolve(store);
      return value;
    });
    // 串行化写盘；单个请求失败不应打断后续写入链。
    writeChain = run.catch(() => {});
    return run;
  };

  const serveStatic = async (req, res, pathname) => {
    let rel = decodeURIComponent(pathname);
    if (rel === '/') rel = '/index.html';
    const filePath = path.normalize(path.join(publicDir, rel));
    if (!filePath.startsWith(publicDir + path.sep) && filePath !== publicDir) {
      sendError(res, 403, 'FORBIDDEN', '静态路径越界');
      return;
    }
    try {
      const data = await readFile(filePath);
      const ext = path.extname(filePath).toLowerCase();
      res.writeHead(200, {
        'content-type': MIME[ext] || 'application/octet-stream',
        'cache-control': ext === '.html' ? 'no-cache' : 'no-store',
      });
      res.end(data);
    } catch (err) {
      if (err.code === 'ENOENT') sendError(res, 404, 'NOT_FOUND', `找不到静态文件 ${rel}`);
      else sendError(res, 500, 'STATIC_ERROR', err.message);
    }
  };

  const handleApi = async (req, res, url) => {
    const { pathname } = url;
    const method = req.method || 'GET';

    if (method === 'GET' && pathname === '/api/health') {
      sendJson(res, 200, { ok: true, service: 'knitting-proofreader', time: new Date().toISOString() });
      return;
    }

    if (method === 'GET' && pathname === '/api/fixture') {
      const fixturePath = path.join(REPO_ROOT, 'fixtures', 'knitting.json');
      const data = await readFile(fixturePath, 'utf8');
      res.writeHead(200, { 'content-type': 'application/json; charset=utf-8' });
      res.end(data);
      return;
    }

    if (method === 'POST' && pathname === '/api/simulate') {
      const body = await readJsonBody(req);
      const { pattern, size } = body;
      const problem = validatePattern(pattern);
      if (problem) return sendError(res, 400, 'INVALID_PATTERN', problem);
      if (typeof size !== 'string' || size.length === 0) {
        return sendError(res, 400, 'INVALID_SIZE', '请求体需要字符串字段 size');
      }
      const result = simulatePattern(pattern, size);
      sendJson(res, 200, { result });
      return;
    }

    if (method === 'POST' && pathname === '/api/versions') {
      const body = await readJsonBody(req);
      const { pattern, label, note, sizes } = body;
      const problem = validatePattern(pattern);
      if (problem) return sendError(res, 400, 'INVALID_PATTERN', problem);

      const allSizes = Object.keys(pattern.castOn);
      const chosen = Array.isArray(sizes) && sizes.length > 0
        ? sizes.filter((s) => allSizes.includes(s))
        : allSizes;
      if (chosen.length === 0) {
        return sendError(res, 400, 'INVALID_SIZE', '没有可用尺码：pattern.castOn 的键与请求 sizes 均不匹配');
      }

      const version = {
        id: newVersionId(),
        createdAt: new Date().toISOString(),
        label: typeof label === 'string' && label.trim() ? label.trim() : `版本 ${new Date().toLocaleString()}`,
        note: typeof note === 'string' ? note : '',
        pattern,
        sizes: chosen,
        simulations: {},
      };
      // 保存版本时同步固化每个尺码的试算结果——结果中的 operationPath 全部来自这份 pattern。
      const allResults = simulateAllSizes(pattern, chosen);
      for (const size of chosen) {
        version.simulations[size] = { createdAt: new Date().toISOString(), result: allResults[size] };
      }

      await mutateStore((store) => {
        store.versions.unshift(version);
        if (store.versions.length > 200) store.versions = store.versions.slice(0, 200);
        return version;
      });

      sendJson(res, 201, { version: summarizeVersion(version), detail: version });
      return;
    }

    if (method === 'GET' && pathname === '/api/versions') {
      const store = await storePromise;
      sendJson(res, 200, { versions: store.versions.map(summarizeVersion) });
      return;
    }

    let m;
    if (method === 'GET' && (m = pathname.match(/^\/api\/versions\/([^/]+)$/))) {
      const id = decodeURIComponent(m[1]);
      const store = await storePromise;
      const version = store.versions.find((v) => v.id === id);
      if (!version) return sendError(res, 404, 'VERSION_NOT_FOUND', `找不到版本 ${id}`);
      sendJson(res, 200, { version });
      return;
    }

    if (method === 'POST' && (m = pathname.match(/^\/api\/versions\/([^/]+)\/simulate$/))) {
      const id = decodeURIComponent(m[1]);
      const body = await readJsonBody(req);
      const { size } = body;
      if (typeof size !== 'string' || !size) return sendError(res, 400, 'INVALID_SIZE', '请求体需要字符串字段 size');
      const outcome = await mutateStore((store) => {
        const version = store.versions.find((v) => v.id === id);
        if (!version) return { missing: true };
        if (!Object.prototype.hasOwnProperty.call(version.pattern.castOn, size)) {
          return { badSize: true, available: Object.keys(version.pattern.castOn) };
        }
        const result = simulatePattern(version.pattern, size);
        version.simulations ||= {};
        version.simulations[size] = { createdAt: new Date().toISOString(), result };
        return { version, result };
      });
      if (outcome?.missing) return sendError(res, 404, 'VERSION_NOT_FOUND', `找不到版本 ${id}`);
      if (outcome?.badSize) {
        return sendError(res, 400, 'INVALID_SIZE', `版本中没有尺码 ${size}`, { available: outcome.available });
      }
      sendJson(res, 200, { version: summarizeVersion(outcome.version), result: outcome.result });
      return;
    }

    sendError(res, 404, 'ROUTE_NOT_FOUND', `没有这个 API 路由：${method} ${pathname}`);
  };

  const handler = async (req, res) => {
    try {
      const url = new URL(req.url || '/', 'http://knitting-prototype.local');
      if (url.pathname.startsWith('/api/')) {
        await handleApi(req, res, url);
      } else {
        await serveStatic(req, res, url.pathname);
      }
    } catch (err) {
      if (res.headersSent) {
        req.destroy?.();
        return;
      }
      sendError(res, err.statusCode || 500, err.code || 'INTERNAL', err.message || String(err));
    }
  };

  return { handler, storeFile, getStore: () => storePromise };
}

// 直接 `node server.mjs` 时启动真实 HTTP 服务；被测试 import 时只导出处理器。
const invokedDirectly = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (invokedDirectly) {
  // 支持 `node server.mjs --port 3000 --host 0.0.0.0`，环境变量 PORT/HOST 优先作为默认值。
  const args = process.argv.slice(2);
  for (let i = 0; i < args.length; i += 1) {
    if (args[i] === '--port' && args[i + 1]) process.env.PORT = args[++i];
    else if (args[i] === '--host' && args[i + 1]) process.env.HOST = args[++i];
  }
  const port = Number(process.env.PORT || DEFAULT_PORT);
  const host = process.env.HOST || DEFAULT_HOST;
  const app = createRequestHandler();
  const server = http.createServer(app.handler);
  server.listen(port, host, () => {
    console.log(`knitting proofreader listening on http://${host}:${port}`);
    console.log(`store: ${app.storeFile}`);
  });
  server.on('error', (err) => {
    console.error('server error:', err);
    process.exitCode = 1;
  });
}

export default createRequestHandler;
