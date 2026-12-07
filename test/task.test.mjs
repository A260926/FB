/**
 * test/task.test.mjs — 合成交通票价解释应用的端到端测试
 *
 * 通过真实 HTTP 覆盖：窗口严格截止、04:00 前后、跨服务日禁用、
 * 不合资格票费用、局部贪心反例、稳定平局、记录更正与历史回看、持久化。
 *
 * 传输：优先在 127.0.0.1 上 listen(0) 走真实 TCP + fetch；
 * 若运行环境禁止本地 bind（EPERM/EACCES），退化为直接驱动同一个
 * http.Server request listener（mock req/res），路由/body/持久化逻辑完全一致。
 */
import { test, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, rmSync, readFileSync } from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { EventEmitter } from 'node:events';
import { createServer } from '../server.mjs';

const fareFixture = JSON.parse(readFileSync(new URL('../fixtures/fare.json', import.meta.url), 'utf8'));

const tmpRoot = mkdtempSync(path.join(os.tmpdir(), 'fare-task-test-'));
const sharedStore = path.join(tmpRoot, 'store.json');

/* ---------------- 传输层 ---------------- */

function inprocCall(handler, method, urlPath, body) {
  return new Promise((resolve, reject) => {
    const req = new EventEmitter();
    req.method = method;
    req.url = urlPath;
    req.httpVersion = '1.1';
    req.headers = { host: 'inproc', ...(body !== undefined ? { 'content-type': 'application/json' } : {}) };

    const chunks = [];
    const res = new EventEmitter();
    res.statusCode = 200;
    res.headers = {};
    res.setHeader = (k, v) => { res.headers[String(k).toLowerCase()] = String(v); };
    res.getHeader = (k) => res.headers[String(k).toLowerCase()];
    res.writeHead = (code, headers) => {
      res.statusCode = code;
      if (headers) for (const [k, v] of Object.entries(headers)) res.headers[String(k).toLowerCase()] = String(v);
    };
    res.write = (chunk) => { if (chunk) chunks.push(Buffer.isBuffer(chunk) ? chunk : Buffer.from(chunk)); return true; };
    res.end = (chunk) => {
      if (chunk) chunks.push(Buffer.isBuffer(chunk) ? chunk : Buffer.from(chunk));
      const text = Buffer.concat(chunks).toString('utf8');
      let json = null;
      try { json = JSON.parse(text); } catch { json = null; }
      resolve({ status: res.statusCode, json, text, headers: res.headers });
    };
    res.destroy = () => {};

    let handlerPromise;
    try {
      handlerPromise = handler(req, res);
    } catch (err) {
      reject(err);
      return;
    }
    if (handlerPromise && typeof handlerPromise.catch === 'function') handlerPromise.catch(reject);

    if (body !== undefined) {
      req.emit('data', Buffer.from(JSON.stringify(body), 'utf8'));
      req.emit('end');
    } else {
      req.emit('end');
    }
  });
}

async function startHarness(storePath, { seed = false } = {}) {
  const server = createServer({ storePath, seed });
  const transport = await new Promise((resolve) => {
    let settled = false;
    const finish = (t) => { if (!settled) { settled = true; resolve(t); } };
    server.once('error', (err) => {
      // 沙箱禁止 bind 时落到进程内 handler 传输
      finish({ kind: 'inproc', reason: err && err.code });
    });
    try {
      server.listen(0, '127.0.0.1', () => finish({ kind: 'tcp', base: `http://127.0.0.1:${server.address().port}` }));
    } catch {
      finish({ kind: 'inproc' });
    }
  });
  const handler = server.listeners('request')[0];

  async function call(method, urlPath, body) {
    if (transport.kind === 'tcp') {
      const res = await fetch(transport.base + urlPath, {
        method,
        headers: body !== undefined ? { 'content-type': 'application/json' } : undefined,
        body: body !== undefined ? JSON.stringify(body) : undefined,
      });
      const text = await res.text();
      let json = null;
      try { json = JSON.parse(text); } catch { json = null; }
      return { status: res.status, json, text };
    }
    return inprocCall(handler, method, urlPath, body);
  }

  return {
    server,
    transport,
    call,
    async close() {
      // 先等所有落盘链结束，避免清理临时目录时仍有写入
      if (server.store && typeof server.store.idle === 'function') await server.store.idle();
      if (transport.kind === 'tcp') await new Promise((r) => server.close(r));
    },
  };
}

