// 纽结平滑态工作台：原生 Node HTTP 服务，无第三方依赖。
// 负责静态页面、图版本持久化（绑定端口拓扑哈希）与计算结果保存。
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import { fileURLToPath } from 'node:url';
import { analyzeKnot, canonicalTopology } from './src/core.mjs';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const PUBLIC_DIR = path.join(__dirname, 'public');
const DATA_DIR = process.env.KNOT_DATA_DIR || path.join(process.cwd(), 'data');
const DB_FILE = path.join(DATA_DIR, 'db.json');

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
};

function loadDb() {
  try {
    return JSON.parse(fs.readFileSync(DB_FILE, 'utf8'));
  } catch {
    return { graphs: [] };
  }
}

let db = loadDb();

function saveDb() {
  fs.mkdirSync(DATA_DIR, { recursive: true });
  const tmp = path.join(DATA_DIR, `.db.${process.pid}.${crypto.randomUUID()}.tmp`);
  fs.writeFileSync(tmp, JSON.stringify(db, null, 2));
  fs.renameSync(tmp, DB_FILE);
}

function topologyHash(graph) {
  return crypto.createHash('sha256').update(canonicalTopology(graph)).digest('hex');
}

function readBody(req) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    req.on('data', (c) => chunks.push(Buffer.from(c)));
    req.on('end', () => {
      const raw = Buffer.concat(chunks).toString('utf8');
      if (!raw) return resolve({});
      try {
        resolve(JSON.parse(raw));
      } catch (e) {
        reject(new Error(`请求体不是合法 JSON: ${e.message}`));
      }
    });
    req.on('error', reject);
  });
}

function sendJson(res, status, payload) {
  const body = JSON.stringify(payload);
  res.writeHead(status, { 'content-type': MIME['.json'], 'content-length': Buffer.byteLength(body) });
  res.end(body);
}

function summarize(analysis) {
  return {
    status: analysis.status,
    writhe: analysis.writhe,
    bracket: analysis.bracket,
    normalized: analysis.normalized,
    stateCount: analysis.states.length,
  };
}

// 剥离画布坐标等纯展示字段，只保留组合拓扑入库。
function stripView(graph) {
  return {
    crossings: graph.crossings.map((c) => ({ id: c.id, over: c.over, incoming: [...c.incoming] })),
    edges: graph.edges.map((e) => e.map((pt) => [pt[0], pt[1]])),
    freeLoops: graph.freeLoops ?? 0,
  };
}

function buildVersion(graph) {
  const clean = stripView(graph);
  const analysis = analyzeKnot(clean);
  if (analysis.status !== 'ok') {
    return { error: analysis };
  }
  return {
    version: 0, // 由调用方编号
    createdAt: new Date().toISOString(),
    topologyHash: topologyHash(clean),
    graph: clean,
    analysis: summarize(analysis),
  };
}

