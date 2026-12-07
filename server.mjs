// 本地标签打印工作台 HTTP 服务：仅使用 Node 内置模块。
// 提供 JSON API、public/ 静态页面、共享核心 /core.mjs，以及服务端渲染的毫米尺寸打印页。
//
// 结构上把“请求处理函数”与“TCP 监听”分开：createRequestHandler(store) 可被测试直接驱动，
// createServer() 用 http.createServer 包裹它；直接运行本文件时才 listen。

import http from 'node:http';
import { readFile } from 'node:fs/promises';
import { existsSync } from 'node:fs';
import { extname, join, normalize } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { WorkbenchStore, DomainError, DEFAULT_DATA_FILE } from './src/store.mjs';
import { buildPrintHtml, buildCalibrationHtml } from './src/core.mjs';

const ROOT = fileURLToPath(new URL('.', import.meta.url));
const PUBLIC_DIR = join(ROOT, 'public');
const SRC_CORE = join(ROOT, 'src', 'core.mjs');

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml; charset=utf-8',
  '.ico': 'image/x-icon',
};

const MAX_BODY = 2 * 1024 * 1024;

function sendJson(res, status, payload) {
  const body = JSON.stringify(payload);
  res.writeHead(status, {
    'content-type': 'application/json; charset=utf-8',
    'content-length': Buffer.byteLength(body),
    'cache-control': 'no-store',
  });
  res.end(body);
}

function sendHtml(res, status, html) {
  res.writeHead(status, { 'content-type': 'text/html; charset=utf-8', 'content-length': Buffer.byteLength(html) });
  res.end(html);
}

export async function readJsonBody(req) {
  return new Promise((resolve, reject) => {
    let size = 0;
    const chunks = [];
    req.on('data', (chunk) => {
      size += chunk.length;
      if (size > MAX_BODY) {
        reject(new DomainError(413, 'BODY_TOO_LARGE', '请求体超过 2MB 限制'));
        req.destroy?.();
        return;
      }
      chunks.push(chunk);
    });
    req.on('end', () => {
      if (chunks.length === 0) return resolve({});
      try {
        resolve(JSON.parse(Buffer.concat(chunks).toString('utf8')));
      } catch {
        reject(new DomainError(400, 'BAD_JSON', '请求体不是合法 JSON'));
      }
    });
    req.on('error', reject);
  });
}

async function serveStatic(res, pathname) {
  let filePath;
  if (pathname === '/core.mjs') {
    filePath = SRC_CORE; // 浏览器与服务端共用同一套布局/变换代码
  } else {
    const rel = pathname === '/' ? 'index.html' : pathname.replace(/^\/+/, '');
    filePath = normalize(join(PUBLIC_DIR, rel));
    if (!filePath.startsWith(PUBLIC_DIR + '/') && filePath !== PUBLIC_DIR) {
      sendJson(res, 403, { ok: false, error: { code: 'FORBIDDEN', message: '非法路径' } });
      return true;
    }
  }
  if (!existsSync(filePath) || !filePath.startsWith(ROOT)) {
    return false;
  }
  const data = await readFile(filePath);
  res.writeHead(200, {
    'content-type': MIME[extname(filePath)] || 'application/octet-stream',
    'content-length': data.length,
    'cache-control': pathname === '/core.mjs' ? 'no-store' : 'no-cache',
  });
  res.end(data);
  return true;
}

function routeMatch(pattern, pathname) {
  const pp = pattern.split('/').filter(Boolean);
  const ap = pathname.split('/').filter(Boolean);
  if (pp.length !== ap.length) return null;
  const params = {};
  for (let i = 0; i < pp.length; i++) {
    if (pp[i].startsWith(':')) params[pp[i].slice(1)] = decodeURIComponent(ap[i]);
    else if (pp[i] !== ap[i]) return null;
  }
  return params;
}

