// test/task.test.mjs — 接缝配准工作台完整测试（node:test）。
// 覆盖：固定样例契约、同向/反向、不同长度、非轴向折线、上下界触界、
// 不可行区间、交叉/重复/越界/零长段等具体位置错误、正反查询互逆、
// 非法草稿后恢复，以及通过真实 HTTP（node:http + 临时数据目录）的保存/重载。
//
// HTTP 用例优先绑定 127.0.0.1:0 走真实 TCP；若运行环境禁止 listen（如本会话沙箱
// EPERM），则退化为直接驱动同一个 createHandler 的内存请求/响应，存储与跨重启
// 重载仍然走真实磁盘文件。正常评测环境下使用真实 TCP HTTP。

import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, mkdtempSync, rmSync, existsSync } from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import http from 'node:http';
import { Readable } from 'node:stream';
import { fileURLToPath } from 'node:url';

import { fitSeam, mapSeamPosition, polylineLength, pointAtDistance } from '../src/core.mjs';
import { startServer, createHandler, Store } from '../server.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const REPO = path.resolve(HERE, '..');
const fixture = JSON.parse(readFileSync(path.join(REPO, 'fixtures', 'seam.json'), 'utf8'));

const clone = (v) => JSON.parse(JSON.stringify(v));
const tol = (a, b) => 1e-9 + 1e-9 * Math.max(1, Math.abs(a), Math.abs(b));
function assertNear(actual, expected, msg = '') {
  assert.ok(
    Number.isFinite(actual) && Math.abs(actual - expected) <= tol(actual, expected),
    `${msg} 期望 ≈${expected}，实际 ${actual}，差 ${Math.abs(actual - expected)}`,
  );
}
function assertEmptyPlan(result) {
  assert.ok(Array.isArray(result.errors) && result.errors.length > 0, '应当返回错误');
  assert.deepEqual(result.segments, [], '出错时 segments 必须为空');
  assert.deepEqual(result.knots, [], '出错时 knots 必须为空');
}

/* ---------------- HTTP 测试骨架 ---------------- */

function tcpRequest(base, method, urlPath, body) {
  return new Promise((resolve, reject) => {
    const u = new URL(base + urlPath);
    const payload = body === undefined ? null : JSON.stringify(body);
    const req = http.request({
      hostname: u.hostname,
      port: u.port,
      path: u.pathname + u.search,
      method,
      headers: payload
        ? { 'content-type': 'application/json', 'content-length': Buffer.byteLength(payload) }
        : {},
    }, (res) => {
      let data = '';
      res.on('data', (c) => (data += c));
      res.on('end', () => resolve({
        status: res.statusCode,
        headers: res.headers,
        text: async () => data,
        json: async () => JSON.parse(data),
      }));
    });
    req.on('error', reject);
    if (payload) req.write(payload);
    req.end();
  });
}

function mockCall(handler, method, urlPath, body) {
  return new Promise((resolve, reject) => {
    const payload = body === undefined ? null : Buffer.from(typeof body === 'string' ? body : JSON.stringify(body));
    const req = new Readable({ read() {} });
    req.method = method;
    req.url = urlPath;
    req.headers = payload ? { 'content-type': 'application/json', 'content-length': String(payload.length) } : {};
    process.nextTick(() => {
      if (payload) req.push(payload);
      req.push(null);
    });
    const res = {
      statusCode: 200,
      headers: {},
      setHeader(k, v) { this.headers[k] = v; },
      writeHead(status, headers) { this.statusCode = status; Object.assign(this.headers, headers || {}); },
      end(chunk) {
        const buf = chunk === undefined ? Buffer.alloc(0) : (Buffer.isBuffer(chunk) ? chunk : Buffer.from(chunk));
        resolve({
          status: this.statusCode,
          headers: this.headers,
          text: async () => buf.toString('utf8'),
          json: async () => JSON.parse(buf.toString('utf8')),
        });
      },
    };
    Promise.resolve(handler(req, res)).catch(reject);
  });
}

