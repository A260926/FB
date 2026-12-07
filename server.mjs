#!/usr/bin/env node
/**
 * server.mjs — 合成交通票价解释应用的 HTTP 服务
 *
 * 仅使用 Node 内置模块；静态页面在 public/，票价规则与解释在 src/core.mjs。
 * 不接真实支付/售票/路线系统，不调用时区或外部票价服务。
 *
 * 数据模型（JSON 文件持久化，默认 data/store.json）：
 *   Record { id, title, config(票制快照), versions: Version[] }
 *   Version { version, createdAt, note, rides(全量乘次), analysis(priceDay 解释) }
 * 原记录为 v1；每次更正追加新版本，旧版本及其解释冻结不变。
 */
import http from 'node:http';
import fs from 'node:fs';
import fsp from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import { fileURLToPath } from 'node:url';
import { priceDay, evaluatePlan, diffVersions, sortRides } from './src/core.mjs';

const ROOT_DIR = path.dirname(fileURLToPath(import.meta.url));
const PUBLIC_DIR = path.join(ROOT_DIR, 'public');
const FIXTURE_FILE = path.join(ROOT_DIR, 'fixtures', 'fare.json');
const DEFAULT_STORE_FILE = path.join(ROOT_DIR, 'data', 'store.json');
const MAX_BODY_BYTES = 1024 * 1024;

const FIXTURE = JSON.parse(fs.readFileSync(FIXTURE_FILE, 'utf8'));

class HttpError extends Error {
  constructor(status, code, message) {
    super(message);
    this.status = status;
    this.code = code;
  }
}
const httpError = (status, code, message) => new HttpError(status, code, message);

const nowIso = () => new Date().toISOString();
const newRecordId = () => `rec_${crypto.randomBytes(6).toString('hex')}`;
const newRideId = (i) => `ride-${i + 1}-${crypto.randomBytes(3).toString('hex')}`;

/** 归一化用户提交的乘次：补稳定 id、去重、校验整数 minute 与非空 system。 */
export function normalizeRides(rawRides) {
  if (!Array.isArray(rawRides)) throw httpError(400, 'INVALID_RIDES', 'rides 必须是数组');
  const seen = new Set();
  const out = [];
  rawRides.forEach((r, i) => {
    if (!r || typeof r !== 'object') throw httpError(400, `INVALID_RIDE_${i}`, `第 ${i + 1} 个乘次必须是对象`);
    const minute = Number(r.minute);
    if (!Number.isInteger(minute)) throw httpError(400, `INVALID_RIDE_MINUTE_${i}`, `第 ${i + 1} 个乘次的 minute 必须是整数分钟`);
    const system = String(r.system === undefined || r.system === null ? '' : r.system).trim();
    if (!system) throw httpError(400, `INVALID_RIDE_SYSTEM_${i}`, `第 ${i + 1} 个乘次的 system 不能为空`);
    let id = typeof r.id === 'string' && r.id.trim() !== '' ? r.id.trim() : newRideId(i);
    if (seen.has(id)) id = `${id}-${crypto.randomBytes(2).toString('hex')}`;
    seen.add(id);
    out.push({ id, minute, system });
  });
  return out;
}

/** 票制配置：缺省字段回落到 fixtures/fare.json；配置随记录快照保存。 */
export function normalizeConfig(raw) {
  if (!raw || typeof raw !== 'object') {
    return {
      serviceDayStartMinute: FIXTURE.serviceDayStartMinute,
      dailyCap: FIXTURE.dailyCap,
      products: FIXTURE.products.map((p) => ({ ...p, systems: [...p.systems] })),
    };
  }
  return {
    serviceDayStartMinute: raw.serviceDayStartMinute ?? FIXTURE.serviceDayStartMinute,
    dailyCap: raw.dailyCap ?? FIXTURE.dailyCap,
    products: Array.isArray(raw.products) && raw.products.length > 0 ? raw.products : FIXTURE.products.map((p) => ({ ...p, systems: [...p.systems] })),
  };
}