async function handleApi(req, res, url) {
  const parts = url.pathname.split('/').filter(Boolean); // ['api', ...]
  const route = parts.slice(1).join('/');

  if (req.method === 'GET' && route === 'health') {
    return sendJson(res, 200, { ok: true, graphs: db.graphs.length });
  }

  if (req.method === 'GET' && route === 'graphs') {
    return sendJson(
      res,
      200,
      db.graphs.map((g) => ({
        id: g.id,
        name: g.name,
        createdAt: g.createdAt,
        updatedAt: g.updatedAt,
        versions: g.versions.map((v) => ({
          version: v.version,
          createdAt: v.createdAt,
          topologyHash: v.topologyHash,
          analysis: v.analysis,
        })),
      })),
    );
  }

  if (req.method === 'POST' && route === 'graphs') {
    let payload;
    try {
      payload = await readBody(req);
    } catch (e) {
      return sendJson(res, 400, { errors: [e.message] });
    }
    const name = typeof payload.name === 'string' && payload.name.trim() ? payload.name.trim() : '未命名图';
    if (!payload.graph || typeof payload.graph !== 'object') {
      return sendJson(res, 400, { errors: ['缺少 graph 字段'] });
    }
    const built = buildVersion(payload.graph);
    if (built.error) return sendJson(res, 400, { errors: built.error.errors });
    const existing = db.graphs.find((g) => g.name === name);
    const now = new Date().toISOString();
    if (existing) {
      built.version = existing.versions.length + 1;
      existing.versions.push(built);
      existing.updatedAt = now;
      saveDb();
      return sendJson(res, 201, { id: existing.id, name, ...built });
    }
    built.version = 1;
    const doc = { id: crypto.randomUUID(), name, createdAt: now, updatedAt: now, versions: [built] };
    db.graphs.push(doc);
    saveDb();
    return sendJson(res, 201, { id: doc.id, name, ...built });
  }

  const m = route.match(/^graphs\/([^/]+)(?:\/versions(?:\/(\d+))?)?$/);
  if (m) {
    const doc = db.graphs.find((g) => g.id === m[1]);
    if (!doc) return sendJson(res, 404, { errors: [`图不存在: ${m[1]}`] });
    if (!m[2] && req.method === 'GET') {
      return sendJson(res, 200, doc);
    }
    if (m[2] === undefined && req.method === 'POST') {
      let payload;
      try {
        payload = await readBody(req);
      } catch (e) {
        return sendJson(res, 400, { errors: [e.message] });
      }
      if (!payload.graph || typeof payload.graph !== 'object') {
        return sendJson(res, 400, { errors: ['缺少 graph 字段'] });
      }
      const built = buildVersion(payload.graph);
      if (built.error) return sendJson(res, 400, { errors: built.error.errors });
      built.version = doc.versions.length + 1;
      doc.versions.push(built);
      doc.updatedAt = new Date().toISOString();
      saveDb();
      return sendJson(res, 201, { id: doc.id, name: doc.name, ...built });
    }
    if (m[2] && req.method === 'GET') {
      const v = doc.versions.find((x) => x.version === Number(m[2]));
      if (!v) return sendJson(res, 404, { errors: [`版本不存在: ${m[2]}`] });
      return sendJson(res, 200, v);
    }
  }

  return sendJson(res, 404, { errors: [`没有该 API 路由: ${url.pathname}`] });
}

function serveStatic(req, res, url) {
  const rel = url.pathname === '/' ? '/index.html' : url.pathname;
  const safe = path.normalize(rel).replace(/^(\.\.[/\\])+/, '');
  let file;
  if (safe.startsWith('/src/')) {
    file = path.join(__dirname, safe); // 浏览器以 ES module 方式复用同一套核心算法
  } else {
    file = path.join(PUBLIC_DIR, safe);
  }
  const roots = [PUBLIC_DIR, path.join(__dirname, 'src')];
  if (!roots.some((root) => file.startsWith(root + path.sep) || file === root)) {
    res.writeHead(403);
    return res.end('forbidden');
  }
  fs.readFile(file, (err, data) => {
    if (err) {
      res.writeHead(404, { 'content-type': 'text/plain; charset=utf-8' });
      return res.end('not found');
    }
    const type = MIME[path.extname(file)] || 'application/octet-stream';
    res.writeHead(200, { 'content-type': type });
    res.end(data);
  });
}

export function handler(req, res) {
  const url = new URL(req.url, 'http://localhost');
  if (url.pathname.startsWith('/api/')) {
    handleApi(req, res, url).catch((e) => sendJson(res, 500, { errors: [e.message] }));
    return;
  }
  if (req.method !== 'GET' && req.method !== 'HEAD') {
    res.writeHead(405, { 'content-type': 'text/plain; charset=utf-8' });
    return res.end('method not allowed');
  }
  serveStatic(req, res, url);
}

// 允许测试在同一数据目录上重建服务实例，验证重启恢复。
export function createServer() {
  db = loadDb();
  return http.createServer(handler);
}

const invokedPath = process.argv[1] ? path.resolve(process.argv[1]) : '';
if (invokedPath === fileURLToPath(import.meta.url)) {
  const port = Number(process.env.PORT) || 8080;
  const server = createServer();
  server.on('error', (err) => {
    if (err.code === 'EADDRINUSE') console.error(`端口 ${port} 已被占用`);
    else if (err.code === 'EPERM') console.error(`绑定端口 ${port} 被系统策略拒绝（EPERM）：请在允许本地监听的环境运行，或调整沙箱 network.allowLocalBinding`);
    else console.error('服务启动失败：', err.message);
    process.exit(1);
  });
  server.listen(port, () => {
    console.log(`纽结工作台运行于 http://localhost:${port}（数据目录 ${DATA_DIR}）`);
  });
}
