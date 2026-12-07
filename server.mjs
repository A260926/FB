// 原型服务：保存文档、记录每次粘贴的前后版本；不做截图标注或文件管理。
// 仅使用 Node 原生能力。createServer 可注入 dataDir 便于测试；直接运行时监听本地端口。
import http from 'node:http';
import { promises as fs } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { pasteDocument } from './src/core.mjs';

const ROOT = path.dirname(fileURLToPath(import.meta.url));
const PUBLIC_DIR = path.join(ROOT, 'public');
const SRC_DIR = path.join(ROOT, 'src');
const FIXTURES_DIR = path.join(ROOT, 'fixtures');

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
};

function sendJson(res, status, payload) {
  const body = JSON.stringify(payload);
  res.writeHead(status, { 'content-type': 'application/json; charset=utf-8', 'content-length': Buffer.byteLength(body) });
  res.end(body);
}

function readBody(req, limit = 4 * 1024 * 1024) {
  return new Promise((resolve, reject) => {
    let size = 0;
    const chunks = [];
    req.on('data', (c) => {
      size += c.length;
      if (size > limit) {
        reject(Object.assign(new Error('请求体过大'), { status: 413 }));
        req.destroy();
        return;
      }
      chunks.push(c);
    });
    req.on('end', () => resolve(Buffer.concat(chunks).toString('utf8')));
    req.on('error', reject);
  });
}

// 只放行明确登记的静态文件，避免路径穿越。
const STATIC_ROUTES = new Map([
  ['/', path.join(PUBLIC_DIR, 'index.html')],
  ['/index.html', path.join(PUBLIC_DIR, 'index.html')],
  ['/app.js', path.join(PUBLIC_DIR, 'app.js')],
  ['/app.css', path.join(PUBLIC_DIR, 'app.css')],
  ['/src/core.mjs', path.join(SRC_DIR, 'core.mjs')],
  ['/fixtures/paste.json', path.join(FIXTURES_DIR, 'paste.json')],
]);

export function createServer({ dataDir = path.join(ROOT, 'data') } = {}) {
  const storeFile = path.join(dataDir, 'store.json');

  async function loadStore() {
    try {
      return JSON.parse(await fs.readFile(storeFile, 'utf8'));
    } catch {
      return { docs: {} };
    }
  }
  async function saveStore(store) {
    await fs.mkdir(dataDir, { recursive: true });
    const tmp = `${storeFile}.tmp-${process.pid}`;
    await fs.writeFile(tmp, JSON.stringify(store, null, 2));
    await fs.rename(tmp, storeFile);
  }

  const server = http.createServer(async (req, res) => {
    try {
      const url = new URL(req.url, 'http://local');
      const route = `${req.method} ${url.pathname}`;

      if (req.method === 'GET' && STATIC_ROUTES.has(url.pathname)) {
        const file = STATIC_ROUTES.get(url.pathname);
        const body = await fs.readFile(file);
        res.writeHead(200, { 'content-type': MIME[path.extname(file)] || 'application/octet-stream' });
        res.end(body);
        return;
      }

      if (route === 'GET /api/documents') {
        const store = await loadStore();
        sendJson(res, 200, { documents: Object.keys(store.docs) });
        return;
      }

      const docMatch = /^\/api\/documents\/([A-Za-z0-9_-]+)$/.exec(url.pathname);
      if (docMatch) {
        const id = docMatch[1];
        const store = await loadStore();
        if (req.method === 'GET') {
          if (!store.docs[id]) { sendJson(res, 404, { error: 'document_not_found' }); return; }
          sendJson(res, 200, store.docs[id]);
          return;
        }
        if (req.method === 'PUT') {
          const parsed = JSON.parse(await readBody(req));
          if (!parsed.document || parsed.document.type !== 'doc') {
            sendJson(res, 400, { error: 'bad_document' }); return;
          }
          store.docs[id] = { document: parsed.document, history: [] };
          await saveStore(store);
          sendJson(res, 200, store.docs[id]);
          return;
        }
      }

      const pasteMatch = /^\/api\/documents\/([A-Za-z0-9_-]+)\/paste$/.exec(url.pathname);
      if (pasteMatch && req.method === 'POST') {
        const id = pasteMatch[1];
        const store = await loadStore();
        if (!store.docs[id]) { sendJson(res, 404, { error: 'document_not_found' }); return; }
        const body = JSON.parse(await readBody(req));
        const entry = store.docs[id];
        const result = pasteDocument({
          document: entry.document,
          target: body.target,
          clipboard: body.clipboard,
        });
        if (result.errors.length) {
          // 被拒绝的粘贴不落盘，文档保持原样。
          sendJson(res, 409, result);
          return;
        }
        entry.history.push({
          at: new Date().toISOString(),
          source: result.source,
          beforeVersion: entry.document.version,
          afterVersion: result.document.version,
          warnings: result.warnings,
          before: entry.document,
          after: result.document,
        });
        entry.document = result.document;
        await saveStore(store);
        sendJson(res, 200, result);
        return;
      }

      const undoMatch = /^\/api\/documents\/([A-Za-z0-9_-]+)\/undo$/.exec(url.pathname);
      if (undoMatch && req.method === 'POST') {
        const id = undoMatch[1];
        const store = await loadStore();
        const entry = store.docs[id];
        if (!entry) { sendJson(res, 404, { error: 'document_not_found' }); return; }
        const last = entry.history.pop();
        if (!last) { sendJson(res, 409, { error: 'nothing_to_undo' }); return; }
        entry.document = last.before;
        await saveStore(store);
        sendJson(res, 200, { document: entry.document, undone: last });
        return;
      }

      sendJson(res, 404, { error: 'not_found', route });
    } catch (err) {
      if (err instanceof SyntaxError) { sendJson(res, 400, { error: 'bad_json', message: err.message }); return; }
      sendJson(res, 500, { error: 'server_error', message: err.message });
    }
  });

  return server;
}

// 直接运行：node server.mjs（PORT 环境变量可改端口）。
const invokedDirectly = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (invokedDirectly) {
  const port = Number(process.env.PORT || 8080);
  createServer().listen(port, '127.0.0.1', () => {
    console.log(`paste prototype: http://127.0.0.1:${port}/`);
  });
}