/* ---------------- 测试夹具构造 ---------------- */

const busProducts = [
  { id: 'single', systems: ['bus'], price: 220, maxRides: 1, windowMinutes: 0, capEligible: true },
  { id: 'transfer', systems: ['bus'], price: 300, maxRides: 2, windowMinutes: 60, capEligible: true },
  { id: 'express', systems: ['express'], price: 450, maxRides: 1, windowMinutes: 0, capEligible: false },
];
const dayConfig = (over = {}) => ({ serviceDayStartMinute: 240, dailyCap: 500, products: busProducts, ...over });
const R = (pairs) => pairs.map(([id, minute, system = 'bus']) => ({ id, minute, system }));

let env;
before(async () => {
  env = await startHarness(sharedStore, { seed: false });
  console.log(`[harness] HTTP transport: ${env.transport.kind}${env.transport.base ? ' ' + env.transport.base : ''}${env.transport.reason ? ' (' + env.transport.reason + ')' : ''}`);
});
after(async () => {
  await env.close();
  try { rmSync(tmpRoot, { recursive: true, force: true }); } catch { /* 临时目录由系统回收 */ }
});

/* ---------------- 基础端点与静态页面 ---------------- */

test('GET /api/health 与静态页面/脚本通过 HTTP 可达', async () => {
  const health = await env.call('GET', '/api/health');
  assert.equal(health.status, 200);
  assert.equal(health.json.ok, true);

  const index = await env.call('GET', '/');
  assert.equal(index.status, 200);
  assert.match(index.text, /<!doctype html>/i);
  assert.match(index.text, /票价|乘次/);

  const appjs = await env.call('GET', '/app.js');
  assert.equal(appjs.status, 200);
  assert.match(appjs.text, /price|api\/records/);

  const css = await env.call('GET', '/styles.css');
  assert.equal(css.status, 200);
});

test('GET /api/fare 返回 fixtures/fare.json 票制', async () => {
  const res = await env.call('GET', '/api/fare');
  assert.equal(res.status, 200);
  assert.equal(res.json.dailyCap, 500);
  assert.equal(res.json.serviceDayStartMinute, 240);
  assert.equal(res.json.products.length, 3);
  assert.ok(res.json.products.some((p) => p.id === 'express' && p.capEligible === false));
});

/* ---------------- fixture 端到端计价（真实 HTTP） ---------------- */

test('fixture 四次乘车：最优 950 分、封顶减免 20、transfer 覆盖 r1,r2、express 实收 450', async () => {
  const res = await env.call('POST', '/api/price', fareFixture);
  assert.equal(res.status, 200);
  const r = res.json;
  assert.deepEqual(r.errors, []);
  assert.equal(r.total, 950);
  assert.equal(r.capApplied, 20);
  const transfer = r.tickets.find((t) => t.productId === 'transfer');
  assert.ok(transfer);
  assert.deepEqual(transfer.rideIds, ['r1', 'r2']);
  const express = r.tickets.find((t) => t.productId === 'express');
  assert.equal(express.charged, 450);
  assert.equal(express.price, 450);
  const cappedSingle = r.tickets.find((t) => t.rideIds.join(',') === 'r3');
  assert.equal(cappedSingle.charged, 200);
  assert.equal(cappedSingle.capDiscount, 20);
});

/* ---------------- 窗口严格截止 ---------------- */

