// 任务测试：node --test test/task.test.mjs，仅使用 Node 内置模块。
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, existsSync } from 'node:fs';
import { mkdtemp, rm } from 'node:fs/promises';
import path from 'node:path';
import os from 'node:os';
import { EventEmitter } from 'node:events';
import { fileURLToPath } from 'node:url';
import { resolveVersions, explainCandidates } from '../src/core.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const REPO = path.resolve(HERE, '..');
const fixture = JSON.parse(readFileSync(path.join(REPO, 'fixtures', 'catalog.json'), 'utf8'));
const V = (s) => s.split('.').map(Number);
const clone = (x) => JSON.parse(JSON.stringify(x));

// ---------- 独立暴力枚举 oracle：与 src/core.mjs 不同写法的第二套实现 ----------
function oracle(input) {
  const { catalog } = input;
  const names = Object.keys(catalog);
  const satisfies = (ver, range) => {
    const tokens = range.trim().split(/\s+/);
    const t = V(ver);
    return tokens.every((tok) => {
      const m = /^(=|<=|>=|<|>)(\d+\.\d+\.\d+)$/.exec(tok);
      assert.ok(m, `oracle 遇到非法范围 ${range}`);
      const u = V(m[2]);
      const d = t[0] - u[0] || t[1] - u[1] || t[2] - u[2];
      return { '=': d === 0, '<': d < 0, '<=': d <= 0, '>': d > 0, '>=': d >= 0 }[m[1]];
    });
  };
  const entryOf = (pkg, ver) => catalog[pkg].find((e) => e.version === ver);
  const rootPkgs = Object.keys(input.roots || {});
  const assignments = [];
  const gen = (i, cur) => {
    if (i === names.length) { assignments.push(new Map(cur)); return; }
    const name = names[i];
    if (!rootPkgs.includes(name)) gen(i + 1, cur); // 缺席
    for (const e of catalog[name]) {
      cur.set(name, e.version);
      gen(i + 1, cur);
      cur.delete(name);
    }
  };
  gen(0, new Map());

  const legal = [];
  for (const a of assignments) {
    const reach = new Set();
    const stack = rootPkgs.filter((p) => a.has(p));
    while (stack.length) {
      const p = stack.pop();
      if (reach.has(p)) continue;
      reach.add(p);
      for (const d of Object.keys(entryOf(p, a.get(p)).dependencies || {})) {
        if (a.has(d) && !reach.has(d)) stack.push(d);
      }
    }
    if (reach.size !== a.size || [...a.keys()].some((p) => !reach.has(p))) continue;
    let ok = true;
    for (const [p, range] of Object.entries(input.roots || {})) {
      if (!satisfies(a.get(p), range)) { ok = false; break; }
    }
    if (!ok) continue;
    for (const [p, ver] of a) {
      const e = entryOf(p, ver);
      for (const [d, range] of Object.entries(e.dependencies || {})) {
        if (!a.has(d) || !satisfies(a.get(d), range)) { ok = false; break; }
      }
      if (!ok) break;
      for (const [peer, range] of Object.entries(e.peerDependencies || {})) {
        if (!a.has(peer) || !satisfies(a.get(peer), range)) { ok = false; break; }
      }
      if (!ok) break;
      if ((input.pins || {})[p] && (input.pins || {})[p] !== ver) { ok = false; break; }
    }
    if (ok) legal.push(a);
  }
  if (!legal.length) return null;
  const cost = (a) => Object.entries(input.lock || {}).filter(([p, ver]) => a.get(p) !== ver).length;
  const sortedNames = [...names].sort((x, y) => {
    const ax = [...x]; const ay = [...y];
    for (let i = 0; i < Math.min(ax.length, ay.length); i += 1) {
      const d = ax[i].codePointAt(0) - ay[i].codePointAt(0);
      if (d) return d;
    }
    return ax.length - ay.length;
  });
  const vec = (a) => sortedNames.map((n) => (a.has(n) ? catalog[n].map((e) => e.version).sort((x, y) => {
    const tx = V(x); const ty = V(y);
    return tx[0] - ty[0] || tx[1] - ty[1] || tx[2] - ty[2];
  }).indexOf(a.get(n)) + 1 : 0));
  let best = legal[0];
  for (const a of legal.slice(1)) {
    const c1 = cost(a); const c0 = cost(best);
    if (c1 < c0 || (c1 === c0 && JSON.stringify(vec(a)) > JSON.stringify(vec(best)))) best = a;
  }
  return { selection: Object.fromEntries(best), changedCount: cost(best) };
}