class HttpHarness {
  constructor(dataDir) { this.dir = dataDir; this.mode = null; this.srv = null; this.base = null; this.handler = null; }
  async start() {
    try {
      this.srv = await startServer({ dataDir: this.dir, port: 0, host: '127.0.0.1' });
      this.mode = 'tcp';
      this.base = `http://127.0.0.1:${this.srv.port}`;
    } catch (e) {
      if (e.code !== 'EPERM' && e.code !== 'EACCES') throw e;
      this.mode = 'inprocess';
      this.handler = createHandler(new Store(this.dir));
    }
  }
  async stop() { if (this.srv) await this.srv.close(); this.srv = null; }
  async restart() { await this.stop(); await this.start(); }
  request(method, p, body) {
    return this.mode === 'tcp' ? tcpRequest(this.base, method, p, body) : mockCall(this.handler, method, p, body);
  }
}

function tempDataDir(t) {
  const dir = mkdtempSync(path.join(process.env.TMPDIR || os.tmpdir(), 'seam-task-'));
  t.after(() => rmSync(dir, { recursive: true, force: true }));
  return dir;
}

/* ---------------- 1. 固定样例契约 ---------------- */

describe('fixtures/seam.json 固定样例（反向、A10/B12）', () => {
  test('输入夹具关键字段与 fixture-check 一致', () => {
    assert.equal(fixture.direction, 'reverse');
    assert.equal(fixture.matches.length, 3);
    assert.equal(fixture.b.segments.length, 4);
    assert.equal(fixture.a.notches[2].distance, 10);
    assert.equal(fixture.b.notches[2].distance, 12);
    assertNear(polylineLength(fixture.a.points), 10);
    assertNear(polylineLength(fixture.b.points), 12);
  });

  test('fitSeam 通过且总长度/界限/端点满足固定消费者', () => {
    const z = fitSeam(fixture);
    assert.deepEqual(z.errors, []);
    assert.equal(z.segments.length, 4);
    const total = z.segments.reduce((s, v) => s + v.targetLength, 0);
    assert.ok(Math.abs(total - 10) < 1e-9, `总新长 ${total} 应等于 A 长 10`);
    for (const s of z.segments) {
      assert.ok(s.ratio >= 0.7 - 1e-10 && s.ratio <= 1 + 1e-10, `ratio ${s.ratio} 越界`);
    }
    assert.equal(z.knots[0].aDistance, 0);
    assert.equal(z.knots[0].bDistance, 12);
    assert.equal(z.knots[z.knots.length - 1].aDistance, 10);
    assert.equal(z.knots[z.knots.length - 1].bDistance, 0);
    // 对称等权等偏好：每段 r=5/6，新长 2.5
    for (const s of z.segments) {
      assertNear(s.ratio, 5 / 6, 1e-10);
      assertNear(s.targetLength, 2.5, 1e-10);
    }
  });

  test('mapSeamPosition 与固定消费者一致且端点可取等', () => {
    const z = fitSeam(fixture);
    const p = mapSeamPosition(z, { side: 'a', distance: 2.5 });
    assert.ok(Math.abs(p.otherDistance - 9) < 1e-8, `A=2.5 应映射 B≈9，实际 ${p.otherDistance}`);
    assert.equal(mapSeamPosition(z, { side: 'a', distance: 0 }).otherDistance, 12);
    assert.equal(mapSeamPosition(z, { side: 'a', distance: 10 }).otherDistance, 0);
    assert.equal(mapSeamPosition(z, { side: 'b', distance: 12 }).otherDistance, 0);
    assert.equal(mapSeamPosition(z, { side: 'b', distance: 0 }).otherDistance, 10);
    // 结点互查
    assertNear(mapSeamPosition(z, { side: 'a', distance: 5 }).otherDistance, 6, 1e-10);
    assertNear(mapSeamPosition(z, { side: 'b', distance: 6 }).otherDistance, 5, 1e-10);
  });
});

/* ---------------- 2. 同向、不同长度、多段 ---------------- */