test('换乘窗口：差 59 分钟合法，恰差 60（=截止点）判 WINDOW_EXPIRED', async () => {
  const cfg = {
    serviceDayStartMinute: 240,
    dailyCap: 100000,
    products: [
      { id: 'single', systems: ['bus'], price: 100, maxRides: 1, windowMinutes: 0, capEligible: true },
      { id: 'transfer', systems: ['bus'], price: 150, maxRides: 2, windowMinutes: 60, capEligible: true },
    ],
  };
  const near = await env.call('POST', '/api/price', { ...cfg, rides: R([['a', 480], ['b', 539]]) });
  assert.equal(near.status, 200);
  assert.ok(near.json.tickets.some((t) => t.productId === 'transfer' && t.rideIds.join() === 'a,b'), '差59应允许换乘');

  const exact = await env.call('POST', '/api/price', { ...cfg, rides: R([['a', 480], ['b', 540]]) });
  const bad = exact.json.tickets.find((t) => t.productId === 'transfer' && t.rideIds.join() === 'a,b');
  assert.equal(bad, undefined, '恰在截止点不得组成换乘票');
  const trap = exact.json.traps.find((t) => t.code === 'WINDOW_EXPIRED' && t.rideIds.join() === 'a,b');
  assert.ok(trap, '解释中应给出 WINDOW_EXPIRED 诊断');
  assert.match(trap.summary, /严格早于/);
});

/* ---------------- 04:00 分界与跨日禁用 ---------------- */

test('04:00 前后分属不同服务日；跨日换乘被 CROSS_SERVICE_DAY 拒绝', async () => {
  const cfg = {
    serviceDayStartMinute: 240,
    dailyCap: 100000,
    products: [
      { id: 'single', systems: ['bus'], price: 100, maxRides: 1, windowMinutes: 0, capEligible: true },
      { id: 'transfer', systems: ['bus'], price: 150, maxRides: 2, windowMinutes: 120, capEligible: true },
    ],
  };
  // 239 = 03:59（服务日 -1），240 = 04:00（服务日 0）
  const preview = await env.call('POST', '/api/preview', { ...cfg, rides: R([['before', 239], ['atboundary', 240]]) });
  assert.equal(preview.status, 200);
  assert.equal(preview.json.days.length, 2);
  assert.deepEqual(preview.json.days.map((d) => d.serviceDay), [-1, 0]);
  assert.equal(preview.json.total, 200); // 两个服务日各一张 single 100
  assert.ok(preview.json.tickets.every((t) => t.rideIds.length === 1), '没有票跨越 04:00');

  // 看似便宜的 transfer（窗口 120，间隔仅 1 分钟）试图跨日
  const evaluate = await env.call('POST', '/api/evaluate', {
    ...cfg,
    rides: R([['before', 239], ['atboundary', 240]]),
    partial: true,
    plan: [{ productId: 'transfer', rideIds: ['before', 'atboundary'] }],
  });
  assert.equal(evaluate.status, 200);
  assert.equal(evaluate.json.ok, false);
  assert.ok(evaluate.json.diagnostics.some((d) => d.code === 'CROSS_SERVICE_DAY'));
  assert.match(evaluate.json.diagnostics.find((d) => d.code === 'CROSS_SERVICE_DAY').message, /04:00|分界/);
});

/* ---------------- 不合资格票费用 ---------------- */

test('capEligible=false 的 express 原价实收且不占用封顶额度', async () => {
  const cfg = {
    serviceDayStartMinute: 240,
    dailyCap: 500,
    products: [
      { id: 'single', systems: ['bus'], price: 220, maxRides: 1, windowMinutes: 0, capEligible: true },
      { id: 'express', systems: ['express'], price: 450, maxRides: 1, windowMinutes: 0, capEligible: false },
    ],
  };
  const res = await env.call('POST', '/api/price', {
    ...cfg,
    rides: R([['b1', 480], ['b2', 500], ['b3', 520], ['e1', 600, 'express']]),
  });
  assert.equal(res.json.total, 950);
  assert.equal(res.json.capApplied, 160);
  const express = res.json.tickets.find((t) => t.productId === 'express');
  assert.equal(express.charged, 450);
  assert.equal(express.price, 450);
  assert.equal(express.capDiscount, 0);
  assert.equal(express.capEligible, false);
  const lastBus = res.json.tickets.find((t) => t.rideIds[0] === 'b3');
  assert.equal(lastBus.charged, 60); // 封顶剩余额度
  assert.equal(lastBus.capDiscount, 160);
});

