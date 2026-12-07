// server.mjs
// 锁页修订客户端的 Node 服务：
//   - 只保存结构化剧本版本（原始 windows/blocks + 当前修订号），布局是派生结果；
//   - 提供静态页面 public/ 与同一份 core/print/editor 模块；
//   - GET  /api/script   读取当前已保存版本 {revision, input}
//   - PUT  /api/script   保存草稿 {input}；校验失败返回 422 且不覆盖已存版本
//   - GET  /api/print    用 core + print.mjs 沿同一页序生成打印 HTML
//   - GET  /api/layout   返回已存版本的布局结果
// 只使用 Node 内置模块。`node server.mjs` 启动真实 HTTP 服务（PORT 环境变量可改端口）。

import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

import { layoutLockedScript, validateInput } from './src/core.mjs';
import { renderPrintHtml } from './src/print.mjs';

const ROOT = path.dirname(fileURLToPath(import.meta.url));
const PUBLIC_DIR = path.join(ROOT, 'public');
const DEFAULT_DATA_DIR = process.env.LOCKED_SCRIPT_DATA_DIR || path.join(ROOT, 'data');
const FIXTURE_PATH = path.join(ROOT, 'fixtures', 'locked-script.json');

const MIME = new Map([
  ['.html', 'text/html; charset=utf-8'],
  ['.js', 'text/javascript; charset=utf-8'],
  ['.mjs', 'text/javascript; charset=utf-8'],
  ['.css', 'text/css; charset=utf-8'],
  ['.json', 'application/json; charset=utf-8'],
  ['.svg', 'image/svg+xml'],
  ['.ico', 'image/x-icon'],
]);

/**
 * 结构化版本存储：dataDir/script.json 原子写入。
 * 首次使用且文件不存在时，用 seed 或仓库公开样例 fixture 播种。
 */
export function createStore(dataDir = DEFAULT_DATA_DIR, options = {}) {
  const file = path.join(dataDir, 'script.json');
  let doc;

  if (fs.existsSync(file)) {
    doc = JSON.parse(fs.readFileSync(file, 'utf8'));
    if (!doc || typeof doc !== 'object' || !doc.input) {
      throw new Error(`持久化剧本文件损坏: ${file}`);
    }
  } else {
    const seed = options.seed ?? JSON.parse(fs.readFileSync(FIXTURE_PATH, 'utf8'));
    doc = { revision: 1, input: structuredClone(seed), savedAt: null };
    writeDoc();
  }

  function writeDoc() {
    fs.mkdirSync(dataDir, { recursive: true });
    const tmp = `${file}.tmp-${process.pid}-${Math.random().toString(36).slice(2, 8)}`;
    fs.writeFileSync(tmp, `${JSON.stringify(doc, null, 2)}\n`, 'utf8');
    fs.renameSync(tmp, file);
  }

  return {
    get file() {
      return file;
    },
    get revision() {
      return doc.revision;
    },
    get input() {
      return doc.input;
    },
    get doc() {
      return doc;
    },
    /** 校验并保存；失败时不动当前版本。 */
    save(input) {
      const errors = validateInput(input);
      if (errors.length > 0) {
        return { ok: false, status: 'invalid', errors };
      }
      doc = {
        revision: doc.revision + 1,
        input: structuredClone(input),
        savedAt: new Date().toISOString(),
      };
      writeDoc();
      return { ok: true, revision: doc.revision, input: structuredClone(doc.input) };
    },
  };
}

function sendJson(res, status, payload) {
  const body = JSON.stringify(payload);
  res.writeHead(status, {
    'content-type': 'application/json; charset=utf-8',
    'content-length': Buffer.byteLength(body),
    'cache-control': 'no-store',
  });
  res.end(body);
}

function readJsonBody(req, { maxBytes = 2_000_000 } = {}) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let size = 0;
    let settled = false;
    req.on('data', (chunk) => {
      size += chunk.length;
      if (size > maxBytes) {
        if (!settled) {
          settled = true;
          reject(new Error('请求体超过大小上限'));
        }
        req.destroy();
        return;
      }
      chunks.push(chunk);
    });
    req.on('end', () => {
      if (settled) return;
      settled = true;
      const raw = Buffer.concat(chunks).toString('utf8');
      if (raw.length === 0) {
        resolve(undefined);
        return;
      }
      try {
        resolve(JSON.parse(raw));
      } catch (err) {
        reject(new Error(`JSON 解析失败: ${err.message}`));
      }
    });
    req.on('error', (err) => {
      if (!settled) {
        settled = true;
        reject(err);
      }
    });
  });
}

