// server.mjs — 本地接缝配准工作台服务（仅 Node 内置模块）。
// 职责：托管 public/ 页面与 src/core.mjs；保存纸样边界与接缝版本到数据目录。
// 运行：node server.mjs            （默认 127.0.0.1:3000，可用 PORT / HOST / SEAM_DATA_DIR 覆盖）

import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { fitSeam } from './src/core.mjs';

const ROOT = path.dirname(fileURLToPath(import.meta.url));
const PUBLIC_DIR = path.join(ROOT, 'public');
const FIXTURE_PATH = path.join(ROOT, 'fixtures', 'seam.json');
const STORE_FILE = 'seam-store.json';

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.ico': 'image/x-icon',
};

// 静态资源白名单（本地工作台，避免路径穿越）。
const STATIC_ROUTES = new Map([
  ['/', { file: path.join(PUBLIC_DIR, 'index.html'), type: MIME['.html'] }],
  ['/index.html', { file: path.join(PUBLIC_DIR, 'index.html'), type: MIME['.html'] }],
  ['/app.js', { file: path.join(PUBLIC_DIR, 'app.js'), type: MIME['.js'] }],
  ['/styles.css', { file: path.join(PUBLIC_DIR, 'styles.css'), type: MIME['.css'] }],
  ['/src/core.mjs', { file: path.join(ROOT, 'src', 'core.mjs'), type: MIME['.mjs'] }],
  ['/fixtures/seam.json', { file: FIXTURE_PATH, type: MIME['.json'] }],
  ['/favicon.ico', { file: null, type: MIME['.ico'] }],
]);

function readJsonBody(req, limitBytes = 8 * 1024 * 1024) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let size = 0;
    req.on('data', (chunk) => {
      size += chunk.length;
      if (size > limitBytes) {
        reject(Object.assign(new Error('请求体过大'), { status: 413 }));
        req.destroy();
        return;
      }
      chunks.push(chunk);
    });
    req.on('end', () => {
      const raw = Buffer.concat(chunks).toString('utf8');
      if (raw.trim() === '') return resolve({});
      try {
        resolve(JSON.parse(raw));
      } catch (e) {
        reject(Object.assign(new Error(`JSON 解析失败：${e.message}`), { status: 400 }));
      }
    });
    req.on('error', reject);
  });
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

function sendText(res, status, text, type = 'text/plain; charset=utf-8') {
  res.writeHead(status, { 'content-type': type, 'content-length': Buffer.byteLength(text) });
  res.end(text);
}

/**
 * 版本存储：dataDir/seam-store.json 保存全部接缝版本与当前指针。
 * 首次启动用 fixtures/seam.json 播种一个成功版本。
 */
export class Store {
  constructor(dataDir) {
    this.dataDir = dataDir;
    this.file = path.join(dataDir, STORE_FILE);
    fs.mkdirSync(dataDir, { recursive: true });
    const loaded = this.#load();
    this.state = loaded.state;
    if (loaded.seeded) this.#persist(); // 首次启动把播种版本落盘
  }

  #load() {
    try {
      const raw = fs.readFileSync(this.file, 'utf8');
      const parsed = JSON.parse(raw);
      if (parsed && Array.isArray(parsed.versions) && parsed.versions.length > 0) {
        if (!parsed.currentId || !parsed.versions.some((v) => v.id === parsed.currentId)) {
          parsed.currentId = parsed.versions[parsed.versions.length - 1].id;
        }
        return { state: parsed, seeded: false };
      }
    } catch {
      // 首次运行或文件损坏时重新播种。
    }
    const seedSeam = JSON.parse(fs.readFileSync(FIXTURE_PATH, 'utf8'));
    const plan = fitSeam(seedSeam);
    if (plan.errors.length > 0) {
      throw new Error(`fixtures/seam.json 自身无法通过校验：${JSON.stringify(plan.errors)}`);
    }
    const now = new Date().toISOString();
    const seed = {
      id: 'seed-fixture',
      seq: 1,
      label: 'fixtures/seam.json 原创折线样例',
      savedAt: now,
      seam: seedSeam,
      plan,
    };
    return { state: { currentId: seed.id, versions: [seed] }, seeded: true };
  }

  #persist() {
    const tmp = `${this.file}.tmp-${process.pid}`;
    fs.writeFileSync(tmp, JSON.stringify(this.state, null, 2), 'utf8');
    fs.renameSync(tmp, this.file);
  }

  current() {
    return this.state.versions.find((v) => v.id === this.state.currentId) ?? this.state.versions[this.state.versions.length - 1];
  }

  listVersions() {
    return this.state.versions.map((v) => ({
      id: v.id, seq: v.seq, label: v.label, savedAt: v.savedAt,
      direction: v.seam?.direction,
      aLength: v.plan?.knots?.length ? v.plan.knots[v.plan.knots.length - 1].aDistance : null,
      segmentCount: Array.isArray(v.plan?.segments) ? v.plan.segments.length : 0,
    }));
  }

  getVersion(id) {
    return this.state.versions.find((v) => v.id === id) ?? null;
  }

  /** 校验并保存一个新接缝版本；非法输入抛出带 status=400 与 errors 的错误。 */
  saveVersion({ seam, label } = {}) {
    if (!seam || typeof seam !== 'object') {
      throw Object.assign(new Error('缺少 seam 文档'), { status: 400, errors: [{ code: 'BAD_INPUT', message: '请求体需要 { seam }' }] });
    }
    const plan = fitSeam(seam);
    if (plan.errors.length > 0) {
      throw Object.assign(new Error('接缝校验未通过'), { status: 400, errors: plan.errors });
    }
    const seq = this.state.versions.reduce((m, v) => Math.max(m, v.seq || 0), 0) + 1;
    const id = `v${Date.now().toString(36)}-${seq}-${Math.random().toString(36).slice(2, 7)}`;
    const record = {
      id,
      seq,
      label: typeof label === 'string' && label.trim() ? label.trim().slice(0, 120) : `接缝版本 ${seq}`,
      savedAt: new Date().toISOString(),
      seam,
      plan,
    };
    this.state.versions.push(record);
    this.state.currentId = id;
    this.#persist();
    return record;
  }

  setCurrent(id) {
    const rec = this.getVersion(id);
    if (!rec) throw Object.assign(new Error(`版本不存在：${id}`), { status: 404 });
    this.state.currentId = id;
    this.#persist();
    return rec;
  }
}