/* ---------------- 局部贪心反例 ---------------- */

test('局部贪心反例：逐乘次选便宜单票 300，全局组合 250（解释含 GREEDY_NOT_OPTIMAL）', async () => {
  const cfg = {
    serviceDayStartMinute: 240,
    dailyCap: 100000,
    products: [
      { id: 'single', systems: ['bus'], price: 100, maxRides: 1, windowMinutes: 0, capEligible: true },
      { id: 'transfer', systems: ['bus'], price: 150, maxRides: 2, windowMinutes: 120, capEligible: true },
    ],
  };
  const res = await env.call('POST', '/api/price', { ...cfg, rides: R([['g1', 480], ['g2', 500], ['g3', 520]]) });
  assert.equal(res.json.total, 250);
  const day = res.json.days[0];
  assert.equal(day.greedy.total, 300);
  assert.deepEqual(day.greedy.productSeq, ['single', 'single', 'single']);
  assert.deepEqual(day.optimalMeta.productSeq, ['single', 'transfer']); // 同价同票数时字典序稳定
  assert.ok(res.json.diagnostics.some((d) => d.code === 'GREEDY_NOT_OPTIMAL'));
});

/* ---------------- 稳定平局 ---------------- */

test('平局规则一：总金额相同时票数更少的组合胜出', async () => {
  const cfg = {
    serviceDayStartMinute: 240,
    dailyCap: 100000,
    products: [
      { id: 'single', systems: ['bus'], price: 100, maxRides: 1, windowMinutes: 0, capEligible: true },
      { id: 'transfer', systems: ['bus'], price: 200, maxRides: 2, windowMinutes: 120, capEligible: true },
    ],
  };
  const res = await env.call('POST', '/api/price', { ...cfg, rides: R([['p1', 480], ['p2', 500]]) });
  assert.equal(res.json.total, 200);
  assert.equal(res.json.tickets.length, 1);
  assert.equal(res.json.tickets[0].productId, 'transfer');
});

test('平局规则二：金额与票数相同按 productId 序列字典序稳定选择（与声明顺序无关）', async () => {
  const cfg = {
    serviceDayStartMinute: 240,
    dailyCap: 100000,
    products: [
      { id: 'beta', systems: ['bus'], price: 100, maxRides: 1, windowMinutes: 0, capEligible: true },
      { id: 'alpha', systems: ['bus'], price: 100, maxRides: 1, windowMinutes: 0, capEligible: true },
    ],
  };
  const body = { ...cfg, rides: R([['tie1', 480]]) };
  const a = await env.call('POST', '/api/price', body);
  const b = await env.call('POST', '/api/price', body);
  assert.equal(a.json.tickets[0].productId, 'alpha');
  assert.deepEqual(a.json.tickets, b.json.tickets);
});

/* ---------------- 无法计价 ---------------- */

test('不存在合法覆盖时 total=null 且 errors 非空，绝不给出漏乘次成功总数', async () => {
  const cfg = {
    serviceDayStartMinute: 240,
    dailyCap: 500,
    products: [
      { id: 'single', systems: ['bus'], price: 220, maxRides: 1, windowMinutes: 0, capEligible: true },
    ],
  };
  const res = await env.call('POST', '/api/price', { ...cfg, rides: R([['ok', 480, 'bus'], ['bad', 490, 'taxi']]) });
  assert.equal(res.json.total, null);
  assert.ok(res.json.errors.length > 0);
  assert.equal(res.json.errors[0].code, 'NO_LEGAL_COVER');
});

/* ---------------- 记录：创建 / 更正 / 历史回看 / 对比 ---------------- */

