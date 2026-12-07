/**
 * 双开关分组扫描输入原型 —— Node 本地服务（仅内置模块）。
 *
 * 职责：
 *   - 托管 public/ 页面与同一个 src/core.mjs（浏览器与服务端共用状态机）；
 *   - 以会话为单位保存 scanner 状态（内存 Map + 可选 JSON 文件持久化）；
 *   - 提供事件入口 POST /api/events：所有事件（tick/press/release/enable/undo）
 *     都经过同一个 dispatch 语义；过期/非法事件返回明确错误且不落库；
 *   - 刷新页面时 GET /api/state（携带 X-Session-Id 或 cookie）即可恢复当前组与历史。
 *
 * 运行：node server.mjs   （可选 PORT=4173 SCANNER_STORE=/path/to/sessions.json）
 */

import http from 'node:http';
import { writeFileSync, existsSync, mkdirSync, readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import os from 'node:os';
import { randomUUID } from 'node:crypto';
import { createScanner, dispatch, getView } from './src/core.mjs';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
export const REPO_ROOT = __dirname;
export const FIXTURE_PATH = path.join(REPO_ROOT, 'fixtures', 'scanner.json');
export const PUBLIC_DIR = path.join(REPO_ROOT, 'public');
export const CORE_PATH = path.join(REPO_ROOT, 'src', 'core.mjs');

export const DEFAULT_PORT = Number(process.env.PORT) || 4173;

export function loadFixtureConfig(file = FIXTURE_PATH) {
  const raw = JSON.parse(readFileSync(file, 'utf8'));
  if (!raw || !raw.config || !raw.config.root) {
    throw new Error(`fixture 缺少 config.root: ${file}`);
  }
  return raw.config;
}

/* ------------------------------------------------------------------ */
/* 会话存储                                                            */
/* ------------------------------------------------------------------ */

/**
 * 会话存储。file 为 null 时仅内存（测试用）；给出路径时每次变更同步落盘，
 * 服务重启后可恢复（刷新页面自然也能继续）。
 */
export class SessionStore {
  constructor(file = process.env.SCANNER_STORE || path.join(os.tmpdir(), 'two-switch-scanner-sessions.json')) {
    this.file = file || null;
    this.sessions = new Map();
    if (this.file && existsSync(this.file)) {
      try {
        const persisted = JSON.parse(readFileSync(this.file, 'utf8'));
        for (const [sid, state] of Object.entries(persisted.sessions ?? {})) {
          if (state && state.nodes) this.sessions.set(sid, state);
        }
      } catch (err) {
        // 损坏的存储不应阻止服务启动
        console.warn(`[scanner] 无法读取会话存储 ${this.file}: ${err.message}`);
      }
    }
  }

  create(config) {
    const sid = randomUUID();
    this.sessions.set(sid, createScanner(config));
    this.persist();
    return sid;
  }

  get(sid) {
    return this.sessions.get(sid) ?? null;
  }

  put(sid, state) {
    this.sessions.set(sid, state);
    this.persist();
  }

  reset(sid, config) {
    const state = createScanner(config);
    this.sessions.set(sid, state);
    this.persist();
    return state;
  }

  persist() {
    if (!this.file) return;
    try {
      mkdirSync(path.dirname(this.file), { recursive: true });
      writeFileSync(this.file, JSON.stringify({ sessions: Object.fromEntries(this.sessions) }, null, 2), 'utf8');
    } catch (err) {
      console.warn(`[scanner] 会话落盘失败: ${err.message}`);
    }
  }
}

/* ------------------------------------------------------------------ */
/* HTTP 工具                                                           */
/* ------------------------------------------------------------------ */

function sendJson(res, statusCode, payload, headers = {}) {
  const body = JSON.stringify(payload);
  res.writeHead(statusCode, {
    'Content-Type': 'application/json; charset=utf-8',
    'Cache-Control': 'no-store',
    ...headers,
  });
  res.end(body);
}

function sendText(res, statusCode, text, contentType = 'text/plain; charset=utf-8') {
  res.writeHead(statusCode, { 'Content-Type': contentType, 'Cache-Control': 'no-store' });
  res.end(text);
}

function readBody(req, limitBytes = 1 << 20) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let size = 0;
    let settled = false;
    req.on('data', (chunk) => {
      size += chunk.length;
      if (size > limitBytes) {
        if (!settled) { settled = true; reject(new Error('请求体过大')); }
        try { req.destroy(); } catch { /* noop */ }
        return;
      }
      chunks.push(chunk);
    });
    req.on('end', () => {
      if (settled) return;
      settled = true;
      resolve(Buffer.concat(chunks).toString('utf8'));
    });
    req.on('error', (err) => {
      if (!settled) { settled = true; reject(err); }
    });
  });
}