function buildVersion(version, rides, config, note) {
  const analysis = priceDay({
    serviceDayStartMinute: config.serviceDayStartMinute,
    dailyCap: config.dailyCap,
    products: config.products,
    rides,
  });
  return { version, createdAt: nowIso(), note: note || '', rides: sortRides(rides), analysis };
}

function summarize(record) {
  const latest = record.versions[record.versions.length - 1];
  return {
    id: record.id,
    title: record.title,
    createdAt: record.createdAt,
    updatedAt: record.updatedAt,
    currentVersion: latest.version,
    versionCount: record.versions.length,
    serviceDays: (latest.analysis.days || []).map((d) => d.serviceDay),
    total: latest.analysis.total,
    errors: latest.analysis.errors.length,
  };
}

/** 基于 JSON 文件的记录仓库；写操作原子落盘。 */
export function createStore(storePath) {
  let data = { records: [] };
  if (fs.existsSync(storePath)) {
    try {
      const parsed = JSON.parse(fs.readFileSync(storePath, 'utf8'));
      if (parsed && Array.isArray(parsed.records)) data = parsed;
    } catch (err) {
      console.error(`[store] 无法解析 ${storePath}，从空仓库开始：`, err.message);
    }
  }

  let writeChain = Promise.resolve();
  function persist() {
    writeChain = writeChain
      .then(async () => {
        await fsp.mkdir(path.dirname(storePath), { recursive: true });
        const tmp = `${storePath}.tmp-${process.pid}-${crypto.randomBytes(3).toString('hex')}`;
        await fsp.writeFile(tmp, JSON.stringify(data, null, 2), 'utf8');
        await fsp.rename(tmp, storePath);
      })
      .catch((err) => {
        console.error('[store] 持久化失败：', err);
      });
    return writeChain;
  }

  return {
    storePath,
    list() {
      return data.records.map(summarize);
    },
    get(id) {
      return data.records.find((r) => r.id === id) || null;
    },
    /** 仅用于首次启动写入内置样例；替换内存记录并落盘。 */
    seed(records) {
      data.records = records;
      return persist();
    },
    async addRecord({ title, config, rides, note } = {}) {
      const cfg = normalizeConfig(config);
      const rs = normalizeRides(rides ?? FIXTURE.rides);
      const record = {
        id: newRecordId(),
        title: typeof title === 'string' && title.trim() ? title.trim() : '乘车核对记录',
        createdAt: nowIso(),
        updatedAt: nowIso(),
        config: cfg,
        versions: [buildVersion(1, rs, cfg, note || '原始记录')],
      };
      data.records.push(record);
      await persist();
      return record;
    },
    async correct(id, { rides, note } = {}) {
      const record = this.get(id);
      if (!record) throw httpError(404, 'RECORD_NOT_FOUND', `记录 ${id} 不存在`);
      const rs = normalizeRides(rides);
      const versionNumber = record.versions.length + 1;
      const version = buildVersion(versionNumber, rs, record.config, note || `更正版本 v${versionNumber}`);
      record.versions.push(version);
      record.updatedAt = nowIso();
      await persist();
      return record;
    },
    /** 等待所有已排队的落盘链结束（测试/优雅关闭用）。 */
    async idle() {
      await writeChain;
    },
    persist,
  };
}

/** 首次启动时写入两个合成样例记录（fixture 原样 + 跨 04:00 陷阱）。 */
function seedRecords(store) {
  const cfg = normalizeConfig();
  const fixtureRecord = {
    id: 'seed-fare-001',
    title: '样例核对：fixtures/fare.json 的四次乘车',
    createdAt: nowIso(),
    updatedAt: nowIso(),
    config: cfg,
    versions: [buildVersion(1, FIXTURE.rides, cfg, '原始记录（fixture 自带 4 乘次）')],
  };
  const boundaryRides = [
    { id: 'x1', minute: 230, system: 'bus' }, // 03:50，服务日 -1
    { id: 'x2', minute: 250, system: 'bus' }, // 04:10，服务日 0
    { id: 'x3', minute: 270, system: 'bus' }, // 04:30，服务日 0
    { id: 'x4', minute: 330, system: 'express' }, // 05:30，服务日 0
  ];
  const boundaryRecord = {
    id: 'seed-dayboundary-002',
    title: '跨 04:00 服务日的“便宜换乘”陷阱（合成）',
    createdAt: nowIso(),
    updatedAt: nowIso(),
    config: cfg,
    versions: [buildVersion(1, boundaryRides, cfg, '原始记录：03:50 与 04:10 看似可换乘')],
  };
  // 直接放入仓库数据：通过内部 list/get 无法写入，这里借助 store 的种子入口。
  store.seed([fixtureRecord, boundaryRecord]);
}

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.ico': 'image/x-icon',
};