test('记录更正后旧版本解释冻结，对比标出受影响乘次的覆盖与封顶归属', async () => {
  const create = await env.call('POST', '/api/records', {
    title: '更正级联测试',
    config: dayConfig(),
    rides: R([['r1', 480], ['r2', 510], ['r3', 600], ['r4', 650, 'express']]),
  });
  assert.equal(create.status, 201);
  const recordId = create.json.record.id;
  assert.equal(create.json.record.versions.length, 1);
  const v1 = create.json.record.versions[0];
  assert.equal(v1.analysis.total, 950);
  assert.deepEqual(v1.analysis.tickets.find((t) => t.productId === 'transfer').rideIds, ['r1', 'r2']);

  // 历史回看 v1（独立端点）
  const hist1 = await env.call('GET', `/api/records/${recordId}/versions/1`);
  assert.equal(hist1.status, 200);
  assert.deepEqual(hist1.json.version.analysis.tickets.map((t) => [t.productId, t.rideIds.join(',')]),
    v1.analysis.tickets.map((t) => [t.productId, t.rideIds.join(',')]));

  // 更正：r2 从 510 移到 570，使 transfer(r1,r2) 窗口过期，最优改为 transfer(r2,r3)
  const correct = await env.call('POST', `/api/records/${recordId}/correct`, {
    note: '把 r2 推迟 60 分钟',
    rides: R([['r1', 480], ['r2', 570], ['r3', 600], ['r4', 650, 'express']]),
  });
  assert.equal(correct.status, 200);
  const record = correct.json.record;
  assert.equal(record.versions.length, 2);
  const v2 = record.versions[1];
  const v2Transfer = v2.analysis.tickets.find((t) => t.productId === 'transfer');
  assert.deepEqual(v2Transfer.rideIds, ['r2', 'r3']);
  assert.equal(v2Transfer.charged, 280);
  assert.equal(v2Transfer.capDiscount, 20); // 封顶归属转移到新换乘票

  // 旧版本再次回看：仍是 r1,r2 / capApplied 20
  const oldAgain = await env.call('GET', `/api/records/${recordId}/versions/1`);
  assert.equal(oldAgain.json.version.analysis.capApplied, 20);
  assert.deepEqual(oldAgain.json.version.analysis.tickets.find((t) => t.productId === 'transfer').rideIds, ['r1', 'r2']);

  // 版本对比
  const cmp = await env.call('GET', `/api/records/${recordId}/compare?a=1&b=2`);
  assert.equal(cmp.status, 200);
  const c = cmp.json.compare;
  for (const id of ['r1', 'r2', 'r3']) {
    const row = c.rideChanges.find((x) => x.rideId === id);
    assert.ok(row.coverageChanged, `${id} 覆盖归属应变化`);
  }
  const r4 = c.rideChanges.find((x) => x.rideId === 'r4');
  assert.equal(r4.coverageChanged, false);
  assert.equal(r4.capChanged, false);
  assert.deepEqual(c.summary.affectedRideIds.sort(), ['r1', 'r2', 'r3']);

  // 列表反映当前版本
  const list = await env.call('GET', '/api/records');
  const summary = list.json.records.find((x) => x.id === recordId);
  assert.equal(summary.currentVersion, 2);
  assert.equal(summary.versionCount, 2);
});

test('编辑一个服务日不改变另一服务日已保存版本的解释', async () => {
  const cfg = {
    serviceDayStartMinute: 240,
    dailyCap: 500,
    products: [
      { id: 'single', systems: ['bus'], price: 220, maxRides: 1, windowMinutes: 0, capEligible: true },
      { id: 'transfer', systems: ['bus'], price: 300, maxRides: 2, windowMinutes: 60, capEligible: true },
    ],
  };
  const initial = R([['n1', 100], ['d1', 480], ['d2', 510]]); // n1 在服务日 -1；d1,d2 在服务日 0
  const create = await env.call('POST', '/api/records', { title: '跨服务日隔离测试', config: cfg, rides: initial });
  const id = create.json.record.id;
  const v1Day0 = create.json.record.versions[0].analysis.days.find((d) => d.serviceDay === 0);
  assert.equal(v1Day0.total, 300); // transfer d1,d2

  // 只更正服务日 -1 的乘次（n1 改时间并新增 n2，凑成合法换乘）
  const corrected = R([['n1', 120], ['n2', 130], ['d1', 480], ['d2', 510]]);
  const correct = await env.call('POST', `/api/records/${id}/correct`, { rides: corrected });
  assert.equal(correct.status, 200);

  const cmp = await env.call('GET', `/api/records/${id}/compare?a=1&b=2`);
  const day0Diff = cmp.json.compare.dayDiffs.find((d) => d.serviceDay === 0);
  assert.equal(day0Diff.totalDelta, 0);
  for (const rid of ['d1', 'd2']) {
    const row = cmp.json.compare.rideChanges.find((x) => x.rideId === rid);
    assert.equal(row.coverageChanged, false);
  }

  // v1 历史解释中原服务日 0 的票依然是 transfer d1,d2
  const hist = await env.call('GET', `/api/records/${id}/versions/1`);
  const histDay0 = hist.json.version.analysis.days.find((d) => d.serviceDay === 0);
  assert.deepEqual(histDay0.tickets.find((t) => t.productId === 'transfer').rideIds, ['d1', 'd2']);
  const histDayMinus1 = hist.json.version.analysis.days.find((d) => d.serviceDay === -1);
  assert.equal(histDayMinus1.total, 220); // 旧版 n1 单独 single
});