// ---------- 1. fixture 固定场景（与 contract-consumer 同一事实） ----------
test('fixture：贪心最新版反例，回退 A1/B1/C1，旧锁改动为 2', () => {
  const r = resolveVersions(fixture);
  assert.equal(r.status, 'resolved');
  assert.deepEqual(r.selection, { A: '1.0.0', B: '1.0.0', C: '1.0.0' });
  assert.equal(r.changedCount, 2);
  assert.deepEqual(r.conflictRoots, []);
  assert.deepEqual(r.errors, []);
});

test('fixture：强制 A2 与 B1 同时存在时 unsat，冲突根为删除极小集 [A,B]', () => {
  const r = resolveVersions({ ...fixture, roots: { A: '=2.0.0', B: '=1.0.0' } });
  assert.equal(r.status, 'unsat');
  assert.equal(r.selection, null);
  assert.deepEqual([...r.conflictRoots].sort(), ['A', 'B']);
  // 删除极小性：删任一项即可解。
  for (const drop of ['A', 'B']) {
    const roots = { A: '=2.0.0', B: '=1.0.0' };
    delete roots[drop];
    assert.equal(resolveVersions({ ...fixture, roots }).status, 'resolved');
  }
});

// ---------- 2. 贪心最新版反例（独立构造） ----------
test('逐包取最新版会失败，全局决议回退整条依赖链', () => {
  const input = {
    catalog: {
      P: [
        { version: '1.0.0', dependencies: { Q: '>=1.0.0 <2.0.0' } },
        { version: '2.0.0', dependencies: { Q: '>=2.0.0 <3.0.0' } },
      ],
      Q: [
        { version: '1.0.0', dependencies: { R: '=1.0.0' } },
        { version: '2.0.0', dependencies: { R: '=2.0.0' } },
      ],
      R: [{ version: '1.0.0' }, { version: '2.0.0' }],
      S: [{ version: '1.0.0', dependencies: { R: '=1.0.0' } }],
    },
    roots: { P: '>=1.0.0', S: '=1.0.0' },
    pins: {},
    lock: {},
  };
  const r = resolveVersions(input);
  assert.equal(r.status, 'resolved');
  // 贪心 P2→Q2→R2 与 S1 需要 R1 冲突；唯一合法解是整条链回退。
  assert.deepEqual(r.selection, { P: '1.0.0', Q: '1.0.0', R: '1.0.0', S: '1.0.0' });
});

// ---------- 3. 动态依赖闭包 ----------
test('选高版本会动态扩大普通依赖闭包，低版本不引入该包', () => {
  const input = {
    catalog: {
      D: [
        { version: '1.0.0', dependencies: {} },
        { version: '2.0.0', dependencies: { E: '=2.0.0' } },
      ],
      E: [{ version: '1.0.0' }, { version: '2.0.0' }],
    },
    roots: { D: '>=1.0.0' },
    pins: {},
    lock: { D: '1.0.0', E: '1.0.0' },
  };
  // D1：E 不可达被移除（1 次改动）；D2：D 变更 + E 1→2 变更（2 次）。最小改动选 D1。
  const r = resolveVersions(input);
  assert.equal(r.status, 'resolved');
  assert.deepEqual(r.selection, { D: '1.0.0' });
  assert.equal(r.changedCount, 1);
  assert.ok(!('E' in r.selection), 'peer/锁都不能让不可达的 E 留在闭包里');

  // 去掉旧锁：两个解同代价（0），平局向量最大选 D2，闭包动态包含 E2。
  const r2 = resolveVersions({ ...input, lock: {} });
  assert.deepEqual(r2.selection, { D: '2.0.0', E: '2.0.0' });
});

// ---------- 4. peer 缺失与不补装 ----------
test('缺 peer 是冲突且不自动补装；peer 被引入且范围匹配时可解', () => {
  const input = {
    catalog: {
      X: [{ version: '1.0.0', peerDependencies: { Y: '=1.0.0' } }],
      Y: [{ version: '1.0.0' }, { version: '2.0.0' }],
    },
    roots: { X: '=1.0.0' },
    pins: {},
    lock: {},
  };
  const r = resolveVersions(input);
  assert.equal(r.status, 'unsat');
  assert.deepEqual(r.conflictRoots, ['X']); // 删掉 X 空根可解，故 X 保留在删除集中

  const fixed = resolveVersions({ ...input, roots: { X: '=1.0.0', Y: '=1.0.0' } });
  assert.equal(fixed.status, 'resolved');
  assert.deepEqual(fixed.selection, { X: '1.0.0', Y: '1.0.0' });

  const mismatch = resolveVersions({ ...input, roots: { X: '=1.0.0', Y: '=2.0.0' } });
  assert.equal(mismatch.status, 'unsat');
});