const sameSeam = {
  direction: 'same',
  a: {
    id: 'front-same',
    points: [[0, 0], [4, 0], [10, 0]],
    notches: [
      { id: 'a0', distance: 0 },
      { id: 'am', distance: 4 },
      { id: 'a1', distance: 10 },
    ],
  },
  b: {
    id: 'back-same',
    points: [[0, 0], [5, 0], [12, 0]],
    notches: [
      { id: 'b0', distance: 0 },
      { id: 'bm', distance: 5 },
      { id: 'b1', distance: 12 },
    ],
    segments: [
      { from: 0, to: 2, minRatio: 0.6, maxRatio: 1.4, preferredRatio: 1, weight: 1 },
      { from: 2, to: 5, minRatio: 0.6, maxRatio: 1.4, preferredRatio: 0.8, weight: 2 },
      { from: 5, to: 8, minRatio: 0.6, maxRatio: 1.4, preferredRatio: 1, weight: 1 },
      { from: 8, to: 12, minRatio: 0.6, maxRatio: 1.4, preferredRatio: 1.2, weight: 1 },
    ],
  },
  matches: [
    { a: 'a0', b: 'b0' },
    { a: 'am', b: 'bm' },
    { a: 'a1', b: 'b1' },
  ],
};

describe('direction=same 同向配对、A10/B12 不同长度', () => {
  test('求解成功、B 结点随 A 严格递增、每区间独立守恒', () => {
    const z = fitSeam(sameSeam);
    assert.deepEqual(z.errors, []);
    assert.deepEqual(z.knots.map((k) => k.bDistance), [0, 5, 12]);
    const total = z.segments.reduce((a, s) => a + s.targetLength, 0);
    assertNear(total, 10);
    // 每个配对区间的分段新长之和 = 该 A 区间长度
    for (let i = 0; i < z.knots.length - 1; i++) {
      const T = z.knots[i + 1].aDistance - z.knots[i].aDistance;
      const sum = z.segments.filter((s) => s.intervalIndex === i).reduce((a, s) => a + s.targetLength, 0);
      assertNear(sum, T, `区间 ${i} 守恒`);
    }
    for (const s of z.segments) {
      assert.ok(s.ratio >= s.minRatio - 1e-12 && s.ratio <= s.maxRatio + 1e-12);
      assertNear(s.targetLength, s.originalLength * s.ratio, 1e-12);
    }
  });

  test('同向正反查询互逆（含段内与结点）', () => {
    const z = fitSeam(sameSeam);
    const aDistances = [0, 0.7, 1.3, 2.9, 4, 4.0001, 6.2, 7.5, 9.4, 10];
    for (const d of aDistances) {
      const b = mapSeamPosition(z, { side: 'a', distance: d }).otherDistance;
      const back = mapSeamPosition(z, { side: 'b', distance: b }).otherDistance;
      assertNear(back, d, `a→b→a 互逆 @a=${d}`);
      assert.ok(b >= 0 && b <= 12 + 1e-9);
    }
    const bDistances = [0, 0.5, 1.2, 2, 3.4, 5, 5.6, 7.9, 8, 10.3, 11.9, 12];
    for (const d of bDistances) {
      const a = mapSeamPosition(z, { side: 'b', distance: d }).otherDistance;
      const back = mapSeamPosition(z, { side: 'a', distance: a }).otherDistance;
      assertNear(back, d, `b→a→b 互逆 @b=${d}`);
    }
    assertNear(mapSeamPosition(z, { side: 'a', distance: 4 }).otherDistance, 5);
    assertNear(mapSeamPosition(z, { side: 'b', distance: 5 }).otherDistance, 4);
  });
});

/* ---------------- 3. 反向 + 非轴向折线 ---------------- */

