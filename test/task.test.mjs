// 任务测试：node:test + node:assert，仅用 Node 内置模块。
// HTTP 用例直接驱动 server.mjs 导出的 handler（沙箱禁止绑定端口），
// 并通过重新 loadDb 验证服务重启后的版本恢复。
import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { EventEmitter } from 'node:events';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

import {
  analyzeKnot,
  reverseComponent,
  directedComponents,
  canonicalTopology,
  traceStateLoops,
  jonesSubstitution,
} from '../src/core.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.dirname(here);
const fixture = JSON.parse(readFileSync(path.join(repoRoot, 'fixtures', 'knot.json')));

const curl = (over = 0) => ({
  crossings: [{ id: 'c', over, incoming: [0, 3] }],
  edges: [[['c', 0], ['c', 1]], [['c', 2], ['c', 3]]],
  freeLoops: 0,
});

test('正/负单扭转：括号随过穿切换变化，但归一化恒为 1', () => {
  const pos = analyzeKnot(curl(0));
  const neg = analyzeKnot(curl(1));
  assert.equal(pos.status, 'ok');
  assert.equal(pos.writhe, 1);
  assert.deepEqual(pos.bracket, [{ exponent: 3, coefficient: '-1' }]);
  assert.deepEqual(pos.normalized, [{ exponent: 0, coefficient: '1' }]);
  assert.equal(neg.writhe, -1);
  assert.deepEqual(neg.bracket, [{ exponent: -3, coefficient: '-1' }]);
  assert.deepEqual(neg.normalized, pos.normalized);
});

test('公开双交叉样例：四态环数 [2,1,1,2] 与精确括号/扭数/归一化', () => {
  const z = analyzeKnot(fixture);
  assert.equal(z.status, 'ok');
  assert.equal(z.writhe, -2);
  assert.deepEqual(z.bracket, [
    { exponent: -4, coefficient: '-1' },
    { exponent: 4, coefficient: '-1' },
  ]);
  assert.deepEqual(z.normalized, [
    { exponent: 2, coefficient: '-1' },
    { exponent: 10, coefficient: '-1' },
  ]);
  assert.deepEqual(z.states.map((s) => s.loops), [2, 1, 1, 2]);
});

test('states 按 id 排序、最后一位最快变化，字段与贡献格式完整', () => {
  const z = analyzeKnot(fixture);
  assert.deepEqual(z.states.map((s) => s.choices.join('')), ['AA', 'AB', 'BA', 'BB']);
  for (const s of z.states) {
    assert.equal(s.aCount + s.bCount, 2);
    assert.equal(s.aCount, s.choices.filter((x) => x === 'A').length);
    for (const term of s.contribution) {
      assert.equal(typeof term.exponent, 'number');
      assert.match(term.coefficient, /^-?[0-9]+$/);
      assert.notEqual(term.coefficient, '0');
    }
  }
  // 指数严格递增且无零项
  const exps = z.bracket.map((t) => t.exponent);
  assert.deepEqual(exps, [...exps].sort((a, b) => a - b));
  assert.ok(z.bracket.every((t) => BigInt(t.coefficient) !== 0n));
});

test('多个自由圆：n=0 时括号为 δ^(freeLoops-1)', () => {
  assert.deepEqual(analyzeKnot({ crossings: [], edges: [], freeLoops: 2 }).bracket, [
    { exponent: -2, coefficient: '-1' },
    { exponent: 2, coefficient: '-1' },
  ]);
  assert.deepEqual(analyzeKnot({ crossings: [], edges: [], freeLoops: 3 }).bracket, [
    { exponent: -4, coefficient: '1' },
    { exponent: 0, coefficient: '2' },
    { exponent: 4, coefficient: '1' },
  ]);
  assert.deepEqual(analyzeKnot({ crossings: [], edges: [], freeLoops: 1 }).bracket, [
    { exponent: 0, coefficient: '1' },
  ]);
});

test('自由圆与交叉共存：环数与括号都计入 freeLoops', () => {
  const g = { ...curl(0), freeLoops: 1 };
  const z = analyzeKnot(g);
  // 单扭转两态的交叉闭环数为 2、1，各加 1 个自由圆 => loops 为 3、2
  assert.deepEqual(z.states.map((s) => s.loops), [3, 2]);
  // <curl> · δ = (-A^3)(-A^2-A^-2) = A^5 + A
  assert.deepEqual(z.bracket, [
    { exponent: 1, coefficient: '1' },
    { exponent: 5, coefficient: '1' },
  ]);
});

