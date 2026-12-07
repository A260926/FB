// server.mjs — 乐谱排练路线编辑器的 Node 内置模块服务。
// 职责：托管 public/ 页面与 src/core.mjs；保存/读取可重新编辑的谱面版本。
// 路线不是服务端产物：页面用同一份 src/core.mjs 对版本输入做派生编译。
// 只用 Node 内置模块，无第三方依赖。

import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { randomUUID } from 'node:crypto';

export const REPO_ROOT = path.dirname(fileURLToPath(import.meta.url));
export const DEFAULT_DATA_DIR = path.join(REPO_ROOT, 'data', 'versions');
const SEED_FILE = path.join(REPO_ROOT, 'fixtures', 'roadmap.json');
const MAX_BODY_BYTES = 2 * 1024 * 1024;

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml; charset=utf-8',
  '.ico': 'image/x-icon',
};

// 静态资源白名单：URL 路径 -> 仓库内相对文件（避免路径穿越）
const STATIC_FILES = new Map([
  ['/', 'public/index.html'],
  ['/index.html', 'public/index.html'],
  ['/app.js', 'public/app.js'],
  ['/styles.css', 'public/styles.css'],
  ['/src/core.mjs', 'src/core.mjs'],
  ['/favicon.ico', 'public/favicon.ico'],
]);

function json(res, statusCode, payload, headers = {}) {
  const body = JSON.stringify(payload);
  res.writeHead(statusCode, {
    'content-type': 'application/json; charset=utf-8',
    'content-length': Buffer.byteLength(body),
    'cache-control': 'no-store',
    ...headers,
  });
  res.end(body);
}

function sendText(res, statusCode, text, contentType = 'text/plain; charset=utf-8') {
  res.writeHead(statusCode, { 'content-type': contentType, 'content-length': Buffer.byteLength(text) });
  res.end(text);
}