test('peer 边不扩大可达闭包', () => {
  const input = {
    catalog: {
      X: [{ version: '1.0.0', peerDependencies: { Y: '=1.0.0' } }],
      Y: [{ version: '1.0.0' }],
      Z: [{ version: '1.0.0', dependencies: { X: '=1.0.0' } }],
    },
    roots: { Z: '=1.0.0' },
    pins: {},
    lock: {},
  };
  // Z→X，X 的 peer Y 未被引入 → unsat，而不是悄悄装上 Y。
  assert.equal(resolveVersions(input).status, 'unsat');
});

// ---------- 5. 旧锁孤儿清理 ----------
test('旧锁中已不可达的包被移除且计一次改动，新引入包不计改动', () => {
  const input = {
    catalog: {
      K: [{ version: '1.0.0' }],
      G: [{ version: '1.0.0' }],
    },
    roots: { K: '=1.0.0' },
    pins: {},
    lock: { K: '1.0.0', G: '1.0.0' },
  };
  const r = resolveVersions(input);
  assert.equal(r.status, 'resolved');
  assert.deepEqual(r.selection, { K: '1.0.0' });
  assert.equal(r.changedCount, 1); // G 移除计 1，K 保持
});

// ---------- 6. pin 语义 ----------
test('pin 只约束被引入的包，不会把未引入包拉进闭包', () => {
  const input = {
    catalog: {
      G: [{ version: '1.0.0' }, { version: '2.0.0' }],
      H: [{ version: '1.0.0' }],
    },
    roots: { G: '>=1.0.0' },
    pins: { H: '1.0.0' },
    lock: {},
  };
  const r = resolveVersions(input);
  assert.equal(r.status, 'resolved');
  assert.deepEqual(r.selection, { G: '2.0.0' });
  assert.ok(!('H' in r.selection));

  const pinned = resolveVersions({ ...input, pins: { G: '1.0.0', H: '1.0.0' } });
  assert.deepEqual(pinned.selection, { G: '1.0.0' });
});

// ---------- 7. 稳定平局：码点排序 + 版本序列字典序最大，缺席最小 ----------
test('同代价平局按码点包名序列取版本向量最大者', () => {
  const input = {
    catalog: {
      B: [
        { version: '1.0.0', dependencies: {} },
        { version: '2.0.0', dependencies: { a: '=1.0.0' } },
      ],
      a: [{ version: '1.0.0' }, { version: '2.0.0' }],
    },
    roots: { B: '>=1.0.0', a: '>=1.0.0' },
    pins: {},
    lock: {},
  };
  const r = resolveVersions(input);
  // 码点序 [B(66), a(97)]：解 B1+a2 向量 [1,2]，解 B2+a1 向量 [2,1] → 后者大。
  assert.deepEqual(r.selection, { B: '2.0.0', a: '1.0.0' });
});

test('缺席小于任何版本：含缺席的平局向量在该位置最小', () => {
  const input = {
    catalog: {
      K: [
        { version: '1.0.0', dependencies: {} },
        { version: '2.0.0', dependencies: { L: '=1.0.0' } },
      ],
      L: [{ version: '1.0.0' }],
    },
    roots: { K: '>=1.0.0' },
    pins: {},
    lock: {},
  };
  // K1 向量 [1, 缺席=0]；K2 向量 [2,1] → K2 胜，尽管 K1 的闭包更小。
  assert.deepEqual(resolveVersions(input).selection, { K: '2.0.0', L: '1.0.0' });
});

// ---------- 8. 冲突根：无辜根不在删除极小集中 ----------
test('冲突根集合排除独立可解的无辜根', () => {
  const input = {
    catalog: {
      ...clone(fixture.catalog),
      Z: [{ version: '1.0.0' }],
    },
    roots: { A: '=2.0.0', B: '=1.0.0', Z: '=1.0.0' },
    pins: {},
    lock: {},
  };
  const r = resolveVersions(input);
  assert.equal(r.status, 'unsat');
  assert.deepEqual(r.conflictRoots, ['A', 'B']);
  assert.ok(!r.conflictRoots.includes('Z'));
});