function sendJson(res, status, obj) {
  const buf = Buffer.from(JSON.stringify(obj), 'utf8');
  res.writeHead(status, { 'content-type': 'application/json; charset=utf-8', 'content-length': buf.length });
  res.end(buf);
}

function readJsonBody(req) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let size = 0;
    let aborted = false;
    req.on('data', (chunk) => {
      size += chunk.length;
      if (size > MAX_BODY_BYTES) {
        aborted = true;
        reject(httpError(413, 'BODY_TOO_LARGE', '请求体超过 1MB 限制'));
        req.destroy();
        return;
      }
      chunks.push(chunk);
    });
    req.on('end', () => {
      if (aborted) return;
      const text = Buffer.concat(chunks).toString('utf8');
      if (text.trim() === '') return resolve({});
      try {
        resolve(JSON.parse(text));
      } catch {
        reject(httpError(400, 'BAD_JSON', '请求体不是合法 JSON'));
      }
    });
    req.on('error', reject);
  });
}

async function serveStatic(res, pathname) {
  let rel = decodeURIComponent(pathname);
  if (rel === '/' || rel === '') rel = '/index.html';
  const filePath = path.normalize(path.join(PUBLIC_DIR, rel));
  if (!filePath.startsWith(PUBLIC_DIR + path.sep) && filePath !== PUBLIC_DIR) {
    sendJson(res, 403, { error: { code: 'FORBIDDEN', message: '静态路径越界' } });
    return;
  }
  try {
    const buf = await fsp.readFile(filePath);
    const ext = path.extname(filePath).toLowerCase();
    res.writeHead(200, { 'content-type': MIME[ext] || 'application/octet-stream', 'cache-control': 'no-cache' });
    res.end(buf);
  } catch {
    sendJson(res, 404, { error: { code: 'STATIC_NOT_FOUND', message: `静态资源不存在：${rel}` } });
  }
}