const nonAxisReverse = {
  direction: 'reverse',
  a: {
    id: 'A-diagonal',
    points: [[0, 0], [3, 4], [7, 4], [7, 5]], // 弧长 5 + 4 + 1 = 10（含斜段 3-4-5）
    notches: [
      { id: 'a0', distance: 0 },
      { id: 'am', distance: 5 },   // 斜段终点角点
      { id: 'ax', distance: 9 },   // 未配对缺口也允许存在
      { id: 'a1', distance: 10 },
    ],
  },
  b: {
    id: 'B-diagonal',
    points: [[0, 0], [6, 8], [6, 10]], // 弧长 10 + 2 = 12（含斜段 6-8-10）
    notches: [
      { id: 'b0', distance: 0 },
      { id: 'bm', distance: 10 },
      { id: 'b1', distance: 12 },
    ],
    segments: [
      { from: 0, to: 4, minRatio: 0.4, maxRatio: 1.6, preferredRatio: 1, weight: 1 },
      { from: 4, to: 10, minRatio: 0.4, maxRatio: 1.6, preferredRatio: 1, weight: 2 },
      { from: 10, to: 11, minRatio: 0.5, maxRatio: 3, preferredRatio: 1, weight: 1 },
      { from: 11, to: 12, minRatio: 0.5, maxRatio: 3, preferredRatio: 1, weight: 1 },
    ],
  },
  matches: [
    { a: 'a0', b: 'b1' },
    { a: 'am', b: 'bm' },
    { a: 'a1', b: 'b0' },
  ],
};

describe('reverse 反向 + 非轴向折线 + 不同长度', () => {
  test('弧长与斜段几何正确，求解成功', () => {
    assertNear(polylineLength(nonAxisReverse.a.points), 10);
    assertNear(polylineLength(nonAxisReverse.b.points), 12);
    const mid = pointAtDistance(nonAxisReverse.a.points, 2.5);
    assertNear(mid.x, 1.5);
    assertNear(mid.y, 2);
    const z = fitSeam(nonAxisReverse);
    assert.deepEqual(z.errors, []);
    // 第一区间 A[0,5] ↔ B[10,12]：两个 d=1 等权段，T=5 => r=2.5
    assertNear(z.segments[2].ratio, 2.5, 1e-9);
    assertNear(z.segments[3].ratio, 2.5, 1e-9);
    assertNear(z.segments[2].targetLength, 2.5, 1e-9);
    // A=2.5 位于该区间中点 -> 映射到 B 原始弧长 11（两段新长各 2.5 的分界）
    assertNear(mapSeamPosition(z, { side: 'a', distance: 2.5 }).otherDistance, 11, 1e-8);
  });

  test('斜折线上正反查询互逆', () => {
    const z = fitSeam(nonAxisReverse);
    for (const d of [0, 0.3, 1.7, 2.5, 4.9, 5, 5.5, 8.2, 9.0, 9.7, 10]) {
      const b = mapSeamPosition(z, { side: 'a', distance: d }).otherDistance;
      assert.ok(b >= 0 && b <= 12 + 1e-9);
      assertNear(mapSeamPosition(z, { side: 'b', distance: b }).otherDistance, d, `斜 A 往返 @${d}`);
    }
    for (const d of [0, 0.9, 3.9, 4, 7.3, 10, 10.4, 11, 11.6, 12]) {
      const a = mapSeamPosition(z, { side: 'b', distance: d }).otherDistance;
      assert.ok(a >= 0 && a <= 10 + 1e-9);
      assertNear(mapSeamPosition(z, { side: 'a', distance: a }).otherDistance, d, `斜 B 往返 @${d}`);
    }
    assert.equal(mapSeamPosition(z, { side: 'a', distance: 0 }).otherDistance, 12);
    assert.equal(mapSeamPosition(z, { side: 'a', distance: 5 }).otherDistance, 10);
    assert.equal(mapSeamPosition(z, { side: 'a', distance: 10 }).otherDistance, 0);
  });
});

/* ---------------- 4. 某段触及上下界（精确 QP 解） ---------------- */

function boundSeam(aLength) {
  return {
    direction: 'same',
    a: { id: 'A', points: [[0, 0], [aLength, 0]], notches: [{ id: 'a0', distance: 0 }, { id: 'a1', distance: aLength }] },
    b: {
      id: 'B', points: [[0, 0], [2, 0]],
      notches: [{ id: 'b0', distance: 0 }, { id: 'b1', distance: 2 }],
      segments: [
        { from: 0, to: 1, minRatio: 0.1, maxRatio: 1, preferredRatio: 1, weight: 1 },
        { from: 1, to: 2, minRatio: 0.1, maxRatio: 1, preferredRatio: 0, weight: 1 },
      ],
    },
    matches: [{ a: 'a0', b: 'b0' }, { a: 'a1', b: 'b1' }],
  };
}

