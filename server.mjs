// server.mjs — 浏览器 Git 部分暂存工作面（零 npm 依赖，仅用 Node 内置模块 + 本机 git）。
//
// 启动：node server.mjs            （默认 http://127.0.0.1:8787）
//   环境变量：PORT、STAGING_REPO（专用夹具仓目录）、STAGING_PATH（同一路径）
//   首次启动会从 fixtures/staging.json 在 runtime/fixture-repo 构造演示小仓。
//
// 也导出 createApp() 供测试在不监听端口的情况下直接驱动请求处理函数。

import http from 'node:http';
import { readFileSync, existsSync, createReadStream } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join, normalize, extname, resolve } from 'node:path';
import {
  readState,
  applySelection,
  publicState,
  ensureFixtureRepo,
  resetFixtureRepo,
  externalProcessIndexChange,
  holdIndexLock,
  releaseIndexLock,
  gitVersion,
  GitStoreError,
  ConflictError,
  LockBusyError,
  UnsupportedPathError,
  PlanValidationError,
} from './src/git-store.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const FIXTURE_PATH = join(HERE, 'fixtures', 'staging.json');
const FIXTURE = JSON.parse(readFileSync(FIXTURE_PATH, 'utf8'));
export const DEFAULT_REPO_ROOT = join(HERE, 'runtime', 'fixture-repo');
export const DEFAULT_TARGET_PATH = FIXTURE.path;
const MAX_BODY_BYTES = 2 * 1024 * 1024;

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.ico': 'image/x-icon',
};

function sendJson(res, status, payload) {
  const body = JSON.stringify(payload);
  res.writeHead(status, {
    'content-type': 'application/json; charset=utf-8',
    'content-length': Buffer.byteLength(body),
    'cache-control': 'no-store',
  });
  res.end(body);
}