async function handleApi(req, res, pathname, searchParams, store) {
  const method = req.method;
  const ok = (obj, status = 200) => sendJson(res, status, obj);

  if (pathname === '/api/health' && method === 'GET') {
    return ok({ ok: true, service: 'fare-explainer', time: nowIso() });
  }

  if (pathname === '/api/fare' && method === 'GET') {
    return ok(FIXTURE);
  }

  if (pathname === '/api/records' && method === 'GET') {
    return ok({ records: store.list() });
  }

  if (pathname === '/api/records' && method === 'POST') {
    const body = await readJsonBody(req);
    const record = await store.addRecord(body);
    return ok({ ok: true, record }, 201);
  }

  let match = pathname.match(/^\/api\/records\/([^/]+)$/);
  if (match && method === 'GET') {
    const record = store.get(decodeURIComponent(match[1]));
    if (!record) throw httpError(404, 'RECORD_NOT_FOUND', `记录 ${match[1]} 不存在`);
    return ok({ record });
  }

  match = pathname.match(/^\/api\/records\/([^/]+)\/correct$/);
  if (match && method === 'POST') {
    const body = await readJsonBody(req);
    const record = await store.correct(decodeURIComponent(match[1]), body);
    return ok({ ok: true, record, version: record.versions[record.versions.length - 1] });
  }

  match = pathname.match(/^\/api\/records\/([^/]+)\/versions\/(\d+)$/);
  if (match && method === 'GET') {
    const record = store.get(decodeURIComponent(match[1]));
    if (!record) throw httpError(404, 'RECORD_NOT_FOUND', `记录 ${match[1]} 不存在`);
    const versionNumber = Number(match[2]);
    const version = record.versions.find((v) => v.version === versionNumber);
    if (!version) throw httpError(404, 'VERSION_NOT_FOUND', `版本 v${versionNumber} 不存在`);
    return ok({ recordId: record.id, version });
  }

  match = pathname.match(/^\/api\/records\/([^/]+)\/compare$/);
  if (match && method === 'GET') {
    const record = store.get(decodeURIComponent(match[1]));
    if (!record) throw httpError(404, 'RECORD_NOT_FOUND', `记录 ${match[1]} 不存在`);
    const latest = record.versions.length;
    const aNumber = Number(searchParams.get('a') || 1);
    const bNumber = Number(searchParams.get('b') || latest);
    const oldVersion = record.versions.find((v) => v.version === aNumber);
    const newVersion = record.versions.find((v) => v.version === bNumber);
    if (!oldVersion || !newVersion) throw httpError(400, 'BAD_VERSION', `对比版本不存在（a=${aNumber}, b=${bNumber}，共 ${latest} 版）`);
    return ok({ compare: diffVersions(oldVersion, newVersion) });
  }

  if (pathname === '/api/price' && method === 'POST') {
    const input = await readJsonBody(req);
    return ok(priceDay(input));
  }

  if (pathname === '/api/preview' && method === 'POST') {
    const body = await readJsonBody(req);
    const config = body.config ? normalizeConfig(body.config) : normalizeConfig(body);
    const rides = normalizeRides(body.rides ?? []);
    return ok(priceDay({
      serviceDayStartMinute: config.serviceDayStartMinute,
      dailyCap: config.dailyCap,
      products: config.products,
      rides,
    }));
  }

  if (pathname === '/api/evaluate' && method === 'POST') {
    const body = await readJsonBody(req);
    const { plan, partial } = body;
    const config = body.config ? normalizeConfig(body.config) : normalizeConfig(body);
    const rides = normalizeRides(body.rides ?? []);
    const result = evaluatePlan({
      serviceDayStartMinute: config.serviceDayStartMinute,
      dailyCap: config.dailyCap,
      products: config.products,
      rides,
    }, plan, { partial: partial === true });
    return ok(result);
  }

  throw httpError(404, 'API_NOT_FOUND', `未知接口：${method} ${pathname}`);
}

/** 创建 HTTP 服务（不自动监听；测试可 listen(0) 或直接取 request listener）。 */
export function createServer(options = {}) {
  const storePath = options.storePath || process.env.FARE_STORE || DEFAULT_STORE_FILE;
  const seed = options.seed !== false;
  const store = createStore(storePath);

  if (seed && !fs.existsSync(storePath)) {
    seedRecords(store);
    store.persist();
  }

  const server = http.createServer(async (req, res) => {
    try {
      const url = new URL(req.url || '/', 'http://127.0.0.1');
      const { pathname, searchParams } = url;
      if (pathname.startsWith('/api/')) {
        await handleApi(req, res, pathname, searchParams, store);
        return;
      }
      if (req.method === 'GET' || req.method === 'HEAD') {
        await serveStatic(res, pathname);
        return;
      }
      sendJson(res, 405, { error: { code: 'METHOD_NOT_ALLOWED', message: `不支持 ${req.method} ${pathname}` } });
    } catch (err) {
      if (err instanceof HttpError) {
        if (!res.headersSent) sendJson(res, err.status, { error: { code: err.code, message: err.message } });
        else res.end();
      } else {
        console.error('[server] 未处理错误：', err);
        if (!res.headersSent) sendJson(res, 500, { error: { code: 'INTERNAL_ERROR', message: String(err && err.message ? err.message : err) } });
        else res.end();
      }
    }
  });

  server.store = store;
  return server;
}

const invokedDirectly = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (invokedDirectly) {
  const port = Number(process.env.PORT || 8787);
  const host = process.env.HOST || '127.0.0.1';
  const server = createServer();
  server.on('error', (err) => {
    console.error('[server] 监听失败：', err);
    process.exit(1);
  });
  server.listen(port, host, () => {
    console.log(`fare-explainer listening on http://${host}:${port}  (store: ${process.env.FARE_STORE || DEFAULT_STORE_FILE})`);
  });
}

export { FIXTURE, PUBLIC_DIR, DEFAULT_STORE_FILE };