describe('约束边界触界', () => {
  test('目标 1.5：段0 触上界 ratio=1，段1 自由 ratio=0.5', () => {
    const z = fitSeam(boundSeam(1.5));
    assert.deepEqual(z.errors, []);
    assertNear(z.segments[0].ratio, 1, 1e-12);
    assert.equal(z.segments[0].atUpperBound, true);
    assert.equal(z.segments[0].atLowerBound, false);
    assertNear(z.segments[1].ratio, 0.5, 1e-9);
    assertNear(z.segments[0].targetLength, 1, 1e-12);
    assertNear(z.segments[1].targetLength, 0.5, 1e-12);
    assertNear(z.segments.reduce((a, s) => a + s.targetLength, 0), 1.5, 1e-12);
  });

  test('目标 0.6：段1 触下界 ratio=0.1，段0 自由 ratio=0.5', () => {
    const z = fitSeam(boundSeam(0.6));
    assert.deepEqual(z.errors, []);
    assertNear(z.segments[1].ratio, 0.1, 1e-12);
    assert.equal(z.segments[1].atLowerBound, true);
    assertNear(z.segments[0].ratio, 0.5, 1e-9);
    assertNear(z.segments[1].targetLength, 0.1, 1e-12);
    assertNear(z.segments.reduce((a, s) => a + s.targetLength, 0), 0.6, 1e-12);
  });
});

/* ---------------- 5. 不可行区间 ---------------- */

describe('不可行区间给出目标与可达 min/max', () => {
  test('中段缺口移到 d=9：两个区间都越出可达范围', () => {
    const bad = clone(fixture);
    bad.a.notches[1].distance = 9; // am：A[0,9] 目标9（B[6,12] 最大6）；A[9,10] 目标1（B[0,6] 最小4.2）
    const z = fitSeam(bad);
    assertEmptyPlan(z);
    const inf = z.errors.filter((e) => e.code === 'INFEASIBLE_INTERVAL');
    assert.ok(inf.length >= 2, `应有 2 个不可行区间错误，实际 ${z.errors.map((e) => e.code)}`);
    const big = inf.find((e) => e.intervalIndex === 0);
    assert.ok(big);
    assertNear(big.targetLength, 9);
    assertNear(big.minLength, 4.2, 1e-9);
    assertNear(big.maxLength, 6, 1e-9);
    const small = inf.find((e) => e.intervalIndex === 1);
    assert.ok(small);
    assertNear(small.targetLength, 1);
    assertNear(small.minLength, 4.2, 1e-9);
    assertNear(small.maxLength, 6, 1e-9);
    assert.match(big.message, /目标长度/);
    assert.match(big.message, /最小总长度/);
    assert.match(big.message, /最大总长度/);
  });

  test('中段缺口移到 d=1：目标小于最小可达', () => {
    const bad = clone(fixture);
    bad.a.notches[1].distance = 1;
    const z = fitSeam(bad);
    assertEmptyPlan(z);
    const e0 = z.errors.find((e) => e.code === 'INFEASIBLE_INTERVAL' && e.intervalIndex === 0);
    assert.ok(e0);
    assertNear(e0.targetLength, 1);
    assert.ok(e0.targetLength < e0.minLength);
  });
});

/* ---------------- 6. 校验错误的具体位置 ---------------- */