/** 构造 HTTP 请求监听器（也便于测试直接驱动）。 */
export function createHandler(store) {
  return async function handler(req, res) {
    try {
      const url = new URL(req.url || '/', 'http://127.0.0.1');
      const pathname = decodeURIComponent(url.pathname);
      const method = req.method || 'GET';

      if (pathname === '/api/state' && method === 'GET') {
        return sendJson(res, 200, {
          ok: true,
          current: store.current(),
          versions: store.listVersions(),
        });
      }

      if (pathname === '/api/versions' && method === 'GET') {
        return sendJson(res, 200, { ok: true, versions: store.state.versions });
      }

      if (pathname === '/api/versions' && method === 'POST') {
        const body = await readJsonBody(req);
        const record = store.saveVersion(body);
        return sendJson(res, 201, { ok: true, version: record });
      }

      const versionMatch = /^\/api\/versions\/([^/]+)$/.exec(pathname);
      if (versionMatch && method === 'GET') {
        const versionId = versionMatch[1]; // pathname 已经过 decodeURIComponent
        const found = store.getVersion(versionId);
        if (!found) return sendJson(res, 404, { ok: false, errors: [{ code: 'VERSION_NOT_FOUND', message: `版本不存在：${versionId}` }] });
        return sendJson(res, 200, { ok: true, version: found });
      }

      if (pathname === '/api/restore' && method === 'POST') {
        const body = await readJsonBody(req);
        const rec = store.setCurrent(body.id);
        return sendJson(res, 200, { ok: true, current: rec });
      }

      if (pathname.startsWith('/api/')) {
        return sendJson(res, 404, { ok: false, errors: [{ code: 'NO_ROUTE', message: `没有这个接口：${method} ${pathname}` }] });
      }

      // 静态资源。
      const route = STATIC_ROUTES.get(pathname);
      if (route) {
        if (!route.file) {
          res.writeHead(204);
          return res.end();
        }
        let data;
        try {
          data = fs.readFileSync(route.file);
        } catch {
          return sendText(res, 404, 'asset missing');
        }
        res.writeHead(200, { 'content-type': route.type, 'content-length': data.length });
        return res.end(data);
      }

      return sendText(res, 404, 'Not found');
    } catch (e) {
      const status = e.status || 500;
      if (status >= 500) console.error('[server]', e);
      return sendJson(res, status, { ok: false, errors: e.errors || [{ code: 'SERVER_ERROR', message: e.message }] });
    }
  };
}

/**
 * 启动真实 TCP HTTP 服务。返回 { server, store, port, close }。
 * 测试可传 port:0 使用随机端口、dataDir 使用临时目录。
 */
export async function startServer(options = {}) {
  const dataDir = options.dataDir || process.env.SEAM_DATA_DIR || path.join(ROOT, 'data');
  const host = options.host || process.env.HOST || '127.0.0.1';
  const port = options.port ?? Number(process.env.PORT || 3000);
  const store = new Store(dataDir);
  const server = http.createServer(createHandler(store));

  await new Promise((resolve, reject) => {
    const onError = (err) => {
      server.removeListener('listening', onListening);
      reject(err);
    };
    const onListening = () => {
      server.removeListener('error', onError);
      resolve();
    };
    server.once('error', onError);
    server.once('listening', onListening);
    server.listen(port, host);
  });

  return {
    server,
    store,
    host,
    port: server.address().port,
    close: () => new Promise((resolve, reject) => server.close((err) => (err ? reject(err) : resolve()))),
  };
}

const invokedDirectly = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (invokedDirectly) {
  startServer()
    .then(({ port }) => {
      console.log(`接缝配准工作台已启动：http://127.0.0.1:${port}/`);
      console.log(`数据目录：${process.env.SEAM_DATA_DIR || path.join(ROOT, 'data')}`);
    })
    .catch((err) => {
      console.error('服务启动失败：', err);
      process.exit(1);
    });
}
