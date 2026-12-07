import { test, before, after, describe } from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { Readable } from 'node:stream';
import { readFileSync } from 'node:fs';
import { allocateFairly } from '../src/core.mjs';
import { createApp } from '../server.mjs';

const fixture = JSON.parse(readFileSync(new URL('../fixtures/fairness.json', import.meta.url), 'utf8'));
const ABS = 1e-9;
const close = (a, b) => Math.abs(a - b) <= ABS + 1e-9 * Math.max(Math.abs(a), Math.abs(b));
const closeGE = (a, b) => a >= b - (ABS + 1e-9 * Math.max(Math.abs(a), Math.abs(b)));

function standardInput(overrides = {}) {
  return JSON.parse(
    JSON.stringify({
      capacities: { cpu: 10, memory: 10 },
      tenants: [
        { id: 'A', demand: { cpu: 1, memory: 4 }, weight: 1, minUnits: 0, maxUnits: 10 },
        { id: 'B', demand: { cpu: 4, memory: 1 }, weight: 1, minUnits: 0, maxUnits: 10 },
      ],
      ...overrides,
    })
  );
}

// 校验返回结果满足全部硬约束。
function assertFeasible(input, result) {
  assert.equal(result.status, 'ok');
  const resources = Object.keys(input.capacities);
  for (const r of resources) {
    const used = result.used[r];
    let sum = 0;
    for (const t of input.tenants) {
      const x = result.allocations[t.id];
      assert.equal(typeof x, 'number');
      assert(closeGE(x, t.minUnits), `${t.id} 低于保底`);
      assert(closeGE(t.maxUnits, x), `${t.id} 超过上限`);
      sum += x * t.demand[r];
    }
    assert(close(used, sum), `used.${r} 与逐租户消耗不一致`);
    assert(closeGE(input.capacities[r], used), `资源 ${r} 超容量`);
  }
}