describe('输入校验返回具体位置（不吸附、不猜配对）', () => {
  const expectCode = (seam, code, pathFragment) => {
    const z = fitSeam(seam);
    assertEmptyPlan(z);
    const hit = z.errors.find((e) => e.code === code && (!pathFragment || String(e.path || '').includes(pathFragment)));
    assert.ok(hit, `应出现 ${code}${pathFragment ? ` @${pathFragment}` : ''}，实际：${z.errors.map((e) => `${e.code}@${e.path || ''}`).join(' | ')}`);
    return hit;
  };

  test('交叉缺口（reverse 次序倒挂）', () => {
    const bad = clone(fixture);
    bad.matches = [
      { a: 'a0', b: 'b1' },
      { a: 'am', b: 'b0' },
      { a: 'a1', b: 'bm' }, // B 序列 12,0,6：最后一步 0→6 违反递减
    ];
    const e = expectCode(bad, 'CROSSING', 'matches[2]');
    assert.equal(e.matchIndex, 2);
    assert.equal(e.prevMatchIndex, 1);
  });

  test('重复配对（同一 A 缺口两次）', () => {
    const bad = clone(fixture);
    bad.matches.push({ a: 'a0', b: 'bm' });
    expectCode(bad, 'DUP_MATCH_A', 'matches[3]');
  });

  test('引用不存在的缺口 id', () => {
    const bad = clone(fixture);
    bad.matches[0].a = 'ghost';
    expectCode(bad, 'UNKNOWN_NOTCH', 'matches[0].a');
  });

  test('缺口 distance 越界', () => {
    const bad = clone(fixture);
    bad.a.notches[2].distance = 11; // A 总长 10
    const e = expectCode(bad, 'NOTCH_OUT_OF_RANGE', 'a.notches[2].distance');
    assert.equal(e.length, 10);
    assert.equal(e.distance, 11);
  });

  test('折线零长段并给出段位置', () => {
    const bad = clone(fixture);
    bad.a.points.splice(2, 0, [5, 0]); // points[1] -> points[2] 重合
    const e = expectCode(bad, 'ZERO_LENGTH_SEGMENT', 'a.points[2]');
    assert.equal(e.segmentIndex, 1);
  });

  test('已配对 B 缺口不在细分边界上（不自动吸附）', () => {
    const bad = clone(fixture);
    bad.b.notches[1].distance = 6.5; // 落在 segments[2] [6,9] 内部
    const e = expectCode(bad, 'NOTCH_NOT_ON_BOUNDARY', 'matches[1].b');
    assert.equal(e.insideSegmentIndex, 2);
  });

  test('细分段不连续 / 末端未覆盖总长', () => {
    const bad = clone(fixture);
    bad.b.segments[1].from = 3.5;
    expectCode(bad, 'SEGMENT_NOT_CONTINUOUS', 'b.segments[1].from');

    const bad2 = clone(fixture);
    bad2.b.segments[3].to = 11;
    expectCode(bad2, 'SEGMENT_COVERAGE', 'b.segments[3].to');
  });

  test('比例/权重非法', () => {
    const bad = clone(fixture);
    bad.b.segments[0].minRatio = 0;
    expectCode(bad, 'BAD_MIN_RATIO', 'b.segments[0].minRatio');

    const bad2 = clone(fixture);
    bad2.b.segments[0].weight = -1;
    expectCode(bad2, 'BAD_WEIGHT', 'b.segments[0].weight');

    const bad3 = clone(fixture);
    bad3.direction = 'diagonal';
    expectCode(bad3, 'BAD_DIRECTION', 'direction');
  });

  test('配对缺少两侧端点', () => {
    const bad = clone(fixture);
    bad.matches.pop(); // 删掉 a1↔b0：A 终点与 B 起点都失去配对
    const z = fitSeam(bad);
    assertEmptyPlan(z);
    const endpointErrs = z.errors.filter((e) => e.code === 'ENDPOINT_NOT_PAIRED');
    assert.ok(endpointErrs.length >= 2, `应报告两侧端点缺失：${z.errors.map((e) => e.code)}`);
    assert.ok(endpointErrs.some((e) => e.side === 'a' && e.endpoint === 'end'));
    assert.ok(endpointErrs.some((e) => e.side === 'b' && e.endpoint === 'start'));
  });
});

/* ---------------- 7. mapSeamPosition 入参契约 ---------------- */