test('镜像过穿切换：扭数反号，括号关于 A↔A^-1 对称，归一化指数整体取反', () => {
  const mirror = {
    ...fixture,
    crossings: fixture.crossings.map((c) => ({ ...c, over: 1 - c.over })),
  };
  const a = analyzeKnot(fixture);
  const b = analyzeKnot(mirror);
  assert.equal(b.writhe, -a.writhe);
  // 括号关于 A↔A^-1 对称：逐项取反指数后（再排序）应一致
  assert.deepEqual(
    b.bracket.map((t) => ({ exponent: -t.exponent, coefficient: t.coefficient })).sort((x, y) => x.exponent - y.exponent),
    [...a.bracket].sort((x, y) => x.exponent - y.exponent),
  );
  assert.deepEqual(b.normalized, [
    { exponent: -10, coefficient: '-1' },
    { exponent: -2, coefficient: '-1' },
  ]);
  assert.deepEqual(
    b.normalized.map((t) => t.exponent).sort((x, y) => x - y),
    a.normalized.map((t) => -t.exponent).sort((x, y) => x - y),
  );
});

test('方向非法：边两端同为 incoming 或同为离开时 invalid', () => {
  const bad = {
    crossings: [{ id: 'c', over: 0, incoming: [0, 1] }],
    edges: [[['c', 0], ['c', 1]], [['c', 2], ['c', 3]]],
    freeLoops: 0,
  };
  const r = analyzeKnot(bad);
  assert.equal(r.status, 'invalid');
  assert.equal(r.writhe, null);
  assert.equal(r.bracket, null);
  assert.equal(r.normalized, null);
  assert.deepEqual(r.states, []);
  assert.ok(r.errors.some((e) => e.includes('方向不连续')));
});

test('非平面旋转系统：亏格 1 的配对被 Euler 特征拒绝', () => {
  const genusOne = {
    crossings: [
      { id: 'x', over: 0, incoming: [0, 1] },
      { id: 'y', over: 0, incoming: [2, 3] },
    ],
    edges: [
      [['x', 0], ['y', 1]],
      [['x', 1], ['y', 0]],
      [['x', 2], ['y', 2]],
      [['x', 3], ['y', 3]],
    ],
    freeLoops: 0,
  };
  const r = analyzeKnot(genusOne);
  assert.equal(r.status, 'invalid');
  assert.ok(r.errors.some((e) => e.includes('旋转系统非平面') && e.includes('V-E+F')));
});

test('平面旋转系统通过：双交叉样例与两个互不相连的单扭转', () => {
  assert.equal(analyzeKnot(fixture).status, 'ok');
  const twoCurls = {
    crossings: [
      { id: 'c1', over: 0, incoming: [0, 3] },
      { id: 'c2', over: 0, incoming: [0, 3] },
    ],
    edges: [
      [['c1', 0], ['c1', 1]],
      [['c1', 2], ['c1', 3]],
      [['c2', 0], ['c2', 1]],
      [['c2', 2], ['c2', 3]],
    ],
    freeLoops: 0,
  };
  const r = analyzeKnot(twoCurls);
  assert.equal(r.status, 'ok');
  assert.equal(r.writhe, 2);
  // 两个独立正扭转的归一化各为 1，整体为 δ^1 = -A^-2 - A^2
  assert.deepEqual(r.normalized, [
    { exponent: -2, coefficient: '-1' },
    { exponent: 2, coefficient: '-1' },
  ]);
});

test('重名交叉点与漏接端口均 invalid', () => {
  const dup = analyzeKnot({
    crossings: [
      { id: 'c', over: 0, incoming: [0, 3] },
      { id: 'c', over: 0, incoming: [0, 3] },
    ],
    edges: [],
    freeLoops: 0,
  });
  assert.equal(dup.status, 'invalid');
  assert.ok(dup.errors.some((e) => e.includes('id 重复')));

  const missing = analyzeKnot({ ...fixture, edges: fixture.edges.slice(1) });
  assert.equal(missing.status, 'invalid');
  assert.ok(missing.errors.some((e) => e.includes('未被任何边连接')));
});