test('空根可解为空选择', () => {
  const r = resolveVersions({ catalog: clone(fixture.catalog), roots: {}, pins: {}, lock: {} });
  assert.equal(r.status, 'resolved');
  assert.deepEqual(r.selection, {});
  assert.equal(r.changedCount, 0);
});

test('省略 roots/pins/lock 字段按空表处理；unsat 下候选解释仍可用', () => {
  const r = resolveVersions({ catalog: clone(fixture.catalog) });
  assert.equal(r.status, 'resolved');
  assert.deepEqual(r.selection, {});

  const ex = explainCandidates({ catalog: clone(fixture.catalog), roots: { A: '=2.0.0', B: '=1.0.0' } });
  assert.equal(ex.status, 'unsat');
  assert.deepEqual(ex.result.conflictRoots.sort(), ['A', 'B']);
  assert.ok(ex.packages.length === 3);
});

test('依赖环存在兼容解时允许，不因有环判冲突', () => {
  const input = {
    catalog: {
      X: [{ version: '1.0.0', dependencies: { Y: '>=1.0.0' } }],
      Y: [{ version: '1.0.0', dependencies: { X: '>=1.0.0' } }],
    },
    roots: { X: '=1.0.0' },
    pins: {},
    lock: {},
  };
  const r = resolveVersions(input);
  assert.equal(r.status, 'resolved');
  assert.deepEqual(r.selection, { X: '1.0.0', Y: '1.0.0' });
});

// ---------- 9. 损坏输入定位为 invalid 而不是 unsat ----------
test('非法版本与范围返回带定位的 invalid', () => {
  const bads = [
    [{ roots: { A: '1.0.0' } }, '范围缺等号/比较符'],
    [{ roots: { A: '>>1.0.0' } }, '非法比较符'],
    [{ roots: { A: '=1.0.0 >2.0.0' } }, '精确范围不能连接'],
    [{ roots: { A: '>=1.0' } }, '不是三段'],
    [{ roots: { A: '>=01.0.0' } }, '前导零'],
    [{ roots: { A: '>=1.0.0-rc.1' } }, '预发布后缀'],
    [{ roots: { A: '>=1.0.0+build' } }, 'build 后缀'],
    [{ roots: { C: '>=1.0.0 <=1.0.0' } }, '同方向交集本身合法，应可解（反例检查）'],
  ];
  for (const [patch, label] of bads) {
    const r = resolveVersions({ ...clone(fixture), ...patch });
    if (label.startsWith('同方向')) {
      assert.equal(r.status, 'resolved', label);
    } else {
      assert.equal(r.status, 'invalid', label);
      assert.ok(r.errors.length > 0 && r.errors[0].where, label);
    }
  }
});

test('重复版本、未知包、未知固定版本、超规模目录均为 invalid', () => {
  const dup = clone(fixture);
  dup.catalog.A.push({ version: '1.0.0', dependencies: {} });
  assert.equal(resolveVersions(dup).status, 'invalid');

  const unknownRoot = { ...clone(fixture), roots: { NOPE: '=1.0.0' } };
  assert.equal(resolveVersions(unknownRoot).status, 'invalid');

  const unknownPin = { ...clone(fixture), pins: { A: '9.9.9' } };
  assert.equal(resolveVersions(unknownPin).status, 'invalid');

  const unknownDep = clone(fixture);
  unknownDep.catalog.A[0].dependencies.GHOST = '=1.0.0';
  assert.equal(resolveVersions(unknownDep).status, 'invalid');

  const big = {
    catalog: Object.fromEntries(Array.from({ length: 9 }, (_, i) => [`P${i}`, [{ version: '1.0.0' }]])),
    roots: {}, pins: {}, lock: {},
  };
  assert.equal(resolveVersions(big).status, 'invalid');

  const many = {
    catalog: { Q: [{ version: '1.0.0' }, { version: '2.0.0' }, { version: '3.0.0' }, { version: '4.0.0' }] },
    roots: {}, pins: {}, lock: {},
  };
  assert.equal(resolveVersions(many).status, 'invalid');
});