function readBody(req) {
  return new Promise((resolve, reject) => {
    let size = 0;
    const chunks = [];
    req.on('data', (chunk) => {
      size += chunk.length;
      if (size > MAX_BODY_BYTES) {
        reject(Object.assign(new Error('请求体过大'), { statusCode: 413 }));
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
  const text = await readBody(req);
  if (!text.trim()) return {};
  try {
    return JSON.parse(text);
  } catch {
    throw Object.assign(new Error('请求体不是合法 JSON'), { statusCode: 400 });
  }
}

/** 版本存储：每个版本一个 JSON 文件，文件名即版本 id。 */
export function createStore(dataDir = DEFAULT_DATA_DIR) {
  fs.mkdirSync(dataDir, { recursive: true });

  const versionFile = (id) => {
    if (typeof id !== 'string' || !/^[A-Za-z0-9_-]{1,80}$/.test(id)) return null;
    const file = path.join(dataDir, `${id}.json`);
    if (path.relative(dataDir, file).startsWith('..')) return null;
    return file;
  };

  const summarize = (record) => ({
    id: record.id,
    name: record.name,
    createdAt: record.createdAt,
    updatedAt: record.updatedAt,
    measureCount: Array.isArray(record.input?.measures) ? record.input.measures.length : null,
    repeatCount: Array.isArray(record.input?.repeats) ? record.input.repeats.length : 0,
  });

  return {
    dataDir,
    list() {
      const files = fs.readdirSync(dataDir).filter((f) => f.endsWith('.json'));
      const records = [];
      for (const f of files) {
        try {
          const record = JSON.parse(fs.readFileSync(path.join(dataDir, f), 'utf8'));
          if (record && typeof record.id === 'string' && record.input) records.push(record);
        } catch {
          // 跳过损坏文件，不影响其余版本
        }
      }
      records.sort((a, b) => String(b.updatedAt || b.createdAt).localeCompare(String(a.updatedAt || a.createdAt)));
      return records.map(summarize);
    },
    get(id) {
      const file = versionFile(id);
      if (!file || !fs.existsSync(file)) return null;
      return JSON.parse(fs.readFileSync(file, 'utf8'));
    },
    create({ name, input }) {
      const now = new Date().toISOString();
      const record = {
        id: randomUUID(),
        name: typeof name === 'string' && name.trim() ? name.trim() : '未命名版本',
        createdAt: now,
        updatedAt: now,
        input,
      };
      this._write(record);
      return record;
    },
    update(id, { name, input }) {
      const file = versionFile(id);
      if (!file || !fs.existsSync(file)) return null;
      const record = JSON.parse(fs.readFileSync(file, 'utf8'));
      if (typeof name === 'string' && name.trim()) record.name = name.trim();
      if (input !== undefined) record.input = input;
      record.updatedAt = new Date().toISOString();
      this._write(record);
      return record;
    },
    _write(record) {
      const file = path.join(dataDir, `${record.id}.json`);
      const tmp = path.join(dataDir, `.${record.id}.${process.pid}.tmp`);
      fs.writeFileSync(tmp, JSON.stringify(record, null, 2), 'utf8');
      fs.renameSync(tmp, file);
    },
  };
}

/**
 * 构造 HTTP 请求处理器（也便于测试用 mock req/res 直接驱动完整路由）。
 * 返回 async (req, res) => void。
 */
export function createRequestHandler(options = {}) {
  const root = options.root || REPO_ROOT;
  const store = createStore(options.dataDir || DEFAULT_DATA_DIR);
  const seedFile = options.seedFile || SEED_FILE;

  return async function handler(req, res) {
    try {
      const url = new URL(req.url || '/', 'http://localhost');
      const pathname = decodeURIComponent(url.pathname);
      const method = req.method || 'GET';

      // ---------- API ----------
      if (pathname === '/api/health' && method === 'GET') {
        return json(res, 200, { ok: true, service: 'rehearsal-roadmap', time: new Date().toISOString() });
      }

      if (pathname === '/api/seed' && method === 'GET') {
        try {
          const seed = JSON.parse(fs.readFileSync(seedFile, 'utf8'));
          return json(res, 200, seed);
        } catch (e) {
          return json(res, 500, { error: 'seed_unavailable', message: String(e.message || e) });
        }
      }

      if (pathname === '/api/versions' && method === 'GET') {
        return json(res, 200, store.list());
      }

      if (pathname === '/api/versions' && method === 'POST') {
        const body = await readJsonBody(req);
        if (!body || typeof body.input !== 'object' || body.input === null || Array.isArray(body.input)) {
          return json(res, 400, { error: 'bad_request', message: '请求体必须包含对象类型的 input 谱面。' });
        }
        const record = store.create({ name: body.name, input: body.input });
        return json(res, 201, record);
      }

      const versionMatch = pathname.match(/^\/api\/versions\/([A-Za-z0-9_-]{1,80})$/);
      if (versionMatch) {
        const id = versionMatch[1];
        if (method === 'GET') {
          const record = store.get(id);
          if (!record) return json(res, 404, { error: 'version_not_found', id });
          return json(res, 200, record);
        }
        if (method === 'PUT') {
          const body = await readJsonBody(req);
          if (body.input !== undefined && (typeof body.input !== 'object' || body.input === null || Array.isArray(body.input))) {
            return json(res, 400, { error: 'bad_request', message: 'input 必须是谱面对象。' });
          }
          const record = store.update(id, { name: body.name, input: body.input });
          if (!record) return json(res, 404, { error: 'version_not_found', id });
          return json(res, 200, record);
        }
      }

      if (pathname.startsWith('/api/')) {
        return json(res, 404, { error: 'api_not_found', path: pathname });
      }

      // ---------- 静态资源 ----------
      const rel = STATIC_FILES.get(pathname);
      if (rel) {
        const file = path.join(root, rel);
        if (!file.startsWith(root) || !fs.existsSync(file) || !fs.statSync(file).isFile()) {
          return sendText(res, 404, 'Not found');
        }
        const ext = path.extname(file).toLowerCase();
        res.writeHead(200, {
          'content-type': MIME[ext] || 'application/octet-stream',
          'content-length': fs.statSync(file).size,
          'cache-control': 'no-cache',
        });
        return fs.createReadStream(file).pipe(res);
      }

      if (method === 'GET' || method === 'HEAD') {
        return sendText(res, 404, '404 Not Found\n');
      }
      return json(res, 405, { error: 'method_not_allowed' });
    } catch (e) {
      if (e && e.statusCode === 413) {
        return json(res, 413, { error: 'payload_too_large', message: e.message });
      }
      if (e && e.statusCode === 400) {
        return json(res, 400, { error: 'bad_json', message: e.message });
      }
      return json(res, 500, { error: 'internal', message: String(e && e.message || e) });
    }
  };
}

export function createServer(options = {}) {
  return http.createServer(createRequestHandler(options));
}

// 仅在直接 `node server.mjs` 时监听；被测试 import 时不占用端口。
const invokedDirectly = (() => {
  try {
    return process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
  } catch {
    return false;
  }
})();

if (invokedDirectly) {
  const port = Number(process.env.PORT || 8787);
  const host = process.env.HOST || '127.0.0.1';
  const server = createServer();
  server.on('error', (e) => {
    if (e.code === 'EADDRINUSE') {
      console.error(`端口 ${port} 已被占用：可改用 PORT=<其他端口> node server.mjs`);
    } else {
      console.error('服务启动失败：', e);
    }
    process.exit(1);
  });
  server.listen(port, host, () => {
    console.log(`乐谱排练路线编辑器已启动：http://${host}:${port}/`);
    console.log(`版本存储目录：${DEFAULT_DATA_DIR}`);
    console.log('按 Ctrl+C 停止。');
  });
}