test('其余结构校验：自连边、未知 id、over 越界、freeLoops 缺失、空图', () => {
  const selfEdge = analyzeKnot({
    crossings: [{ id: 'c', over: 0, incoming: [0, 3] }],
    edges: [
      [['c', 0], ['c', 0]],
      [['c', 1], ['c', 2]],
      [['c', 3], ['c', 1]],
      [['c', 2], ['c', 3]],
    ],
    freeLoops: 0,
  });
  assert.equal(selfEdge.status, 'invalid');
  assert.ok(selfEdge.errors.some((e) => e.includes('不能把端口')));

  const unknown = analyzeKnot({
    crossings: [{ id: 'c', over: 0, incoming: [0, 3] }],
    edges: [
      [['c', 0], ['z', 1]],
      [['c', 1], ['c', 2]],
      [['c', 2], ['c', 3]],
      [['c', 3], ['c', 0]],
    ],
    freeLoops: 0,
  });
  assert.equal(unknown.status, 'invalid');

  const badOver = analyzeKnot({ ...curl(0), crossings: [{ id: 'c', over: 2, incoming: [0, 3] }] });
  assert.equal(badOver.status, 'invalid');

  assert.equal(analyzeKnot({ crossings: [], edges: [], freeLoops: 0 }).status, 'invalid');
  assert.equal(analyzeKnot({ crossings: [], edges: [], freeLoops: 5 }).status, 'invalid');
});

test('输入不被修改，且 11 个交叉点超出上限', () => {
  const snapshot = JSON.stringify(fixture);
  analyzeKnot(fixture);
  assert.equal(JSON.stringify(fixture), snapshot);
  const tooMany = {
    crossings: Array.from({ length: 11 }, (_, i) => ({ id: `k${i}`, over: 0, incoming: [0, 1] })),
    edges: [],
    freeLoops: 0,
  };
  assert.equal(analyzeKnot(tooMany).status, 'invalid');
});

test('反转整条分量方向：incoming 整体换到对侧，图仍合法且不变量一致，两次反转还原', () => {
  const g = curl(0);
  const before = analyzeKnot(g);
  assert.equal(directedComponents(g).length, 1);
  const reversed = reverseComponent(g, 0);
  assert.deepEqual(reversed.crossings[0].incoming, [2, 1]); // 0→2、3→1 后排序
  const after = analyzeKnot(reversed);
  assert.equal(after.status, 'ok');
  assert.equal(after.writhe, before.writhe);
  assert.deepEqual(after.normalized, before.normalized);
  const back = reverseComponent(reversed, 0);
  assert.deepEqual(back.crossings[0].incoming, g.crossings[0].incoming);
});

test('撤销连线语义：删边后 invalid，恢复边后分析结果完全一致', () => {
  const removed = { ...fixture, edges: fixture.edges.slice(1) };
  assert.equal(analyzeKnot(removed).status, 'invalid');
  const restored = { ...removed, edges: [...fixture.edges] };
  assert.deepEqual(analyzeKnot(restored).normalized, analyzeKnot(fixture).normalized);
});

test('平滑态追踪返回的边段可划分全部边，自由圆单独计数', () => {
  const { cycles, freeLoops } = traceStateLoops(fixture, ['A', 'A']);
  const allEdges = cycles.flatMap((c) => c.edges).sort((a, b) => a - b);
  assert.deepEqual(allEdges, [0, 1, 2, 3]);
  assert.equal(freeLoops, 0);
  assert.equal(cycles.length, 2);
});

test('canonicalTopology 忽略画布坐标，相同端口拓扑哈希一致', () => {
  const moved = structuredClone(fixture);
  moved.crossings.forEach((c) => { c.x = 999; c.y = -888; });
  assert.equal(canonicalTopology(moved), canonicalTopology(fixture));
  const other = curl(0);
  assert.notEqual(canonicalTopology(other), canonicalTopology(fixture));
});

test('Jones 仅形式换元：保留分数指数，绝不取整', () => {
  const z = analyzeKnot(fixture);
  const jones = jonesSubstitution(z.normalized);
  assert.deepEqual(jones, [
    { exponent: -0.5, coefficient: '-1' },
    { exponent: -2.5, coefficient: '-1' },
  ]);
});

// ---------- HTTP / 持久化（不绑定端口） ----------

function mockCall(handler, { method = 'GET', url = '/', body } = {}) {
  return new Promise((resolve) => {
    const req = new EventEmitter();
    req.method = method;
    req.url = url;
    const res = {
      statusCode: 200,
      headers: {},
      writeHead(code, headers = {}) {
        this.statusCode = code;
        Object.assign(this.headers, headers);
      },
      end(chunk = '') {
        resolve({ status: this.statusCode, headers: this.headers, body: String(chunk) });
      },
    };
    handler(req, res);
    if (body !== undefined) {
      req.emit('data', JSON.stringify(body));
      req.emit('end');
    }
  });
}

