// 本地国际化消息工作台服务：静态页面 + 项目/版本 API。
// 仅使用 Node 内置模块，不调用任何翻译服务。

import http from 'node:http';
import { readFile, writeFile, mkdir } from 'node:fs/promises';
import { existsSync, readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = path.dirname(fileURLToPath(import.meta.url));
const PUBLIC_DIR = path.join(ROOT, 'public');
const SRC_DIR = path.join(ROOT, 'src');
const MAX_VERSIONS = 50;
const MAX_BODY = 1024 * 1024;

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
};

function seedProject() {
  const fixture = JSON.parse(readFileSync(path.join(ROOT, 'fixtures', 'messages.json'), 'utf8'));
  const locales = Object.keys(fixture.messages);
  return {
    locales,
    sourceLocale: locales[0] ?? 'en',
    keys: ['demo'],
    messages: { demo: { ...fixture.messages } },
    values: { ...fixture.values },
    variableTypes: { ...fixture.variableTypes },
    localeValues: Object.fromEntries(locales.map((l) => [l, {}])),
    slots: { ...fixture.slots },
  };
}

async function loadStore(dataDir) {
  const file = path.join(dataDir, 'store.json');
  if (existsSync(file)) {
    try {
      const data = JSON.parse(await readFile(file, 'utf8'));
      if (data && typeof data === 'object' && data.project && typeof data.project === 'object') {
        return {
          project: data.project,
          versions: Array.isArray(data.versions) ? data.versions : [],
          nextId: Number.isInteger(data.nextId) ? data.nextId : 1,
        };
      }
    } catch {
      // 存储损坏时回退到 fixtures 种子
    }
  }
  return { project: seedProject(), versions: [], nextId: 1 };
}

/**
 * 构建请求处理器与存储。与 startServer 分离，便于在无法绑定端口的环境
 * （如禁用 listen 的沙箱）里直接驱动同一套 API 逻辑。
 */
export async function createApp({ dataDir = process.env.I18N_DATA_DIR ?? path.join(ROOT, 'data') } = {}) {
  await mkdir(dataDir, { recursive: true });
  const store = await loadStore(dataDir);
  let writeQueue = Promise.resolve();
  const persist = () => {
    writeQueue = writeQueue.then(() =>
      writeFile(path.join(dataDir, 'store.json'), JSON.stringify(store, null, 2)),
    );
    return writeQueue;
  };

  const sendJson = (res, status, obj) => {
    res.writeHead(status, { 'content-type': 'application/json; charset=utf-8' });
    res.end(JSON.stringify(obj));
  };

  const readBody = (req) =>
    new Promise((resolve, reject) => {
      let size = 0;
      const chunks = [];
      req.on('data', (c) => {
        size += c.length;
        if (size > MAX_BODY) {
          reject(new Error('request body too large'));
          req.destroy?.();
          return;
        }
        chunks.push(Buffer.isBuffer(c) ? c : Buffer.from(c));
      });
      req.on('end', () => resolve(Buffer.concat(chunks).toString('utf8')));
      req.on('error', reject);
    });

  const handler = async (req, res) => {
    try {
      const url = new URL(req.url, 'http://localhost');

      if (url.pathname === '/api/state' && req.method === 'GET') {
        sendJson(res, 200, {
          project: store.project,
          versions: store.versions.map(({ id, savedAt }) => ({ id, savedAt })),
        });
        return;
      }

      if (url.pathname === '/api/project' && req.method === 'PUT') {
        let body;
        try {
          body = JSON.parse(await readBody(req));
        } catch {
          sendJson(res, 400, { ok: false, error: 'invalid JSON body' });
          return;
        }
        if (!body || typeof body !== 'object' || typeof body.messages !== 'object' || body.messages === null) {
          sendJson(res, 400, { ok: false, error: 'project must be an object with a messages map' });
          return;
        }
        store.project = body;
        const version = { id: store.nextId++, savedAt: new Date().toISOString(), project: body };
        store.versions.push(version);
        if (store.versions.length > MAX_VERSIONS) store.versions.splice(0, store.versions.length - MAX_VERSIONS);
        await persist();
        sendJson(res, 200, { ok: true, version: { id: version.id, savedAt: version.savedAt } });
        return;
      }

      if (url.pathname === '/api/version' && req.method === 'GET') {
        const id = Number(url.searchParams.get('id'));
        const v = store.versions.find((x) => x.id === id);
        if (!v) {
          sendJson(res, 404, { ok: false, error: 'version not found' });
          return;
        }
        sendJson(res, 200, { id: v.id, savedAt: v.savedAt, project: v.project });
        return;
      }

      if (req.method === 'GET') {
        let filePath;
        if (url.pathname === '/' || url.pathname === '/index.html') {
          filePath = path.join(PUBLIC_DIR, 'index.html');
        } else if (url.pathname.startsWith('/src/')) {
          filePath = path.join(ROOT, url.pathname);
        } else {
          filePath = path.join(PUBLIC_DIR, url.pathname);
        }
        const normalized = path.normalize(filePath);
        if (
          !normalized.startsWith(PUBLIC_DIR + path.sep) &&
          !normalized.startsWith(SRC_DIR + path.sep) &&
          normalized !== path.join(PUBLIC_DIR, 'index.html')
        ) {
          sendJson(res, 403, { ok: false, error: 'forbidden' });
          return;
        }
        try {
          const content = await readFile(normalized);
          res.writeHead(200, { 'content-type': MIME[path.extname(normalized)] ?? 'application/octet-stream' });
          res.end(content);
        } catch {
          sendJson(res, 404, { ok: false, error: 'not found' });
        }
        return;
      }

      sendJson(res, 404, { ok: false, error: 'not found' });
    } catch (err) {
      sendJson(res, 500, { ok: false, error: String(err?.message ?? err) });
    }
  };

  return { handler, store };
}

export async function startServer({
  port = Number(process.env.PORT ?? 4173),
  host = process.env.HOST ?? '127.0.0.1',
  dataDir,
} = {}) {
  const app = await createApp({ dataDir: dataDir ?? process.env.I18N_DATA_DIR ?? path.join(ROOT, 'data') });
  const server = http.createServer((req, res) => void app.handler(req, res));

  await new Promise((resolve, reject) => {
    server.once('error', reject);
    server.listen(port, host, resolve);
  });
  const address = server.address();
  return {
    server,
    port: address.port,
    host,
    close: () =>
      new Promise((resolve, reject) => {
        server.close((err) => (err ? reject(err) : resolve()));
        server.closeAllConnections?.();
      }),
  };
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  startServer().then((app) => {
    console.log(`i18n workbench listening on http://${app.host}:${app.port}`);
  });
}