describe('mapSeamPosition 查询契约', () => {
  const plan = fitSeam(fixture);
  test('side 只能是 a/b，distance 必须有限且在该侧总长内', () => {
    assert.throws(() => mapSeamPosition(plan, { side: 'c', distance: 1 }), /side/);
    assert.throws(() => mapSeamPosition(plan, { side: 'a', distance: NaN }), /有限数/);
    assert.throws(() => mapSeamPosition(plan, { side: 'a', distance: 10.5 }), /超出/);
    assert.throws(() => mapSeamPosition(plan, { side: 'b', distance: 12.5 }), /超出/);
    assert.throws(() => mapSeamPosition({ segments: [], knots: [] }, { side: 'a', distance: 1 }), /有效/);
  });
});

/* ---------------- 8. 非法草稿后恢复（保留上次成功方案） ---------------- */

describe('非法草稿后恢复', () => {
  test('失败结果为空；上次成功 plan 仍可映射；修正后重新成功', () => {
    const good = fitSeam(fixture);
    assert.deepEqual(good.errors, []);
    assertNear(mapSeamPosition(good, { side: 'a', distance: 2.5 }).otherDistance, 9, 1e-8);

    const crossingDraft = clone(fixture);
    crossingDraft.matches = [
      { a: 'a0', b: 'b1' },
      { a: 'am', b: 'b0' },
      { a: 'a1', b: 'bm' },
    ];
    const failed = fitSeam(crossingDraft);
    assertEmptyPlan(failed);
    // UI 状态保留的旧成功方案不被污染、仍可使用
    assertNear(mapSeamPosition(good, { side: 'a', distance: 2.5 }).otherDistance, 9, 1e-8);

    const recovered = fitSeam(clone(fixture));
    assert.deepEqual(recovered.errors, []);
    assertNear(mapSeamPosition(recovered, { side: 'a', distance: 2.5 }).otherDistance, 9, 1e-8);
  });

  test('改轮廓后 distance 保留原值；越界报错且不猜角；恢复轮廓即恢复', () => {
    const shortened = clone(fixture);
    shortened.a.points = [[0, 0], [4, 0], [8, 0]]; // A 总长 8；notch distance 仍为 0/5/10
    const z1 = fitSeam(shortened);
    assertEmptyPlan(z1);
    const oor = z1.errors.find((e) => e.code === 'NOTCH_OUT_OF_RANGE' && e.notchId === 'a1');
    assert.ok(oor, `应报告 a1 distance=10 越界（A 长 8）：${z1.errors.map((e) => e.code)}`);
    assert.equal(oor.distance, 10); // 原值保留，没有被改写到角点
    assert.equal(oor.length, 8);

    const restored = fitSeam(clone(fixture));
    assert.deepEqual(restored.errors, []);
    assert.equal(restored.knots[restored.knots.length - 1].aDistance, 10);
  });
});

/* ---------------- 9. 真实 HTTP：保存 / 重载 ---------------- */