test('HTTP：保存版本、服务重启恢复、拓扑绑定与非法图拒绝', async (t) => {
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'knot-db-'));
  process.env.KNOT_DATA_DIR = tmp;
  const { handler, createServer } = await import('../server.mjs');

  const health = await mockCall(handler, { url: '/api/health' });
  assert.equal(health.status, 200);
  assert.deepEqual(JSON.parse(health.body), { ok: true, graphs: 0 });

  const saved = await mockCall(handler, {
    method: 'POST',
    url: '/api/graphs',
    body: { name: '双交叉', graph: fixture },
  });
  assert.equal(saved.status, 201);
  const savedBody = JSON.parse(saved.body);
  assert.equal(savedBody.version, 1);
  assert.match(savedBody.topologyHash, /^[0-9a-f]{64}$/);
  assert.deepEqual(savedBody.analysis.normalized, analyzeKnot(fixture).normalized);

  // 同名再保存 => 版本 2，且拓扑哈希相同（即使带虚假画布坐标也会被剥离）
  const withCoords = structuredClone(fixture);
  withCoords.crossings.forEach((c, i) => { c.x = 10 * i; c.y = -i; });
  const v2 = await mockCall(handler, {
    method: 'POST',
    url: '/api/graphs',
    body: { name: '双交叉', graph: withCoords },
  });
  assert.equal(JSON.parse(v2.body).version, 2);
  assert.equal(JSON.parse(v2.body).topologyHash, savedBody.topologyHash);

  // 非法图 400
  const bad = await mockCall(handler, {
    method: 'POST',
    url: '/api/graphs',
    body: { name: '坏图', graph: { ...fixture, edges: [] } },
  });
  assert.equal(bad.status, 400);
  assert.ok(JSON.parse(bad.body).errors.length > 0);

  // 坏 JSON
  const badJson = await new Promise((resolve) => {
    const req = new EventEmitter();
    req.method = 'POST';
    req.url = '/api/graphs';
    const res = {
      writeHead(code) { this.code = code; },
      end(chunk) { resolve({ code: this.code, body: String(chunk) }); },
    };
    handler(req, res);
    req.emit('data', '{not json');
    req.emit('end');
  });
  assert.equal(badJson.code, 400);

  // 模拟服务重启：重新从磁盘加载数据库
  createServer();
  const list = await mockCall(handler, { url: '/api/graphs' });
  const listed = JSON.parse(list.body);
  assert.equal(listed.length, 1);
  assert.equal(listed[0].name, '双交叉');
  assert.equal(listed[0].versions.length, 2);
  const docId = listed[0].id;

  const detail = await mockCall(handler, { url: `/api/graphs/${docId}/versions/1` });
  assert.equal(detail.status, 200);
  const detailBody = JSON.parse(detail.body);
  assert.deepEqual(detailBody.graph.crossings.map((c) => Object.keys(c).sort()), [['id', 'incoming', 'over'], ['id', 'incoming', 'over']]);

  const missingDoc = await mockCall(handler, { url: '/api/graphs/nope/versions/1' });
  assert.equal(missingDoc.status, 404);
  const missingVer = await mockCall(handler, { url: `/api/graphs/${docId}/versions/99` });
  assert.equal(missingVer.status, 404);

  // 给已存在文档追加版本的路由
  const append = await mockCall(handler, {
    method: 'POST',
    url: `/api/graphs/${docId}/versions`,
    body: { graph: curl(0) },
  });
  assert.equal(append.status, 201);
  assert.equal(JSON.parse(append.body).version, 3);

  // 落盘文件确实存在且为 JSON
  assert.ok(fs.existsSync(path.join(tmp, 'db.json')));
  assert.doesNotThrow(() => JSON.parse(fs.readFileSync(path.join(tmp, 'db.json'), 'utf8')));
});

test('HTTP：静态页面与源码可访问，路径穿越被拒', async () => {
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'knot-static-'));
  process.env.KNOT_DATA_DIR = tmp;
  const { handler } = await import('../server.mjs');

  const home = await mockCall(handler, { url: '/' });
  assert.equal(home.status, 200);
  assert.match(home.body, /平滑态工作台/);

  const core = await mockCall(handler, { url: '/src/core.mjs' });
  assert.equal(core.status, 200);
  assert.match(core.body, /analyzeKnot/);

  const escape = await mockCall(handler, { url: '/../../etc/passwd' });
  assert.notEqual(escape.status, 200);

  const noRoute = await mockCall(handler, { url: '/api/nope' });
  assert.equal(noRoute.status, 404);
});
