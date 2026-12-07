// 本地版本决议工作台服务：不访问任何真实注册表，不安装任何包。
// 仅使用 Node 内置模块。计划保存在 DATA_DIR（默认 ./data/plans），
// 与 fixtures/ 及任何实际项目锁文件隔离，绝不会回写项目目录。

import http from 'node:http';
import { readFile, writeFile, mkdir, readdir } from 'node:fs/promises';
import { existsSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { randomUUID } from 'node:crypto';
import { resolveVersions, explainCandidates } from './src/core.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const PUBLIC_DIR = path.join(HERE, 'public');
const FIXTURE = path.join(HERE, 'fixtures', 'catalog.json');
const DATA_DIR = process.env.DATA_DIR
  ? path.resolve(process.env.DATA_DIR)
  : path.join(HERE, 'data');
const PLANS_DIR = path.join(DATA_DIR, 'plans');
const PORT = Number(process.env.PORT || 8137);

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.svg': 'image/svg+xml',
};

function sendJson(res, status, payload) {
  const body = JSON.stringify(payload, null, 2);
  res.writeHead(status, { 'content-type': MIME['.json'], 'content-length': Buffer.byteLength(body) });
  res.end(body);
}

function readBody(req) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let size = 0;
    req.on('data', (c) => {
      size += c.length;
      if (size > 2 * 1024 * 1024) {
        reject(new Error('请求体过大'));
        req.destroy();
        return;
      }
      chunks.push(c);
    });
    req.on('end', () => resolve(Buffer.concat(chunks).toString('utf8')));
    req.on('error', reject);
  });
}

// 仅允许读取 public/ 与 src/ 内的静态文件，拒绝任何路径逃逸。
async function serveStatic(res, urlPath) {
  let base = PUBLIC_DIR;
  let rel;
  if (urlPath === '/') {
    rel = 'index.html';
  } else if (urlPath.startsWith('/src/')) {
    base = HERE;
    rel = urlPath.slice(1); // src/...
  } else {
    rel = urlPath.slice(1);
  }
  const filePath = path.normalize(path.join(base, rel));
  if (!filePath.startsWith(base + path.sep)) {
    sendJson(res, 403, { error: 'forbidden' });
    return;
  }
  try {
    const body = await readFile(filePath);
    res.writeHead(200, { 'content-type': MIME[path.extname(filePath)] || 'application/octet-stream' });
    res.end(body);
  } catch {
    sendJson(res, 404, { error: 'not found', path: urlPath });
  }
}

export function createHandler() {
  return async function handler(req, res) {
    const url = new URL(req.url, 'http://localhost');
    const route = `${req.method} ${url.pathname}`;
    try {
      if (req.method === 'GET' && !url.pathname.startsWith('/api/')) {
        await serveStatic(res, url.pathname);
        return;
      }

      if (route === 'GET /api/catalog') {
        const raw = await readFile(FIXTURE, 'utf8');
        res.writeHead(200, { 'content-type': MIME['.json'] });
        res.end(raw);
        return;
      }

      if (route === 'GET /api/plans') {
        await mkdir(PLANS_DIR, { recursive: true });
        const files = (await readdir(PLANS_DIR)).filter((f) => f.endsWith('.json')).sort();
        const plans = [];
        for (const f of files) {
          const p = JSON.parse(await readFile(path.join(PLANS_DIR, f), 'utf8'));
          plans.push({ id: p.id, createdAt: p.createdAt, note: p.note, status: p.result.status, changedCount: p.result.changedCount });
        }
        sendJson(res, 200, { plans });
        return;
      }

      if (route === 'POST /api/plans') {
        const text = await readBody(req);
        let payload;
        try {
          payload = JSON.parse(text);
        } catch {
          sendJson(res, 400, { error: '请求体不是合法 JSON' });
          return;
        }
        const input = payload && payload.input;
        if (!input || typeof input !== 'object') {
          sendJson(res, 400, { error: '缺少 input 字段' });
          return;
        }
        // 服务端重新决议，不信任客户端带来的结果。
        const result = resolveVersions(input);
        const explanation = explainCandidates(input);
        const id = randomUUID();
        const plan = {
          id,
          createdAt: new Date().toISOString(),
          note: typeof payload.note === 'string' ? payload.note.slice(0, 200) : '',
          input,
          result,
          // 导出的锁就是当前选择；回读该锁作为 lock 输入时必须得到同一选择。
          exportedLock: result.status === 'resolved' ? { ...result.selection } : null,
          explanation,
        };
        await mkdir(PLANS_DIR, { recursive: true });
        await writeFile(path.join(PLANS_DIR, `${id}.json`), JSON.stringify(plan, null, 2));
        sendJson(res, 201, plan);
        return;
      }

      const planMatch = /^\/api\/plans\/([A-Za-z0-9-]+)$/.exec(url.pathname);
      if (req.method === 'GET' && planMatch) {
        const file = path.join(PLANS_DIR, `${planMatch[1]}.json`);
        if (!existsSync(file)) {
          sendJson(res, 404, { error: '计划不存在' });
          return;
        }
        const plan = JSON.parse(await readFile(file, 'utf8'));
        sendJson(res, 200, plan);
        return;
      }

      if (route === 'POST /api/resolve') {
        const text = await readBody(req);
        let input;
        try {
          input = JSON.parse(text);
        } catch {
          sendJson(res, 400, { error: '请求体不是合法 JSON' });
          return;
        }
        sendJson(res, 200, { result: resolveVersions(input), explanation: explainCandidates(input) });
        return;
      }

      sendJson(res, 404, { error: 'unknown route', route });
    } catch (err) {
      sendJson(res, 500, { error: String((err && err.message) || err) });
    }
  };
}

export function createServer() {
  return http.createServer(createHandler());
}

// 仅在被直接执行时监听端口；被测试 import 时不自动监听。
const isDirectRun = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (isDirectRun) {
  const server = createServer();
  server.listen(PORT, '127.0.0.1', () => {
    const addr = server.address();
    // 测试通过解析这一行拿到实际端口（PORT=0 时由系统分配）。
    console.log(`LISTENING ${addr.port}`);
  });
}