// 纯请求处理：输入 Node 风格 req/res（测试可用内存假对象驱动）。
export function createRequestHandler(store) {
  return async function handleRequest(req, res) {
    try {
      const url = new URL(req.url || '/', `http://${req.headers?.host || '127.0.0.1'}`);
      const pathname = url.pathname;
      const method = (req.method || 'GET').toUpperCase();

      if (method === 'GET' && pathname === '/api/state') {
        sendJson(res, 200, { ok: true, state: store.snapshot() });
        return;
      }

      if (method === 'GET' && pathname === '/api/fixture') {
        const fx = await readFile(store.fixtureFile, 'utf8');
        res.writeHead(200, { 'content-type': 'application/json; charset=utf-8', 'cache-control': 'no-store' });
        res.end(fx);
        return;
      }

      // 服务端渲染的打印页 / 校准十字页（真实毫米 CSS + 变换矩阵）。
      let m;
      if (method === 'GET' && (m = routeMatch('/print/:batchId', pathname))) {
        const view = store.printDocData(m.batchId);
        const html = buildPrintHtml({
          sheet: view.sheet,
          items: view.items,
          matrix: view.matrix,
          title: `打印 ${view.batch.id}`,
        });
        sendHtml(res, 200, html);
        return;
      }

      if (method === 'GET' && pathname === '/calibration-print') {
        const sheetId = url.searchParams.get('sheetId') || Object.keys(store.state.sheets)[0];
        const sheet = store.requireSheet(sheetId);
        const cal = store.state.calibrations[sheet.templateId];
        const logical = cal?.logical || [[sheet.originX, sheet.originY], [sheet.width - sheet.originX, sheet.originY], [sheet.originX, sheet.height - sheet.originY]];
        sendHtml(res, 200, buildCalibrationHtml({ sheet, logicalPoints: logical }));
        return;
      }

      if (method === 'POST' && pathname === '/api/sheets') {
        const body = await readJsonBody(req);
        const sheet = store.addSheet({ templateId: body.templateId, note: body.note });
        sendJson(res, 201, { ok: true, sheet });
        return;
      }

      if (method === 'POST' && (m = routeMatch('/api/sheets/:sheetId/slots/:slotIndex/mark', pathname))) {
        const body = await readJsonBody(req);
        const sheet = store.setSlotUsed(m.sheetId, m.slotIndex, body.used !== false);
        sendJson(res, 200, { ok: true, sheet });
        return;
      }

      if (method === 'POST' && (m = routeMatch('/api/sheets/:sheetId/calibration', pathname))) {
        const body = await readJsonBody(req);
        const config = store.submitCalibrationForSheet(m.sheetId, { logical: body.logical, measured: body.measured });
        sendJson(res, 200, { ok: true, calibration: config, matrix: config.matrix });
        return;
      }

      if (method === 'POST' && pathname === '/api/batches') {
        const body = await readJsonBody(req);
        if (!body.sheetId) throw new DomainError(400, 'BAD_REQUEST', '缺少 sheetId');
        const result = store.createBatch(body.sheetId);
        sendJson(res, result.reused ? 200 : 201, { ok: true, ...result, view: store.batchView(result.batch) });
        return;
      }

      if (method === 'PUT' && (m = routeMatch('/api/batches/:batchId/layout', pathname))) {
        const body = await readJsonBody(req);
        const view = store.saveLayout(m.batchId, body.assignments);
        sendJson(res, 200, { ok: true, ...view });
        return;
      }

      if (method === 'POST' && (m = routeMatch('/api/batches/:batchId/confirm', pathname))) {
        const body = await readJsonBody(req).catch(() => ({}));
        const result = store.confirmBatch(m.batchId, body.clientConfirmId || req.headers?.['x-confirm-id'] || null);
        sendJson(res, 200, { ok: true, ...result });
        return;
      }

      if (method === 'POST' && pathname === '/api/reprints') {
        const body = await readJsonBody(req);
        const result = store.createReprint({
          originPrintInstanceId: body.originPrintInstanceId,
          sheetId: body.sheetId || null,
          slotIndex: body.slotIndex ?? null,
        });
        sendJson(res, 201, { ok: true, ...result });
        return;
      }

      if (method === 'GET' && (m = routeMatch('/api/labels/:labelId/history', pathname))) {
        sendJson(res, 200, { ok: true, history: store.labelHistory(m.labelId) });
        return;
      }

      // 静态资源
      if (method === 'GET') {
        const served = await serveStatic(res, pathname);
        if (served) return;
      }

      if (pathname.startsWith('/api/')) {
        sendJson(res, 404, { ok: false, error: { code: 'NOT_FOUND', message: `未知接口: ${method} ${pathname}` } });
        return;
      }
      sendHtml(res, 404, '<!doctype html><meta charset="utf-8"><title>404</title><h1>404</h1><p>页面不存在。</p>');
    } catch (err) {
      if (err instanceof DomainError) {
        sendJson(res, err.status, { ok: false, error: { code: err.code, message: err.message }, ...(Object.keys(err.extra).length ? err.extra : {}) });
        return;
      }
      const message = err?.message || String(err);
      sendJson(res, 500, { ok: false, error: { code: 'INTERNAL', message } });
    }
  };
}

export function createServer(options = {}) {
  const store = options.store || new WorkbenchStore({ dataFile: options.dataFile || process.env.WORKBENCH_DATA || DEFAULT_DATA_FILE });
  const handler = createRequestHandler(store);
  const server = http.createServer(handler);
  return { server, store, handler };
}

function main() {
  const argData = process.argv.find((a) => a.startsWith('--data-file='))?.slice('--data-file='.length);
  const dataFile = argData || process.env.WORKBENCH_DATA || DEFAULT_DATA_FILE;
  const port = Number(process.env.PORT || 8787);
  const host = process.env.HOST || '127.0.0.1';
  const { server } = createServer({ dataFile });
  server.on('error', (err) => {
    if (err.code === 'EPERM' || err.code === 'EACCES') {
      console.error(`无法绑定 ${host}:${port}（${err.code}）：当前沙箱/环境禁止本地端口监听。请在允许本地绑定的终端运行：PORT=8787 node server.mjs，或在沙箱设置中允许 sandbox.network.allowLocalBinding。`);
    } else {
      console.error(err);
    }
    process.exit(1);
  });
  server.listen(port, host, () => {
    const addr = server.address();
    const actualPort = typeof addr === 'object' && addr ? addr.port : port;
    console.log(`LABEL_WORKBENCH_LISTENING http://${host}:${actualPort} data=${dataFile}`);
  });
  const shutdown = () => server.close(() => process.exit(0));
  process.on('SIGINT', shutdown);
  process.on('SIGTERM', shutdown);
}

// 仅在直接运行时启动监听；被测试 import 时只导出 createServer / createRequestHandler。
if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  main();
}

export { ROOT };