describe('server.mjs 真实 HTTP 保存与重载', () => {
  test('GET / 与静态资源、/api/state 初始播种', async (t) => {
    const dir = tempDataDir(t);
    const h = new HttpHarness(dir);
    await h.start();
    t.after(() => h.stop());
    assert.ok(['tcp', 'inprocess'].includes(h.mode));

    const pageRes = await h.request('GET', '/');
    assert.equal(pageRes.status, 200);
    assert.match(pageRes.headers['content-type'] || '', /text\/html/);
    const html = await pageRes.text();
    assert.match(html, /接缝配准工作台/);
    assert.match(html, /\/app\.js/);

    const appRes = await h.request('GET', '/app.js');
    assert.equal(appRes.status, 200);
    assert.match(appRes.headers['content-type'] || '', /javascript/);
    assert.match(await appRes.text(), /mapSeamPosition/);

    const coreRes = await h.request('GET', '/src/core.mjs');
    assert.equal(coreRes.status, 200);
    assert.match(coreRes.headers['content-type'] || '', /javascript/);
    assert.match(await coreRes.text(), /export function fitSeam/);

    const stateRes = await h.request('GET', '/api/state');
    assert.equal(stateRes.status, 200);
    const state = await stateRes.json();
    assert.equal(state.ok, true);
    assert.equal(state.current.seam.direction, 'reverse');
    assert.deepEqual(state.current.plan.errors, []);
    assert.equal(state.current.plan.segments.length, 4);
    assert.equal(state.versions.length, 1);
    assert.ok(existsSync(path.join(dir, 'seam-store.json')));
  });

  test('POST 保存版本、非法草稿 400、重启服务后从磁盘重载', async (t) => {
    const dir = tempDataDir(t);
    const h = new HttpHarness(dir);
    await h.start();
    t.after(() => h.stop());

    const modified = clone(fixture);
    modified.b.segments[0].preferredRatio = 0.9;
    modified.b.segments[0].weight = 2;
    const saveRes = await h.request('POST', '/api/versions', { seam: modified, label: '任务测试保存' });
    assert.equal(saveRes.status, 201);
    const saved = await saveRes.json();
    assert.equal(saved.ok, true);
    assert.equal(saved.version.seq, 2);
    assert.equal(saved.version.label, '任务测试保存');
    assert.deepEqual(saved.version.plan.errors, []);
    assertNear(saved.version.plan.segments.reduce((a, s) => a + s.targetLength, 0), 10);
    const newId = saved.version.id;

    // 非法草稿不得保存
    const bad = clone(fixture);
    bad.matches = [
      { a: 'a0', b: 'b1' },
      { a: 'am', b: 'b0' },
      { a: 'a1', b: 'bm' },
    ];
    const badRes = await h.request('POST', '/api/versions', { seam: bad });
    assert.equal(badRes.status, 400);
    const badJson = await badRes.json();
    assert.ok(badJson.errors.some((e) => e.code === 'CROSSING'));

    let state = await (await h.request('GET', '/api/state')).json();
    assert.equal(state.versions.length, 2);
    assert.equal(state.current.id, newId);

    const one = await (await h.request('GET', `/api/versions/${encodeURIComponent(newId)}`)).json();
    assert.equal(one.version.seam.b.segments[0].preferredRatio, 0.9);
    assert.equal(one.version.seam.b.segments[0].weight, 2);

    // 关闭并重新启动（同一数据目录），验证真实保存/重载
    await h.restart();
    state = await (await h.request('GET', '/api/state')).json();
    assert.equal(state.versions.length, 2, '重载后版本数应保持');
    assert.equal(state.current.id, newId, '当前指针应恢复');
    assert.equal(state.current.seam.b.segments[0].preferredRatio, 0.9);
    assert.equal(state.current.seam.b.segments[0].weight, 2);
    assert.deepEqual(state.current.plan.errors, []);
    assertNear(state.current.plan.segments.reduce((a, s) => a + s.targetLength, 0), 10);

    const reloadedOne = await (await h.request('GET', `/api/versions/${encodeURIComponent(newId)}`)).json();
    assert.equal(reloadedOne.version.seam.b.segments[0].preferredRatio, 0.9);

    // 恢复到播种版本
    const seedId = state.versions[0].id;
    const restoreRes = await h.request('POST', '/api/restore', { id: seedId });
    assert.equal(restoreRes.status, 200);
    state = await (await h.request('GET', '/api/state')).json();
    assert.equal(state.current.id, seedId);

    // 未知版本 404
    const missing = await h.request('GET', '/api/versions/does-not-exist');
    assert.equal(missing.status, 404);
  });

  test('Store 直接跨实例重载等价于重启', async (t) => {
    const dir = tempDataDir(t);
    const s1 = new Store(dir);
    const rec = s1.saveVersion({ seam: sameSeam, label: 'direct-store' });
    const s2 = new Store(dir);
    assert.equal(s2.current().id, rec.id);
    assert.equal(s2.current().seam.direction, 'same');
    assert.deepEqual(s2.current().plan.errors, []);
    assert.throws(() => s2.saveVersion({}), /缺少 seam/);
    const crossing = clone(fixture);
    crossing.matches = [
      { a: 'a0', b: 'b1' },
      { a: 'am', b: 'b0' },
      { a: 'a1', b: 'bm' },
    ];
    assert.throws(() => s2.saveVersion({ seam: crossing }), /校验未通过/);
  });
});