describe('allocateFairly 核心分配', () => {
  test('fixture 等权：需求 1:4 与 4:1 时两租户各 2 单位，两资源都饱和', () => {
    const r = allocateFairly(fixture);
    assert.equal(r.status, 'ok');
    assert(close(r.allocations.A, 2));
    assert(close(r.allocations.B, 2));
    assert(close(r.used.cpu, 10));
    assert(close(r.used.memory, 10));
    assert(close(r.dominantShares.A, r.dominantShares.B));
    assertFeasible(fixture, r);
  });

  test('权重变化：A 权重 2 时 A=20/9、B=10/9，且主导份额仍然相等', () => {
    const input = standardInput({
      tenants: fixture.tenants.map((t) => ({ ...t, weight: t.id === 'A' ? 2 : 1 })),
    });
    const r = allocateFairly(input);
    assert.equal(r.status, 'ok');
    assert(close(r.allocations.A, 20 / 9), `A=${r.allocations.A}`);
    assert(close(r.allocations.B, 10 / 9), `B=${r.allocations.B}`);
    assert(close(r.dominantShares.A, r.dominantShares.B));
    assertFeasible(input, r);
  });

  test('不同需求比例的三个租户：主导份额被拉平，而非各资源独立按比例切', () => {
    const input = standardInput({
      tenants: [
        { id: 'A', demand: { cpu: 1, memory: 4 }, weight: 1, minUnits: 0, maxUnits: 100 },
        { id: 'B', demand: { cpu: 4, memory: 1 }, weight: 1, minUnits: 0, maxUnits: 100 },
        { id: 'C', demand: { cpu: 2, memory: 2 }, weight: 1, minUnits: 0, maxUnits: 100 },
      ],
    });
    const r = allocateFairly(input);
    assert.equal(r.status, 'ok');
    assert(close(r.allocations.A, 10 / 9));
    assert(close(r.allocations.B, 10 / 9));
    assert(close(r.allocations.C, 20 / 9));
    const shares = Object.values(r.dominantShares);
    assert(close(shares[0], shares[1]) && close(shares[1], shares[2]));
    assertFeasible(input, r);
  });

  test('单资源下权重 2:1 直接决定单位数比例 2:1', () => {
    const input = {
      capacities: { cpu: 9 },
      tenants: [
        { id: 'A', demand: { cpu: 1 }, weight: 2, minUnits: 0, maxUnits: 100 },
        { id: 'B', demand: { cpu: 1 }, weight: 1, minUnits: 0, maxUnits: 100 },
      ],
    };
    const r = allocateFairly(input);
    assert(close(r.allocations.A, 6));
    assert(close(r.allocations.B, 3));
    assert(close(r.dominantShares.A, r.dominantShares.B));
    assertFeasible(input, r);
  });

  test('保底导致先后水位：高保底租户停在 8，另一租户拿剩余 2', () => {
    const input = {
      capacities: { cpu: 10 },
      tenants: [
        { id: 'A', demand: { cpu: 1 }, weight: 1, minUnits: 8, maxUnits: 100 },
        { id: 'B', demand: { cpu: 1 }, weight: 1, minUnits: 0, maxUnits: 100 },
      ],
    };
    const r = allocateFairly(input);
    assert(close(r.allocations.A, 8));
    assert(close(r.allocations.B, 2));
    assert(r.dominantShares.A > r.dominantShares.B);
    assertFeasible(input, r);
  });

  test('保底本身不可行返回 infeasible 且 allocations 为 null，不削减保底', () => {
    const input = {
      capacities: { cpu: 5 },
      tenants: [{ id: 'A', demand: { cpu: 3 }, weight: 1, minUnits: 2, maxUnits: 9 }],
    };
    const r = allocateFairly(input);
    assert.equal(r.status, 'infeasible');
    assert.equal(r.allocations, null);
    assert.equal(r.used, null);
    assert.equal(r.dominantShares, null);
    assert(r.errors.length > 0);
  });

  test('零需求资源：不用 gpu 的租户不会因 gpu 饱和被冻结，各自吃满独立资源', () => {
    const input = {
      capacities: { cpu: 10, gpu: 10 },
      tenants: [
        { id: 'A', demand: { cpu: 1, gpu: 0 }, weight: 1, minUnits: 0, maxUnits: 100 },
        { id: 'B', demand: { cpu: 0, gpu: 1 }, weight: 1, minUnits: 0, maxUnits: 100 },
      ],
    };
    const r = allocateFairly(input);
    assert(close(r.allocations.A, 10));
    assert(close(r.allocations.B, 10));
    assert(close(r.used.cpu, 10));
    assert(close(r.used.gpu, 10));
    const explA = r.explanations.find((e) => e.id === 'A');
    assert(!explA.saturatedResources.includes('gpu'), 'A 不应被自己不使用的 gpu 冻结');
    assert(explA.saturatedResources.includes('cpu'));
    assertFeasible(input, r);
  });

  test('租户上限先于资源瓶颈：A 被 maxUnits 截断，剩余容量留给 B', () => {
    const input = {
      capacities: { cpu: 20 },
      tenants: [
        { id: 'A', demand: { cpu: 1 }, weight: 1, minUnits: 0, maxUnits: 3 },
        { id: 'B', demand: { cpu: 1 }, weight: 1, minUnits: 0, maxUnits: 100 },
      ],
    };
    const r = allocateFairly(input);
    assert(close(r.allocations.A, 3));
    assert(close(r.allocations.B, 17));
    const explA = r.explanations.find((e) => e.id === 'A');
    assert.equal(explA.capped, true);
    assert(explA.message.includes('maxUnits'));
    assertFeasible(input, r);
  });

  test('多轮瓶颈：两次上限冻结后剩余租户继续增长，最终撞资源饱和', () => {
    const input = {
      capacities: { cpu: 10, memory: 10 },
      tenants: [
        { id: 'A', demand: { cpu: 1, memory: 0 }, weight: 1, minUnits: 0, maxUnits: 3 },
        { id: 'B', demand: { cpu: 0, memory: 1 }, weight: 1, minUnits: 0, maxUnits: 4 },
        { id: 'C', demand: { cpu: 1, memory: 1 }, weight: 1, minUnits: 0, maxUnits: 100 },
      ],
    };
    const r = allocateFairly(input);
    assert(close(r.allocations.A, 3), `A=${r.allocations.A}`);
    assert(close(r.allocations.B, 4), `B=${r.allocations.B}`);
    assert(close(r.allocations.C, 6), `C=${r.allocations.C}`);
    assert(close(r.used.cpu, 9));
    assert(close(r.used.memory, 10));
    assert.equal(r.explanations.find((e) => e.id === 'A').capped, true);
    assert.equal(r.explanations.find((e) => e.id === 'B').capped, true);
    assert.deepEqual(r.explanations.find((e) => e.id === 'C').saturatedResources, ['memory']);
    assertFeasible(input, r);
  });

  test('资源饱和后不使用该资源的租户继续增长（份额最终拉平）', () => {
    const input = {
      capacities: { cpu: 10, memory: 100 },
      tenants: [
        { id: 'A', demand: { cpu: 2, memory: 1 }, weight: 1, minUnits: 0, maxUnits: 1000 },
        { id: 'B', demand: { cpu: 0, memory: 1 }, weight: 1, minUnits: 0, maxUnits: 1000 },
      ],
    };
    const r = allocateFairly(input);
    assert(close(r.allocations.A, 100 / 21), `A=${r.allocations.A}`);
    assert(close(r.allocations.B, 2000 / 21), `B=${r.allocations.B}`);
    assert(close(r.dominantShares.A, r.dominantShares.B));
    assert(close(r.used.memory, 100));
    assert(r.used.cpu < 10); // cpu 未饱和，瓶颈在 memory
    assertFeasible(input, r);
  });

  test('解释必须指出真实瓶颈：最低份额租户要么触上限要么被在用的饱和资源挡住', () => {
    const r = allocateFairly(fixture);
    const minShare = Math.min(...Object.values(r.dominantShares));
    const poorest = r.explanations.find((e) => close(e.dominantShare, minShare));
    assert(poorest.capped || poorest.saturatedResources.length > 0);
    for (const e of r.explanations) {
      for (const res of e.saturatedResources) {
        assert(close(r.used[res], fixture.capacities[res]), `解释声称 ${res} 饱和但实际未饱和`);
      }
      if (e.capped) assert(close(e.units, fixture.tenants.find((t) => t.id === e.id).maxUnits));
      assert(['maxUnits', 'resource', 'maxUnits-and-resource'].includes(e.reason));
    }
  });

  test('非法输入统一 invalid 且 allocations 为 null', () => {
    const badCases = [
      null,
      'nope',
      { capacities: {}, tenants: [] },
      { capacities: { cpu: 0 }, tenants: [{ id: 'A', demand: { cpu: 1 }, weight: 1, minUnits: 0, maxUnits: 1 }] },
      { capacities: { cpu: -1 }, tenants: [{ id: 'A', demand: { cpu: 1 }, weight: 1, minUnits: 0, maxUnits: 1 }] },
      { capacities: { cpu: 10 }, tenants: [{ id: 'A', demand: { memory: 1 }, weight: 1, minUnits: 0, maxUnits: 1 }] },
      { capacities: { cpu: 10 }, tenants: [{ id: 'A', demand: { cpu: 0 }, weight: 1, minUnits: 0, maxUnits: 1 }] },
      { capacities: { cpu: 10 }, tenants: [{ id: 'A', demand: { cpu: 1 }, weight: 0, minUnits: 0, maxUnits: 1 }] },
      { capacities: { cpu: 10 }, tenants: [{ id: 'A', demand: { cpu: 1 }, weight: 1, minUnits: 2, maxUnits: 1 }] },
      { capacities: { cpu: 10 }, tenants: [{ id: 'A', demand: { cpu: 1 }, weight: 1, minUnits: 0, maxUnits: Infinity }] },
      { capacities: { cpu: 10 }, tenants: [{ id: 'A', demand: { cpu: NaN }, weight: 1, minUnits: 0, maxUnits: 1 }] },
      {
        capacities: { a: 1, b: 1, c: 1, d: 1, e: 1 },
        tenants: [{ id: 'A', demand: { a: 1, b: 0, c: 0, d: 0, e: 0 }, weight: 1, minUnits: 0, maxUnits: 1 }],
      },
      {
        capacities: { cpu: 10 },
        tenants: Array.from({ length: 9 }, (_, i) => ({
          id: `T${i}`, demand: { cpu: 1 }, weight: 1, minUnits: 0, maxUnits: 1,
        })),
      },
      {
        capacities: { cpu: 10 },
        tenants: [
          { id: 'X', demand: { cpu: 1 }, weight: 1, minUnits: 0, maxUnits: 1 },
          { id: 'X', demand: { cpu: 1 }, weight: 1, minUnits: 0, maxUnits: 1 },
        ],
      },
    ];
    for (const bad of badCases) {
      const r = allocateFairly(bad);
      assert.equal(r.status, 'invalid', `应判 invalid: ${JSON.stringify(bad)}`);
      assert.equal(r.allocations, null);
      assert(r.errors.length > 0);
    }
  });

  test('不修改传入对象', () => {
    const input = standardInput();
    const snapshot = JSON.stringify(input);
    allocateFairly(input);
    assert.equal(JSON.stringify(input), snapshot);
  });

  test('单租户受上限约束时剩余容量不被称为浪费型饱和', () => {
    const input = {
      capacities: { cpu: 100 },
      tenants: [{ id: 'A', demand: { cpu: 1 }, weight: 1, minUnits: 0, maxUnits: 5 }],
    };
    const r = allocateFairly(input);
    assert(close(r.allocations.A, 5));
    assert(close(r.used.cpu, 5));
    const e = r.explanations[0];
    assert.equal(e.capped, true);
    assert.equal(e.saturatedResources.length, 0);
  });
});