test('合法但无匹配的根范围属于 unsat 而非 invalid', () => {
  const r = resolveVersions({ ...clone(fixture), roots: { A: '>=9.0.0' } });
  assert.equal(r.status, 'unsat');
  assert.deepEqual(r.errors, []);
});

test('版本按三段整数元组比较，不按字符串；10.0.0 合法且大于 9.0.0', () => {
  const input = {
    catalog: {
      N: [{ version: '9.0.0' }, { version: '10.0.0' }],
      M: [{ version: '1.0.0', dependencies: { N: '>9.0.0' } }],
    },
    roots: { M: '=1.0.0' },
    pins: {},
    lock: {},
  };
  const r = resolveVersions(input);
  assert.equal(r.status, 'resolved');
  assert.deepEqual(r.selection, { M: '1.0.0', N: '10.0.0' });
  // 字符串比较会把 "10.0.0" 判为小于 "9.0.0"，这里必须选到 10。
  const strict = resolveVersions({ ...input, roots: { M: '=1.0.0', N: '=9.0.0' } });
  assert.equal(strict.status, 'unsat');
});

test('最大规模（8 包 × 3 版本）枚举与冲突根过程在时限内完成', () => {
  const names = Array.from({ length: 8 }, (_, i) => `P${i}`);
  const catalog = {};
  for (const [i, n] of names.entries()) {
    catalog[n] = [1, 2, 3].map((major) => ({
      version: `${major}.0.0`,
      dependencies: i < names.length - 1 ? { [names[i + 1]]: '>=1.0.0' } : {},
    }));
  }
  const t0 = Date.now();
  const ok = resolveVersions({ catalog, roots: { P0: '>=1.0.0' }, pins: {}, lock: {} });
  assert.equal(ok.status, 'resolved');
  assert.equal(Object.keys(ok.selection).length, 8);

  const bad = resolveVersions({ catalog, roots: { P0: '>=1.0.0', P7: '=9.0.0' }, pins: {}, lock: {} });
  assert.equal(bad.status, 'unsat');
  assert.deepEqual(bad.conflictRoots, ['P7']); // P7 根无匹配；删掉它即可解
  assert.ok(Date.now() - t0 < 3000, '8 包规模决议应在 3 秒内完成');
});

// ---------- 10. 导出锁回读为同一选择 ----------
test('导出锁回读：同一选择、零改动；且不产生项目目录写入', () => {
  const r = resolveVersions(fixture);
  assert.equal(r.status, 'resolved');
  const again = resolveVersions({ ...fixture, lock: clone(r.selection) });
  assert.equal(again.status, 'resolved');
  assert.deepEqual(again.selection, r.selection);
  assert.equal(again.changedCount, 0);
  assert.ok(!existsSync(path.join(REPO, 'data')), '核心决议绝不写盘');
});

// ---------- 11. explainCandidates 解释候选 ----------
test('候选解释标出已选项与排除原因', () => {
  const ex = explainCandidates(fixture);
  assert.equal(ex.status, 'resolved');
  const A = ex.packages.find((p) => p.name === 'A');
  const a1 = A.versions.find((v) => v.version === '1.0.0');
  const a2 = A.versions.find((v) => v.version === '2.0.0');
  assert.ok(a1.selected);
  assert.ok(a1.inAnySolution);
  assert.equal(a2.inAnySolution, false, 'A2 在 B1 约束下不属于任何合法完整解');
  assert.ok(a2.reasons.some((r) => r.includes('不存在包含该候选的合法完整解')));
  // C1 被选中且与旧锁 C2 不同；C2 是零改动候选但无法参与合法解。
  const C = ex.packages.find((p) => p.name === 'C');
  assert.ok(C.versions.find((v) => v.version === '1.0.0').selected);
  assert.ok(C.versions.find((v) => v.version === '2.0.0').reasons.some((r) => r.includes('旧锁')));
  const bad = explainCandidates({ ...clone(fixture), roots: { A: '>>1.0.0' } });
  assert.equal(bad.status, 'invalid');
});

