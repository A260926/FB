// server.mjs
// 播报调试台的零依赖 Node 服务：
// - 静态托管 public/ 页面；/core.mjs 直接映射到 src/core.mjs（浏览器与测试共用同一份状态机）；
// - /fixtures/announcements.json 提供模拟通知样例；
// - /api/scenes 保存/读取/删除场景到本地 scenes/ 目录（不接真实上传服务）。
//
// 导出 createHandler(store) 与 createServer(store)，便于测试在不监听端口的情况下
// 直接用 mock req/res 验证路由；直接 `node server.mjs` 时才监听端口。
import http from 'node:http';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { createSceneStore, isValidSceneId } from './src/scene-store.mjs';

const ROOT = path.dirname(fileURLToPath(import.meta.url));
const DIR_PUBLIC = path.join(ROOT, 'public');
const DIR_SRC = path.join(ROOT, 'src');
const DIR_FIXTURES = path.join(ROOT, 'fixtures');
const DIR_SCENES = path.join(ROOT, 'scenes');

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.ico': 'image/x-icon',
  '.txt': 'text/plain; charset=utf-8',
};

const MAX_BODY_BYTES = 1_048_576;

async function readBody(req) {
  const chunks = [];
  let size = 0;
  for await (const chunk of req) {
    const buf = Buffer.isBuffer(chunk) ? chunk : Buffer.from(chunk);
    size += buf.length;
    if (size > MAX_BODY_BYTES) throw new Error('request body too large');
    chunks.push(buf);
  }
  return Buffer.concat(chunks).toString('utf8');
}

function sendJson(res, status, payload) {
  const body = JSON.stringify(payload);
  res.writeHead(status, {
    'content-type': 'application/json; charset=utf-8',
    'cache-control': 'no-store',
  });
  res.end(body);
}

function serveFile(res, filePath) {
  return readFile(filePath)
    .then((data) => {
      res.writeHead(200, {
        'content-type': MIME[path.extname(filePath).toLowerCase()] || 'application/octet-stream',
        'cache-control': 'no-store',
      });
      res.end(data);
    })
    .catch((err) => {
      if (err && err.code === 'ENOENT') {
        sendJson(res, 404, { error: 'not found', path: filePath });
      } else {
        sendJson(res, 500, { error: String(err?.message || err) });
      }
    });
}

// 把 URL 路径安全地映射到某个根目录内的文件，阻止路径穿越。
function resolveInside(rootDir, relPath) {
  const resolved = path.resolve(rootDir, relPath);
  if (resolved !== rootDir && !resolved.startsWith(rootDir + path.sep)) return null;
  return resolved;
}

async function handleStatic(req, res, pathname) {
  let decoded;
  try {
    decoded = decodeURIComponent(pathname);
  } catch {
    sendJson(res, 400, { error: 'malformed url encoding' });
    return;
  }

  // 显式映射：浏览器以 /core.mjs 导入与 Node 测试相同的核心模块。
  if (decoded === '/core.mjs') {
    await serveFile(res, path.join(DIR_SRC, 'core.mjs'));
    return;
  }
  if (decoded === '/scene-store.mjs') {
    await serveFile(res, path.join(DIR_SRC, 'scene-store.mjs'));
    return;
  }
  if (decoded.startsWith('/fixtures/')) {
    const rel = decoded.slice('/fixtures/'.length);
    const file = resolveInside(DIR_FIXTURES, rel);
    if (!file) {
      sendJson(res, 403, { error: 'forbidden' });
      return;
    }
    await serveFile(res, file);
    return;
  }

  let rel = decoded === '/' ? 'index.html' : decoded.replace(/^\/+/, '');
  if (rel === 'index.html' || rel === 'app.js' || rel === 'styles.css' || rel === 'favicon.ico') {
    const file = resolveInside(DIR_PUBLIC, rel);
    if (file) {
      await serveFile(res, file);
      return;
    }
  }
  // 其它静态资源也只允许落在 public 内。
  const file = resolveInside(DIR_PUBLIC, rel);
  if (file && !file.endsWith(path.sep)) {
    await serveFile(res, file);
    return;
  }
  sendJson(res, 404, { error: 'not found', path: pathname });
}

export function createHandler(store = createSceneStore(DIR_SCENES)) {
  return async function handler(req, res) {
    try {
      const url = new URL(req.url || '/', 'http://127.0.0.1');
      const pathname = url.pathname;
      const method = (req.method || 'GET').toUpperCase();

      if (pathname === '/api/health' && method === 'GET') {
        sendJson(res, 200, { ok: true, service: 'aria-announce-debug-console' });
        return;
      }

      if (pathname === '/api/scenes') {
        if (method === 'GET') {
          sendJson(res, 200, { scenes: await store.list() });
          return;
        }
        if (method === 'POST') {
          const body = await readBody(req);
          const payload = body ? JSON.parse(body) : {};
          const id =
            typeof payload.id === 'string' && isValidSceneId(payload.id)
              ? payload.id
              : `scene-${Date.now().toString(36)}`;
          const saved = await store.put(id, payload);
          sendJson(res, 201, { ok: true, scene: { id: saved.id, name: saved.name, updatedAt: saved.updatedAt } });
          return;
        }
        sendJson(res, 405, { error: 'method not allowed' });
        return;
      }

      const sceneMatch = pathname.match(/^\/api\/scenes\/([^/]+)$/);
      if (sceneMatch) {
        const id = sceneMatch[1]; // 保持原始编码；白名单正则会拒绝 % 与路径分隔。
        if (!isValidSceneId(id)) {
          sendJson(res, 400, { error: 'invalid scene id' });
          return;
        }
        if (method === 'GET') {
          try {
            const scene = await store.get(id);
            sendJson(res, 200, { scene });
          } catch (err) {
            if (err && err.code === 'ENOENT') sendJson(res, 404, { error: 'scene not found', id });
            else sendJson(res, 500, { error: String(err?.message || err) });
          }
          return;
        }
        if (method === 'PUT') {
          const body = await readBody(req);
          const payload = body ? JSON.parse(body) : {};
          const saved = await store.put(id, payload);
          sendJson(res, 200, { ok: true, scene: { id: saved.id, name: saved.name, updatedAt: saved.updatedAt } });
          return;
        }
        if (method === 'DELETE') {
          await store.remove(id);
          sendJson(res, 200, { ok: true, id });
          return;
        }
        sendJson(res, 405, { error: 'method not allowed' });
        return;
      }

      if (pathname.startsWith('/api/')) {
        sendJson(res, 404, { error: 'unknown api route', path: pathname });
        return;
      }

      if (method === 'GET' || method === 'HEAD') {
        await handleStatic(req, res, pathname);
        return;
      }
      sendJson(res, 405, { error: 'method not allowed' });
    } catch (err) {
      if (err instanceof SyntaxError) {
        sendJson(res, 400, { error: 'invalid JSON body' });
        return;
      }
      sendJson(res, 500, { error: String(err?.message || err) });
    }
  };
}

export function createServer(store) {
  return http.createServer(createHandler(store ?? createSceneStore(DIR_SCENES)));
}

const isMain =
  process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);

if (isMain) {
  const port = Number(process.env.PORT) || 4173;
  const host = process.env.HOST || '127.0.0.1';
  const server = createServer();
  server.listen(port, host, () => {
    console.log(`aria-live 播报调试台已启动: http://${host}:${port}/`);
    console.log('场景保存目录:', DIR_SCENES);
  });
}