// 允许对外提供的静态/模块路由（白名单，杜绝路径穿越）。
const STATIC_ROUTES = new Map([
  ['/', { file: path.join(PUBLIC_DIR, 'index.html'), mime: MIME.get('.html') }],
  ['/index.html', { file: path.join(PUBLIC_DIR, 'index.html'), mime: MIME.get('.html') }],
  ['/app.js', { file: path.join(PUBLIC_DIR, 'app.js'), mime: MIME.get('.js') }],
  ['/styles.css', { file: path.join(PUBLIC_DIR, 'styles.css'), mime: MIME.get('.css') }],
  ['/core.mjs', { file: path.join(ROOT, 'src', 'core.mjs'), mime: MIME.get('.mjs') }],
  ['/editor.mjs', { file: path.join(ROOT, 'src', 'editor.mjs'), mime: MIME.get('.mjs') }],
  ['/print.mjs', { file: path.join(ROOT, 'src', 'print.mjs'), mime: MIME.get('.mjs') }],
  ['/fixture.json', { file: FIXTURE_PATH, mime: MIME.get('.json') }],
]);

async function serveStatic(res, route) {
  const data = await fs.promises.readFile(route.file);
  res.writeHead(200, {
    'content-type': route.mime,
    'content-length': data.length,
    'cache-control': 'no-cache',
  });
  res.end(data);
}

/**
 * 创建 HTTP 请求处理器。抽成独立函数以便在没有真实 socket 的环境中
 * 用 mock req/res 做完整的路由/持久化/打印行序测试。
 */
export function createRequestHandler(store) {
  return async function handler(req, res) {
    try {
      const url = new URL(req.url || '/', 'http://locked-script.local');
      const pathname = decodeURIComponent(url.pathname);
      const method = req.method || 'GET';

      if (method === 'GET' && STATIC_ROUTES.has(pathname)) {
        await serveStatic(res, STATIC_ROUTES.get(pathname));
        return;
      }

      if (pathname === '/api/script' && method === 'GET') {
        sendJson(res, 200, { ok: true, revision: store.revision, input: store.input });
        return;
      }

      if (pathname === '/api/script' && (method === 'PUT' || method === 'POST')) {
        const body = await readJsonBody(req);
        const input = body && typeof body === 'object' && 'input' in body ? body.input : body;
        const result = store.save(input);
        if (!result.ok) {
          sendJson(res, 422, { ok: false, status: 'invalid', errors: result.errors });
          return;
        }
        sendJson(res, 200, { ok: true, revision: result.revision, input: result.input });
        return;
      }

      if (pathname === '/api/layout' && method === 'GET') {
        const layout = layoutLockedScript(store.input);
        sendJson(res, layout.status === 'ok' ? 200 : 422, { revision: store.revision, layout });
        return;
      }

      if (pathname === '/api/print' && method === 'GET') {
        const layout = layoutLockedScript(store.input);
        if (layout.status !== 'ok') {
          sendJson(res, 422, { ok: false, status: layout.status, errors: layout.errors });
          return;
        }
        const html = renderPrintHtml(layout, { title: `锁页剧本 · 修订 #${store.revision}` });
        res.writeHead(200, {
          'content-type': 'text/html; charset=utf-8',
          'content-length': Buffer.byteLength(html),
          'cache-control': 'no-store',
        });
        res.end(html);
        return;
      }

      if (pathname === '/api/health' && method === 'GET') {
        sendJson(res, 200, { ok: true, service: 'locked-script', revision: store.revision });
        return;
      }

      sendJson(res, 404, { ok: false, error: `未找到路由: ${method} ${pathname}` });
    } catch (err) {
      if (!res.headersSent) {
        sendJson(res, 400, { ok: false, error: err && err.message ? err.message : String(err) });
      } else {
        res.end();
      }
    }
  };
}

/** 创建并监听真实 HTTP 服务（测试通常直接用 createRequestHandler，不绑定端口）。 */
export async function createServer(options = {}) {
  const store = createStore(options.dataDir ?? DEFAULT_DATA_DIR, { seed: options.seed });
  const handler = createRequestHandler(store);
  const server = http.createServer(handler);
  const port = options.port ?? (Number.isInteger(Number(process.env.PORT)) ? Number(process.env.PORT) : 8787);
  await new Promise((resolve, reject) => {
    server.once('error', reject);
    server.listen(port, options.host ?? '127.0.0.1', () => {
      server.removeListener('error', reject);
      resolve();
    });
  });
  const address = server.address();
  return {
    server,
    store,
    handler,
    port: address.port,
    baseUrl: `http://${address.address}:${address.port}`,
    close: () => new Promise((resolve) => server.close(() => resolve())),
  };
}

// 直接运行 `node server.mjs` 时启动服务；被 test import 时不监听。
const invokedDirectly = process.argv[1] && pathToFileURL(path.resolve(process.argv[1])).href === import.meta.url;
if (invokedDirectly) {
  const dataDir = process.env.LOCKED_SCRIPT_DATA_DIR || DEFAULT_DATA_DIR;
  createServer({ dataDir })
    .then(({ baseUrl, store }) => {
      console.log(`锁页修订客户端服务已启动: ${baseUrl}`);
      console.log(`结构化版本存储: ${store.file}（当前修订 #${store.revision}）`);
    })
    .catch((err) => {
      console.error('服务启动失败:', err);
      process.exit(1);
    });
}

export default createServer;