// ---------- 12. 随机 fuzz：与独立 oracle 逐案对比 ----------
test('确定性随机目录 fuzz：结果与独立暴力枚举完全一致', () => {
  let seed = 0x9e3779b9;
  const rand = () => {
    seed = (seed * 1664525 + 1013904223) >>> 0;
    return seed / 0x100000000;
  };
  const pick = (arr) => arr[Math.floor(rand() * arr.length)];
  for (let iter = 0; iter < 200; iter += 1) {
    const pkgCount = 2 + Math.floor(rand() * 4);
    const names = Array.from({ length: pkgCount }, (_, i) => `P${i}`);
    const catalog = {};
    for (const n of names) {
      const count = 1 + Math.floor(rand() * 3);
      const vers = Array.from({ length: count }, (_, i) => `${i + 1}.0.0`);
      catalog[n] = vers.map((version) => {
        const e = { version, dependencies: {}, peerDependencies: {} };
        if (rand() < 0.6) {
          const other = pick(names.filter((x) => x !== n));
          const major = 1 + Math.floor(rand() * (catalog[other] ? catalog[other].length : 1));
          e.dependencies[other] = rand() < 0.5 ? `=${major}.0.0` : `>=1.0.0 <=${count}.0.0`;
        }
        if (rand() < 0.25) {
          const other = pick(names.filter((x) => x !== n));
          e.peerDependencies[other] = '>=1.0.0';
        }
        return e;
      });
    }
    const input = { catalog, roots: {}, pins: {}, lock: {} };
    if (rand() < 0.8) input.roots[pick(names)] = '>=1.0.0';
    if (rand() < 0.5) input.roots[pick(names)] = '>=1.0.0';
    if (rand() < 0.4) {
      const n = pick(names);
      input.pins[n] = `${1 + Math.floor(rand() * catalog[n].length)}.0.0`;
    }
    if (rand() < 0.5) {
      const n = pick(names);
      input.lock[n] = `${1 + Math.floor(rand() * catalog[n].length)}.0.0`;
    }
    const got = resolveVersions(input);
    const want = oracle(input);
    if (want === null) {
      assert.equal(got.status, 'unsat', `iter ${iter} 应无解`);
      assert.ok(Array.isArray(got.conflictRoots));
    } else {
      assert.equal(got.status, 'resolved', `iter ${iter} 应有解`);
      assert.deepEqual(got.selection, want.selection, `iter ${iter} 选择不一致`);
      assert.equal(got.changedCount, want.changedCount, `iter ${iter} 改动数不一致`);
      // 不变量：同包唯一版本、闭包恰好、peer 已满足、pin 已满足。
      for (const [p, ver] of Object.entries(got.selection)) {
        const e = catalog[p].find((x) => x.version === ver);
        for (const d of Object.keys(e.dependencies || {})) assert.ok(d in got.selection, `iter ${iter} 闭包缺 ${d}`);
        for (const peer of Object.keys(e.peerDependencies || {})) assert.ok(peer in got.selection, `iter ${iter} peer ${peer} 缺失`);
        if (input.pins[p]) assert.equal(input.pins[p], ver);
      }
      // 导出锁回读：把选择作为新 lock 再决议，必须得到同一选择且零改动。
      const back = resolveVersions({ ...input, lock: clone(got.selection) });
      assert.equal(back.status, 'resolved', `iter ${iter} 回读应可解`);
      assert.deepEqual(back.selection, got.selection, `iter ${iter} 回读选择漂移`);
      assert.equal(back.changedCount, 0, `iter ${iter} 回读应零改动`);
    }
  }
});

// ---------- 13. HTTP 计划保存与重载 ----------
class MockReq extends EventEmitter {
  constructor(method, url, body) {
    super();
    this.method = method;
    this.url = url;
    this._body = body === undefined ? '' : JSON.stringify(body);
  }
  fire() {
    if (this._body) this.emit('data', Buffer.from(this._body));
    this.emit('end');
  }
}
class MockRes {
  constructor() { this.statusCode = null; this.headers = {}; this.chunks = []; }
  writeHead(code, headers) { this.statusCode = code; Object.assign(this.headers, headers || {}); }
  end(chunk) { if (chunk) this.chunks.push(Buffer.from(chunk)); this.ended = true; }
  json() { return JSON.parse(Buffer.concat(this.chunks).toString('utf8')); }
}

async function drive(handler, method, url, body) {
  const req = new MockReq(method, url, body);
  const res = new MockRes();
  const done = new Promise((resolve) => { res.end = new Proxy(res.end, { apply: (t, thiz, args) => { Reflect.apply(t, thiz, args); resolve(); } }); });
  const p = handler(req, res);
  req.fire();
  await Promise.resolve(p);
  await done;
  return res;
}