// ---------- HTTP 层：注入 mock req/res，不绑定真实端口 ----------

function mockReq(method, url, body) {
  const payload = body === undefined ? null : Buffer.from(typeof body === 'string' ? body : JSON.stringify(body));
  const req = payload === null ? new Readable({ read() {} }) : Readable.from([payload]);
  req.method = method;
  req.url = url;
  req.headers = { 'content-type': 'application/json' };
  return req;
}

function call(handler, method, url, body) {
  return new Promise((resolve, reject) => {
    const res = {
      statusCode: 200,
      headers: {},
      setHeader(k, v) { this.headers[k] = v; },
      end(chunk) {
        this.body = chunk ? String(chunk) : '';
        resolve(this);
      },
    };
    Promise.resolve(handler(mockReq(method, url, body), res)).catch(reject);
  });
}

async function jsonCall(handler, method, url, body) {
  const res = await call(handler, method, url, body);
  return { status: res.statusCode, body: res.body ? JSON.parse(res.body) : null, headers: res.headers };
}

describe('HTTP 服务与版本控制', () => {
  let stateFile;
  let app;

  before(() => {
    stateFile = path.join(os.tmpdir(), `fairness-state-${process.pid}-${Date.now()}-${Math.random().toString(36).slice(2)}.json`);
    app = createApp({ stateFile });
  });

  after(() => {
    try { fs.rmSync(stateFile, { force: true }); } catch { /* 忽略 */ }
  });

  test('静态页面与 fixture 可读取', async () => {
    const home = await call(app.handler, 'GET', '/');
    assert.equal(home.statusCode, 200);
    assert(home.body.includes('离线多资源配额公平性工作台'));
    const fx = await jsonCall(app.handler, 'GET', '/api/fixture');
    assert.equal(fx.status, 200);
    assert.equal(fx.body.tenants.length, 2);
    const missing = await jsonCall(app.handler, 'GET', '/api/nope');
    assert.equal(missing.status, 404);
  });

  test('预览成功返回 ok 结果且不落盘、不改版本', async () => {
    const before = await jsonCall(app.handler, 'GET', '/api/state');
    assert.equal(before.body.version, 0);
    const preview = await jsonCall(app.handler, 'POST', '/api/preview', { input: fixture });
    assert.equal(preview.status, 200);
    assert.equal(preview.body.result.status, 'ok');
    assert(close(preview.body.result.allocations.A, 2));
    const after = await jsonCall(app.handler, 'GET', '/api/state');
    assert.equal(after.body.version, 0);
    assert.equal(after.body.applied, null);
  });

  test('预览非法输入只回 invalid，不产生候选也不影响应用值', async () => {
    const bad = { capacities: { cpu: 0 }, tenants: [{ id: 'A', demand: { cpu: 1 }, weight: 1, minUnits: 0, maxUnits: 1 }] };
    const preview = await jsonCall(app.handler, 'POST', '/api/preview', { input: bad });
    assert.equal(preview.body.result.status, 'invalid');
    assert.equal(preview.body.result.allocations, null);
    const malformed = await call(app.handler, 'POST', '/api/preview', '{not-json');
    assert.equal(malformed.statusCode, 400);
  });

  test('保存方案：ok 输入落盘，非法输入 422 且不增加方案', async () => {
    const saved = await jsonCall(app.handler, 'POST', '/api/plans', { name: '基线方案', input: fixture });
    assert.equal(saved.status, 201);
    assert(saved.body.plan.id);
    const bad = { capacities: { cpu: 1 }, tenants: [{ id: 'A', demand: { cpu: 1 }, weight: 1, minUnits: 5, maxUnits: 9 }] };
    const rejected = await jsonCall(app.handler, 'POST', '/api/plans', { name: '坏方案', input: bad });
    assert.equal(rejected.status, 422);
    assert.equal(rejected.body.result.status, 'infeasible');
    const state = await jsonCall(app.handler, 'GET', '/api/state');
    assert.equal(state.body.plans.length, 1);
  });

  test('应用成功推进版本并持久化到文件', async () => {
    const r1 = await jsonCall(app.handler, 'POST', '/api/apply', { version: 0, input: fixture });
    assert.equal(r1.status, 200);
    assert.equal(r1.body.version, 1);
    assert(close(r1.body.result.allocations.A, 2));
    const onDisk = JSON.parse(fs.readFileSync(stateFile, 'utf8'));
    assert.equal(onDisk.version, 1);
    // 用同一 stateFile 新建 app 模拟进程重启，状态仍在。
    const restarted = createApp({ stateFile });
    const state = await jsonCall(restarted.handler, 'GET', '/api/state');
    assert.equal(state.body.version, 1);
    assert(close(state.body.applied.result.allocations.B, 2));
  });

  test('两个浏览器基于旧版本应用：后提交者收到 409 冲突，重算后可确认', async () => {
    // 浏览器 1 先应用 v1 -> v2。
    const weighted = JSON.parse(JSON.stringify(fixture));
    weighted.tenants = weighted.tenants.map((t) => ({ ...t, weight: t.id === 'A' ? 2 : 1 }));
    const first = await jsonCall(app.handler, 'POST', '/api/apply', { version: 1, input: weighted });
    assert.equal(first.status, 200);
    assert.equal(first.body.version, 2);

    // 浏览器 2 仍拿着 version=0（更旧的快照）提交。
    const stale = await jsonCall(app.handler, 'POST', '/api/apply', { version: 0, input: fixture });
    assert.equal(stale.status, 409);
    assert.equal(stale.body.error, 'version-conflict');
    assert.equal(stale.body.currentVersion, 2);
    assert(close(stale.body.current.result.allocations.A, 20 / 9));

    // 重新计算/刷新后基于当前版本再确认，成功升到 v3，旧应用值在冲突期间未被覆盖。
    const retry = await jsonCall(app.handler, 'POST', '/api/apply', { version: 2, input: fixture });
    assert.equal(retry.status, 200);
    assert.equal(retry.body.version, 3);
    assert(close(retry.body.result.allocations.A, 2));
  });

  test('应用失败（infeasible）不能覆盖旧应用值，版本保持不变', async () => {
    const before = await jsonCall(app.handler, 'GET', '/api/state');
    assert.equal(before.body.version, 3);
    const badInput = {
      capacities: { cpu: 10, memory: 10 },
      tenants: fixture.tenants.map((t) => ({ ...t, minUnits: 5 })),
    };
    const rejected = await jsonCall(app.handler, 'POST', '/api/apply', { version: 3, input: badInput });
    assert.equal(rejected.status, 422);
    assert.equal(rejected.body.result.status, 'infeasible');
    const after = await jsonCall(app.handler, 'GET', '/api/state');
    assert.equal(after.body.version, 3);
    assert(close(after.body.applied.result.allocations.A, before.body.applied.result.allocations.A));
    assert.equal(after.body.applied.version, 3);
  });
});