function readJsonBody(req) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let size = 0;
    let settled = false;
    req.on('data', (chunk) => {
      size += chunk.length;
      if (size > MAX_BODY_BYTES) {
        if (!settled) {
          settled = true;
          reject(new Error('BODY_TOO_LARGE'));
        }
        req.destroy();
        return;
      }
      chunks.push(chunk);
    });
    req.on('end', () => {
      if (settled) return;
      settled = true;
      if (chunks.length === 0) return resolve({});
      try {
        resolve(JSON.parse(Buffer.concat(chunks).toString('utf8')));
      } catch (err) {
        reject(new Error('INVALID_JSON'));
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

function serveStatic(res, relPath, fsRoot, fallbackFile) {
  // 只允许根目录内的已知静态文件，规范化后防穿越。
  const safe = normalize(relPath).replace(/^(\.\.[/\\])+/, '');
  const filePath = join(fsRoot, safe);
  if (!filePath.startsWith(fsRoot)) {
    sendJson(res, 403, { ok: false, code: 'FORBIDDEN_PATH' });
    return;
  }
  if (!existsSync(filePath) || !filePath.startsWith(fsRoot)) {
    if (fallbackFile) return serveStatic(res, fallbackFile, fsRoot);
    sendJson(res, 404, { ok: false, code: 'NOT_FOUND' });
    return;
  }
  const type = MIME[extname(filePath).toLowerCase()] || 'application/octet-stream';
  res.writeHead(200, { 'content-type': type, 'cache-control': 'no-cache' });
  createReadStream(filePath).pipe(res);
}

function errorStatus(err) {
  if (err instanceof LockBusyError) return 409;
  if (err instanceof ConflictError) return 409;
  if (err instanceof PlanValidationError) return 400;
  if (err instanceof UnsupportedPathError) return 422;
  if (err instanceof GitStoreError && (err.code === 'INVALID_PATH')) return 400;
  return 500;
}

export function createApp(options = {}) {
  const repoRoot = options.repoRoot ?? process.env.STAGING_REPO ?? DEFAULT_REPO_ROOT;
  const targetPath = options.path ?? process.env.STAGING_PATH ?? DEFAULT_TARGET_PATH;
  const autoEnsure = options.ensure ?? (options.repoRoot === undefined && process.env.STAGING_REPO === undefined);
  if (autoEnsure) {
    try {
      ensureFixtureRepo(repoRoot, FIXTURE);
    } catch (err) {
      console.error('[server] 夹具仓初始化失败:', err);
    }
  }

  const handler = async (req, res) => {
    const url = new URL(req.url || '/', 'http://127.0.0.1');
    const pathname = url.pathname;
    const method = req.method || 'GET';

    try {
      // ---------- 静态页面与同源 core 模块 ----------
      if (method === 'GET' && (pathname === '/' || pathname === '/index.html')) {
        return serveStatic(res, 'index.html', join(HERE, 'public'));
      }
      if (method === 'GET' && pathname === '/app.js') {
        return serveStatic(res, 'app.js', join(HERE, 'public'));
      }
      if (method === 'GET' && pathname === '/styles.css') {
        return serveStatic(res, 'styles.css', join(HERE, 'public'));
      }
      if (method === 'GET' && (pathname === '/core.mjs' || pathname === '/src/core.mjs')) {
        return serveStatic(res, 'core.mjs', join(HERE, 'src'));
      }
      if (method === 'GET' && pathname === '/favicon.ico') {
        res.writeHead(204);
        return res.end();
      }

      // ---------- API ----------
      if (method === 'GET' && pathname === '/api/health') {
        return sendJson(res, 200, {
          ok: true,
          gitVersion: gitVersion(repoRoot),
          repoRoot,
          path: targetPath,
          node: process.version,
        });
      }

      if (method === 'GET' && pathname === '/api/state') {
        const state = readState(repoRoot, targetPath);
        return sendJson(res, 200, { ok: true, state: publicState(state) });
      }

      if (method === 'POST' && pathname === '/api/apply') {
        const body = await readJsonBody(req);
        const result = applySelection(repoRoot, targetPath, body);
        return sendJson(res, 200, { ok: true, ...result });
      }

      if (method === 'POST' && pathname === '/api/demo/external-change') {
        // 演示“另一进程改变 index”：独立 git add 子进程，返回的新状态供按钮刷新。
        const state = externalProcessIndexChange(repoRoot, targetPath);
        return sendJson(res, 200, { ok: true, state: publicState(state) });
      }

      if (method === 'POST' && pathname === '/api/demo/reset') {
        resetFixtureRepo(repoRoot, FIXTURE);
        const state = readState(repoRoot, targetPath);
        return sendJson(res, 200, { ok: true, state: publicState(state) });
      }

      if (method === 'POST' && pathname === '/api/demo/hold-lock') {
        const info = holdIndexLock(repoRoot);
        return sendJson(res, 200, { ok: true, ...info });
      }

      if (method === 'POST' && pathname === '/api/demo/release-lock') {
        const released = releaseIndexLock(repoRoot);
        return sendJson(res, 200, { ok: true, released });
      }

      return sendJson(res, 404, { ok: false, code: 'NOT_FOUND', path: pathname });
    } catch (err) {
      if (err?.message === 'INVALID_JSON') return sendJson(res, 400, { ok: false, code: 'INVALID_JSON' });
      if (err?.message === 'BODY_TOO_LARGE') return sendJson(res, 413, { ok: false, code: 'BODY_TOO_LARGE' });
      const status = errorStatus(err);
      if (status >= 500) console.error('[server]', err);
      const payload = {
        ok: false,
        code: err?.code || 'INTERNAL',
        message: err?.message || String(err),
      };
      if (err?.details) payload.details = err.details;
      return sendJson(res, status, payload);
    }
  };

  return { handler, repoRoot, path: targetPath };
}

export function startServer(options = {}) {
  const app = createApp(options);
  const server = http.createServer(app.handler);
  const port = Number(options.port ?? process.env.PORT ?? 8787);
  const host = options.host ?? process.env.HOST ?? '127.0.0.1';
  server.on('error', (err) => {
    console.error(`[server] 无法监听 ${host}:${port}: ${err.code || err.message}`);
    if (err.code === 'EADDRINUSE') {
      console.error(`[server] 端口被占用，可改用 PORT=<其他端口> node server.mjs`);
    } else if (err.code === 'EPERM' || err.code === 'EACCES') {
      console.error('[server] 当前环境禁止绑定本地端口（沙箱网络限制）；在普通终端中运行，或允许本地端口绑定后重试。');
    }
    process.exit(1);
  });
  server.listen(port, host, () => {
    console.log(`Git 部分暂存工作面已启动: http://${host}:${server.address().port}/`);
    console.log(`夹具仓: ${app.repoRoot}（目标路径 ${app.path}）`);
    console.log(`Git: ${gitVersion(app.repoRoot) ?? '未找到 git'}`);
  });
  return server;
}

const invokedDirectly = process.argv[1] && fileURLToPath(import.meta.url) === resolve(process.argv[1]);
if (invokedDirectly) {
  startServer();
}