test('HTTP：保存计划、列表、按 id 重载、静态页与路径逃逸拦截', async () => {
  const tmp = await mkdtemp(path.join(os.tmpdir(), 'plans-'));
  process.env.DATA_DIR = tmp;
  const { createHandler, createServer } = await import('../server.mjs');

  let baseUrl = null;
  let server = null;
  try {
    server = createServer();
    await new Promise((resolve, reject) => {
      server.once('error', reject);
      server.listen(0, '127.0.0.1', resolve);
    });
    baseUrl = `http://127.0.0.1:${server.address().port}`;
  } catch (err) {
    // 沙箱禁止本地绑定时退回 handler 级驱动，仍覆盖同一套路由逻辑（不计 skipped）。
    if (!['EPERM', 'EACCES'].includes(err.code)) throw err;
    server = null;
  }

  const call = async (method, urlPath, body) => {
    if (baseUrl) {
      const res = await fetch(baseUrl + urlPath, {
        method,
        headers: body === undefined ? undefined : { 'content-type': 'application/json' },
        body: body === undefined ? undefined : JSON.stringify(body),
      });
      return { status: res.status, json: await res.json(), text: null, headers: Object.fromEntries(res.headers) };
    }
    const r = await drive(createHandler(), method, urlPath, body);
    const ct = r.headers['content-type'] || '';
    return { status: r.statusCode, json: ct.includes('json') ? r.json() : null, text: Buffer.concat(r.chunks).toString('utf8'), headers: r.headers };
  };

  // 保存计划（服务端重新决议）。
  const saved = await call('POST', '/api/plans', { input: fixture, note: 'fixture 基线' });
  assert.equal(saved.status, 201);
  assert.equal(saved.json.result.status, 'resolved');
  assert.deepEqual(saved.json.result.selection, { A: '1.0.0', B: '1.0.0', C: '1.0.0' });
  assert.deepEqual(saved.json.exportedLock, saved.json.result.selection);
  const id = saved.json.id;

  // 列表与按 id 重载，输入版本原样保存。
  const list = await call('GET', '/api/plans');
  assert.equal(list.status, 200);
  assert.ok(list.json.plans.some((p) => p.id === id && p.note === 'fixture 基线'));
  const one = await call('GET', `/api/plans/${id}`);
  assert.equal(one.status, 200);
  assert.deepEqual(one.json.input.roots, fixture.roots);
  assert.deepEqual(one.json.input.lock, fixture.lock);

  // 重载后用保存的输入再决议，结果一致；导出锁回读仍是同一选择。
  const rerun = await call('POST', '/api/resolve', one.json.input);
  assert.deepEqual(rerun.json.result.selection, saved.json.result.selection);
  const roundtrip = await call('POST', '/api/resolve', { ...one.json.input, lock: saved.json.exportedLock });
  assert.equal(roundtrip.json.result.changedCount, 0);
  assert.deepEqual(roundtrip.json.result.selection, saved.json.result.selection);

  // 坏 JSON 与未知路由。
  if (baseUrl) {
    const bad = await fetch(baseUrl + '/api/plans', { method: 'POST', body: 'not-json' });
    assert.equal(bad.status, 400);
  } else {
    const handler = createHandler();
    const req = new MockReq('POST', '/api/plans');
    const res = new MockRes();
    const done = new Promise((r) => { res.end = new Proxy(res.end, { apply: (t, th, a) => { Reflect.apply(t, th, a); r(); } }); });
    const p = handler(req, res); req.fire(); await p; await done;
    assert.equal(res.statusCode, 400);
  }
  const nf = await call('GET', '/api/nope');
  assert.equal(nf.status, 404);

  // 静态页面与模块、路径逃逸（URL 会规范化 /../ 为 /server.mjs，public 下不存在即拒绝）。
  const home = await call('GET', '/');
  assert.equal(home.status, 200);
  assert.ok((home.text || JSON.stringify(home.json)).includes('离线版本决议工作台'));
  const mod = await call('GET', '/src/core.mjs');
  assert.equal(mod.status, 200);
  const appJs = await call('GET', '/app.mjs');
  assert.equal(appJs.status, 200);
  const escape = await call('GET', '/../server.mjs');
  assert.notEqual(escape.status, 200);
  const escapeBody = escape.text || JSON.stringify(escape.json);
  assert.ok(!escapeBody.includes('createHandler'), '逃逸请求不得泄露服务端源码');

  if (server) await new Promise((r) => server.close(r));
  await rm(tmp, { recursive: true, force: true });
});