function resolveSessionId(req, url) {
  const headerSid = req.headers['x-session-id'];
  const querySid = url.searchParams.get('sid');
  const cookieHeader = req.headers.cookie || '';
  const match = /(?:^|;\s*)scanner_sid=([^;]+)/.exec(cookieHeader);
  const cookieSid = match ? decodeURIComponent(match[1]) : null;
  return headerSid || querySid || cookieSid || null;
}

function sessionCookie(sid) {
  return `scanner_sid=${encodeURIComponent(sid)}; Path=/; SameSite=Lax; Max-Age=31536000`;
}

/* ------------------------------------------------------------------ */
/* 请求处理器（不依赖 socket，测试可直接以 mock req/res 调用）          */
/* ------------------------------------------------------------------ */

const STATIC_ROUTES = new Map([
  ['/', { file: path.join(PUBLIC_DIR, 'index.html'), type: 'text/html; charset=utf-8' }],
  ['/index.html', { file: path.join(PUBLIC_DIR, 'index.html'), type: 'text/html; charset=utf-8' }],
  ['/app.js', { file: path.join(PUBLIC_DIR, 'app.js'), type: 'text/javascript; charset=utf-8' }],
  ['/styles.css', { file: path.join(PUBLIC_DIR, 'styles.css'), type: 'text/css; charset=utf-8' }],
  ['/core.mjs', { file: CORE_PATH, type: 'text/javascript; charset=utf-8' }],
  ['/src/core.mjs', { file: CORE_PATH, type: 'text/javascript; charset=utf-8' }],
  ['/favicon.ico', { empty: true }],
]);