/* ---------------- 持久化与内置样例 ---------------- */

test('记录写入 JSON 文件：新服务实例从同一 storePath 读回原记录与版本', async () => {
  const storePath = path.join(tmpRoot, 'persist-store.json');
  const h1 = await startHarness(storePath, { seed: false });
  const created = await h1.call('POST', '/api/records', {
    title: '持久化记录',
    config: dayConfig(),
    rides: R([['p1', 480], ['p2', 510]]),
  });
  const id = created.json.record.id;
  await h1.close();

  const h2 = await startHarness(storePath, { seed: false });
  const list = await h2.call('GET', '/api/records');
  assert.ok(list.json.records.some((r) => r.id === id));
  const got = await h2.call('GET', `/api/records/${id}`);
  assert.equal(got.json.record.versions.length, 1);
  // p1=480,p2=510 间隔 30 < 60：transfer 300 覆盖两乘次，优于 220+220
  assert.equal(got.json.record.versions[0].analysis.total, 300);
  assert.deepEqual(got.json.record.versions[0].analysis.tickets[0].rideIds, ['p1', 'p2']);
  await h2.close();
});

test('首次启动内置两个样例记录，跨日样例自带 CROSS_SERVICE_DAY 陷阱解释', async () => {
  const storePath = path.join(tmpRoot, 'seed-store.json');
  const h = await startHarness(storePath, { seed: true });
  const list = await h.call('GET', '/api/records');
  const ids = list.json.records.map((r) => r.id);
  assert.ok(ids.includes('seed-fare-001'));
  assert.ok(ids.includes('seed-dayboundary-002'));

  const fx = await h.call('GET', '/api/records/seed-fare-001');
  assert.equal(fx.json.record.versions[0].analysis.total, 950);

  const cross = await h.call('GET', '/api/records/seed-dayboundary-002');
  const analysis = cross.json.record.versions[0].analysis;
  assert.deepEqual(analysis.days.map((d) => d.serviceDay), [-1, 0]);
  assert.ok(analysis.traps.some((t) => t.code === 'CROSS_SERVICE_DAY' && t.rideIds.join() === 'x1,x2'));
  await h.close();
});

test('未知记录/版本返回 404；空对象试算返回结构化校验错误而非崩溃', async () => {
  const missing = await env.call('GET', '/api/records/does-not-exist');
  assert.equal(missing.status, 404);
  const badVersion = await env.call('GET', '/api/records/nope/versions/9');
  assert.equal(badVersion.status, 404);
  const badCompare = await env.call('GET', '/api/records/nope/compare?a=1&b=2');
  assert.equal(badCompare.status, 404);

  const empty = await env.call('POST', '/api/price', {});
  assert.equal(empty.status, 200);
  assert.equal(empty.json.total, null);
  assert.ok(empty.json.errors.length > 0);

  const unknownApi = await env.call('GET', '/api/no-such-endpoint');
  assert.equal(unknownApi.status, 404);
});