export function createRequestHandler(options = {}) {
  const config = options.config ?? loadFixtureConfig();
  const store = options.store ?? new SessionStore();

  // 每个会话的事件串行化，保证同一 session 内事件按到达顺序应用
  const tails = new Map();
  function enqueue(sid, job) {
    const previous = tails.get(sid) ?? Promise.resolve();
    const result = previous.then(job, job);
    const tail = result.catch(() => {});
    tails.set(sid, tail);
    tail.then(() => {
      if (tails.get(sid) === tail) tails.delete(sid);
    });
    return result;
  }

  async function serveStatic(res, route) {
    if (route.empty) {
      res.writeHead(204);
      res.end();
      return;
    }
    try {
      const data = readFileSync(route.file);
      res.writeHead(200, { 'Content-Type': route.type, 'Cache-Control': 'no-cache' });
      res.end(data);
    } catch {
      sendText(res, 404, 'Not found');
    }
  }

  function publicState(sid, state) {
    return { sessionId: sid, state, view: getView(state) };
  }

  async function handleApi(req, res, url) {
    const pathname = url.pathname;
    const method = req.method;

    if (pathname === '/api/config' && method === 'GET') {
      sendJson(res, 200, { config });
      return;
    }

    if (pathname === '/api/sessions' && method === 'POST') {
      const sid = store.create(config);
      sendJson(res, 201, publicState(sid, store.get(sid)), { 'Set-Cookie': sessionCookie(sid) });
      return;
    }

    if (pathname === '/api/session/reset' && method === 'POST') {
      let sid = resolveSessionId(req, url);
      if (!sid || !store.get(sid)) sid = store.create(config);
      const state = store.reset(sid, config);
      sendJson(res, 200, publicState(sid, state), { 'Set-Cookie': sessionCookie(sid) });
      return;
    }

    if (pathname === '/api/state' && method === 'GET') {
      let sid = resolveSessionId(req, url);
      let state = sid ? store.get(sid) : null;
      const created = !state;
      if (!state) {
        sid = store.create(config);
        state = store.get(sid);
      }
      sendJson(res, 200, publicState(sid, state), created ? { 'Set-Cookie': sessionCookie(sid) } : {});
      return;
    }

    if (pathname === '/api/events' && method === 'POST') {
      let body;
      try {
        body = JSON.parse(await readBody(req));
      } catch {
        sendJson(res, 400, { ok: false, error: { code: 'INVALID_JSON', message: '请求体不是合法 JSON' } });
        return;
      }
      const event = body?.event ?? (body?.type ? body : null);
      if (!event) {
        sendJson(res, 400, { ok: false, error: { code: 'INVALID_EVENT', message: '需要 { "event": { ... } } 或直接的事件对象' } });
        return;
      }

      let sid = resolveSessionId(req, url);
      let state = sid ? store.get(sid) : null;
      const created = !state;
      if (!state) {
        sid = store.create(config);
        state = store.get(sid);
      }

      // 串行化同会话事件；dispatch 是纯函数，锁内只做 分发->落库
      const outcome = await enqueue(sid, () => {
        const result = dispatch(store.get(sid) ?? state, event);
        if (result.error) return { error: result.error, result };
        store.put(sid, result.state);
        return { result };
      });

      if (outcome.error) {
        const status = outcome.error.code === 'STALE_EVENT' ? 409 : 400;
        sendJson(res, status, { ok: false, error: outcome.error }, created ? { 'Set-Cookie': sessionCookie(sid) } : {});
        return;
      }

      const { result } = outcome;
      sendJson(res, 200, {
        ok: true,
        ...publicState(sid, result.state),
        committed: result.committed,
        announcements: result.announcements,
      }, created ? { 'Set-Cookie': sessionCookie(sid) } : {});
      return;
    }

    sendJson(res, 404, { ok: false, error: { code: 'NOT_FOUND', message: `未知 API 路由: ${method} ${pathname}` } });
  }

  return async function handler(req, res) {
    let url;
    try {
      url = new URL(req.url || '/', 'http://localhost');
    } catch {
      sendText(res, 400, 'Bad request URL');
      return;
    }
    try {
      if (url.pathname.startsWith('/api/')) {
        await handleApi(req, res, url);
        return;
      }
      const route = STATIC_ROUTES.get(url.pathname);
      if (route && req.method === 'GET') {
        await serveStatic(res, route);
        return;
      }
      if (url.pathname === '/' || url.pathname === '/index.html') {
        await serveStatic(res, STATIC_ROUTES['/']);
        return;
      }
      sendText(res, 404, 'Not found');
    } catch (err) {
      if (!res.headersSent) {
        sendJson(res, 500, { ok: false, error: { code: 'INTERNAL', message: err?.message ?? String(err) } });
      } else {
        try { res.end(); } catch { /* noop */ }
      }
    }
  };
}

/** 创建 HTTP 服务（不自动监听），测试可直接用 app.handler 或 app.server。 */
export function createApp(options = {}) {
  const config = options.config ?? loadFixtureConfig();
  const store = options.store ?? new SessionStore(options.storeFile);
  const handler = createRequestHandler({ config, store });
  const server = http.createServer(handler);
  return { server, handler, store, config };
}

/* ------------------------------------------------------------------ */
/* 直接运行时监听                                                      */
/* ------------------------------------------------------------------ */

const invokedDirectly = process.argv[1] && path.resolve(process.argv[1]) === __filename;
if (invokedDirectly) {
  const app = createApp();
  app.server.on('error', (err) => {
    console.error(`[scanner] 服务启动失败: ${err.code} ${err.message}`);
    if (err.code === 'EADDRINUSE') {
      console.error(`[scanner] 端口 ${DEFAULT_PORT} 被占用，可改用 PORT=其他端口 node server.mjs`);
    }
    process.exit(1);
  });
  app.server.listen(DEFAULT_PORT, '127.0.0.1', () => {
    console.log('');
    console.log('  双开关分组扫描输入原型已启动');
    console.log(`  页面:   http://127.0.0.1:${DEFAULT_PORT}/`);
    console.log(`  配置:   ${FIXTURE_PATH}`);
    console.log(`  会话存储: ${app.store.file ?? '(仅内存)'}`);
    console.log('  操作: 屏幕两个大开关（鼠标）或 Space/Enter/→（选择）、←/Esc（返回）、U（撤销）');
    console.log('');
  });
}
