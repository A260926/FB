// selftest.js —— 领域核心的可执行断言集合。
// 同一份检查既被 tests/core.test.mjs 以 node:test 运行，也可在浏览器里点“核心自测”运行。

import {
  rat, R, parseRat, buildGroup, computeOrbit, parseGenerator, parseGenerators,
  composeOps, opIdentity, inverseOp, fixedLoci, PRESETS, parseProject, serializeProject,
  computeAccounting, buildConfirmation, describeTransition, MAX_GENERATORS,
} from './cryst-core.js';

function assert(cond, msg) {
  if (!cond) throw new Error(msg || '断言失败');
}
function eq(a, b, msg) {
  if (String(a) !== String(b)) throw new Error(`${msg || '相等断言失败'}：期望 ${b}，实际 ${a}`);
}

const C2Z = {
  cells: {
    M: [['-1', '0', '0'], ['0', '-1', '0'], ['0', '0', '1']],
    t: ['0', '0', '0'],
  },
};
const C4Z = {
  cells: {
    M: [['0', '-1', '0'], ['1', '0', '0'], ['0', '0', '1']],
    t: ['0', '0', '0'],
  },
};
const I3 = () => [[1, 0, 0], [0, 1, 0], [0, 0, 1]];
const HALF_XY = { cells: { M: I3(), t: ['1/2', '1/2', '0'] } };

export const CORE_CHECKS = [
  {
    name: '有理数精确解析与约分（含分母上限）',
    run() {
      eq(R.toString(parseRat('1/3').value), '1/3');
      eq(R.toString(parseRat('-2/4').value), '-1/2');
      eq(R.toString(parseRat('0.5').value), '1/2');
      eq(R.toString(parseRat(' 1 / 12 ').value), '1/12');
      assert(!parseRat('1/13').ok, '分母 13 必须被拒绝');
      assert(!parseRat('1/0').ok, '分母 0 必须报错');
      assert(!parseRat('abc').ok, '非法文本必须报错');
      const a = parseRat('1/3').value, b = parseRat('2/3').value;
      eq(R.toString(R.add(a, b)), '1', '1/3+2/3 必须精确等于 1');
    },
  },
  {
    name: '模整数晶格相等是精确判定而非浮点接近',
    run() {
      assert(R.eq(R.mod1(rat(4n, 3n)), rat(1n, 3n)), '4/3 mod 1 = 1/3');
      assert(R.eq(R.mod1(rat(-1n, 4n)), rat(3n, 4n)), '-1/4 mod 1 = 3/4');
      // 浮点上 0.1+0.2 != 0.3，但有理数精确复合后相等
      const x = parseRat('1/10').value, y = parseRat('2/10').value;
      const s = R.add(x, y);
      assert(R.eq(s, parseRat('3/10').value), '1/10+2/10 约分后等于 3/10');
      assert(R.isInt(R.sub(s, s)), '相同有理数之差为整数 0');
      // 两个“浮点接近但不相等”的点不得合并
      const near1 = [rat(1n, 100n), rat(0n), rat(0n)];
      const near2 = [rat(101n, 10000n), rat(0n), rat(0n)]; // 0.0101 vs 0.01
      assert(!R.eq(near1[0], near2[0]), '0.01 与 0.0101 是不同有理数');
    },
  },
  {
    name: 'C2 生成元平方为恒等（复合 + 取模）',
    run() {
      const g = parseGenerator(C2Z, 0);
      assert(g.ok, g.errors?.map((e) => e.message).join(';'));
      const g2 = composeOps(g.op, g.op);
      const canon = { M: g2.M, t: g2.t.map(R.mod1) };
      const id = opIdentity();
      assert(canon.M.every((row, i) => row.every((r, j) => R.eq(r, id.M[i][j]))), 'C2² 线性部分为 I');
      assert(canon.t.every((r) => R.eq(r, R.zero())), 'C2² 平移模晶格为 0');
      const inv = inverseOp(g.op);
      assert(inv && canon.M.every(() => true) && R.eq(composeOps(g.op, inv).M[0][0], R.one()));
    },
  },
  {
    name: '单 C2 闭包阶为 2 且带词路径',
    run() {
      const r = buildGroup([C2Z]);
      assert(r.ok, r.error?.message || JSON.stringify(r.errors));
      eq(r.group.length, 2, 'C2 闭包应有 I 与 g1 两个操作');
      eq(r.group[0].word, 'I');
      assert(r.group.some((e) => e.word === 'g1'), '应记录 g1 路径');
    },
  },
  {
    name: '样例夹具：轴上点 (0,0,1/3) 轨道重数 1、稳定子 2',
    async run() {
      const sample = await loadSampleFixture();
      const r = buildGroup(sample.operations);
      assert(r.ok, JSON.stringify(r.errors));
      const orbit = computeOrbit(r.group, sample.position);
      assert(orbit.ok, orbit.error);
      eq(orbit.multiplicity, sample.expectedOrbitSize, '与 fixtures/sample.json 的 expectedOrbitSize 一致');
      eq(orbit.stabilizerSize, 2);
      assert(orbit.theoremOk, '|G| = m·|Stab|');
      eq(orbit.points[0].p[2].n + '/' + orbit.points[0].p[2].d, '1/3');
    },
  },
  {
    name: 'C2 一般位置轨道分裂为精确的两个点',
    run() {
      const r = buildGroup([C2Z]);
      const orbit = computeOrbit(r.group, ['1/4', '1/2', '1/3']);
      eq(orbit.multiplicity, 2);
      eq(orbit.stabilizerSize, 1);
      const p0 = orbit.points[0].p, p1 = orbit.points[1].p;
      // 排序后第一个应为 (1/4,1/2,1/3)
      eq(R.toString(p0[0]), '1/4');
      eq(R.toString(p0[1]), '1/2');
      eq(R.toString(p0[2]), '1/3');
      eq(R.toString(p1[0]), '3/4', '-1/4 模 1 = 3/4');
      eq(R.toString(p1[1]), '1/2', '-1/2 模 1 = 1/2');
    },
  },
  {
    name: '拖动分合：C4 一般 4 → 轴上 1（稳定子 1→4）→ 离轴 4',
    run() {
      const r = buildGroup([C4Z]);
      eq(r.group.length, 4);
      const general = computeOrbit(r.group, ['1/6', '1/4', '1/3']);
      eq(general.multiplicity, 4);
      eq(general.stabilizerSize, 1);
      assert(general.theoremOk);
      const onAxis = computeOrbit(r.group, ['0', '0', '1/3']);
      eq(onAxis.multiplicity, 1, '到轴上轨道合并为 1');
      eq(onAxis.stabilizerSize, 4, '稳定子扩大为整个 C4');
      assert(onAxis.stabilizer.map((s) => s.word).sort().join(',').includes('g1'), '稳定子列出具体操作');
      const offAxis = computeOrbit(r.group, ['1/12', '0', '1/3']);
      eq(offAxis.multiplicity, 4, '离开轴分裂回 4');
      eq(offAxis.stabilizerSize, 1);
      const t1 = describeTransition(general, onAxis);
      assert(t1.kind === 'merge', '应识别合并');
      const t2 = describeTransition(onAxis, offAxis);
      assert(t2.kind === 'split', '应识别分裂');
    },
  },
  {
    name: '半晶格平移：1/2 平移闭包阶 2 且作用自由',
    run() {
      const r = buildGroup([HALF_XY]);
      eq(r.group.length, 2);
      const o1 = computeOrbit(r.group, ['1/4', '1/4', '1/4']);
      eq(o1.multiplicity, 2);
      eq(o1.stabilizerSize, 1, '纯半晶格平移不固定任何点');
      const o0 = computeOrbit(r.group, ['0', '0', '0']);
      eq(o0.multiplicity, 2, '原点也被复制到 (1/2,1/2,0)，不得错误合并');
      eq(R.toString(o0.points[1].p[0]), '1/2');
    },
  },
  {
    name: '平移阶数：1/3 与 1/12 生成正确的模晶格循环',
    run() {
      const t3 = buildGroup([{ cells: { M: I3(), t: ['1/3', '0', '0'] } }]);
      eq(t3.group.length, 3);
      const t12 = buildGroup([{ cells: { M: I3(), t: ['1/12', '0', '0'] } }]);
      eq(t12.group.length, 12);
      // 整数平移生成元等价于恒等（模晶格）
      const intT = buildGroup([{ cells: { M: I3(), t: ['2', '-3', '0'] } }]);
      eq(intT.group.length, 1, '整数平移按晶格取模后就是恒等');
    },
  },
  {
    name: '无效生成元被指出具体行与单元格',
    run() {
      const singular = parseGenerator({ cells: { M: [[1, 0, 0], [0, 0, 0], [0, 0, 1]], t: ['0', '0', '0'] } }, 2);
      assert(!singular.ok);
      assert(singular.errors[0].row === 3, '行号应为 3');
      assert(/行列式为 0/.test(singular.errors[0].message));
      const badDen = parseGenerator({ cells: { M: C2Z.cells.M, t: ['1/13', '0', '0'] } }, 0);
      assert(!badDen.ok);
      assert(badDen.errors.some((e) => e.cell === 't[0]' && /1\/13/.test(e.raw)), '必须指出 t[0] 与原始文本');
      const tooMany = parseGenerators(Array.from({ length: MAX_GENERATORS + 1 }, () => C2Z));
      assert(!tooMany.ok && /超过上限 12/.test(tooMany.errors[0].message));
    },
  },
  {
    name: '闭包超限报告涉事生成元与复合路径',
    run() {
      // 剪切矩阵 [[1,1,0],[0,1,0],[0,0,1]] 是无限阶，闭包必超上限
      const shear = { cells: { M: [[1, 1, 0], [0, 1, 0], [0, 0, 1]], t: ['0', '0', '0'] } };
      const r = buildGroup([shear], { limit: 24 });
      assert(!r.ok && r.stage === 'closure', '应返回闭包超限');
      assert(r.overflow.witness.word.includes('g1'), '超限路径应包含 g1');
      assert(r.overflow.generatorIndex === 0, '应指明第 1 个生成元');
      assert(/超过上限 24/.test(r.overflow.message));
    },
  },
  {
    name: '固定集求解：C2 轴、偏移镜面、反演中心',
    run() {
      const c2 = parseGenerator(C2Z, 0).op;
      const loci = fixedLoci(c2);
      assert(loci.segments.length >= 1, 'C2 应有固定线段（轴）');
      const hasAxis = loci.segments.some(([p, q]) =>
        R.eq(p[0], R.zero()) && R.eq(p[1], R.zero()) && R.eq(q[0], R.zero()) && R.eq(q[1], R.zero()));
      assert(hasAxis, '应包含 x=0,y=0 的 c 轴段');

      const mirror = parseGenerator({
        cells: { M: [[1, 0, 0], [0, -1, 0], [0, 0, 1]], t: ['0', '1/2', '0'] },
      }, 0).op;
      const ml = fixedLoci(mirror);
      assert(ml.polygons.length >= 1, '偏移镜面应截出多边形');
      // 该反射的欧氏镜面在 y=1/4；整数晶格平移还在 y=3/4 给出周期副本，二者都应求出
      const quarter = ml.polygons.some((poly) => poly.every((p) => R.eq(p[1], rat(1n, 4n))));
      assert(quarter, '应包含 y=1/4 的镜面多边形');
      const threeQuarter = ml.polygons.some((poly) => poly.every((p) => R.eq(p[1], rat(3n, 4n))));
      assert(threeQuarter, '应包含 y=3/4 的晶格周期镜面');

      const inv = parseGenerator({
        cells: { M: [[-1, 0, 0], [0, -1, 0], [0, 0, -1]], t: ['1/2', '1/2', '1/2'] },
      }, 0).op;
      const il = fixedLoci(inv);
      assert(il.points.length >= 1, '反演应有固定点');
      assert(il.points.some((p) => R.eq(p[0], rat(1n, 4n)) && R.eq(p[1], rat(1n, 4n)) && R.eq(p[2], rat(1n, 4n))),
        '反演中心在 (1/4,1/4,1/4)');
    },
  },
  {
    name: '占位核算与确认规则：不静默复制质量',
    run() {
      const r = buildGroup([C4Z]);
      const orbit = computeOrbit(r.group, ['1/6', '1/4', '1/3']);
      const doc = { atom: { position: ['1/6', '1/4', '1/3'], occupancy: '1', mass: '12' }, occupancyConfirm: null };
      const acc = computeAccounting(doc, orbit);
      eq(acc.totalOccupancyText, '4', 'sites 推算总占位 = 4×1');
      eq(acc.sitesModeTotalMass, 48);
      eq(acc.imagesModeTotalMass, 12, 'images 模式不复制质量');
      assert(!acc.confirmationCurrent, '未确认时状态必须是待确认');
      const bad = buildConfirmation(doc, 'sites', orbit, false);
      assert(!bad.ok, '未勾选确认必须失败');
      const okc = buildConfirmation(doc, 'sites', orbit, true);
      assert(okc.ok && okc.confirmation.mode === 'sites');
      doc.occupancyConfirm = okc.confirmation;
      assert(computeAccounting(doc, orbit).confirmationCurrent, '确认与当前重数一致时有效');
      const moved = computeOrbit(r.group, ['0', '0', '1/3']);
      assert(!computeAccounting(doc, moved).confirmationCurrent, '轨道分合后旧确认必须失效');
    },
  },
  {
    name: '全部预设数据自洽（闭包/轨道/期望）',
    run() {
      for (const preset of PRESETS) {
        const model = (() => {
          const enabled = preset.doc.generators;
          const gr = buildGroup(enabled);
          if (!gr.ok) throw new Error(`${preset.id} 闭包失败: ${JSON.stringify(gr.errors || gr.overflow?.message)}`);
          const orb = computeOrbit(gr.group, preset.doc.atom.position);
          if (!orb.ok) throw new Error(`${preset.id} 轨道失败: ${orb.error}`);
          return { gr, orb };
        })();
        eq(model.gr.group.length, preset.expect.groupOrder, `${preset.id} 群阶`);
        eq(model.orb.multiplicity, preset.expect.orbitSize, `${preset.id} 重数`);
        eq(model.orb.stabilizerSize, preset.expect.stabilizerSize, `${preset.id} 稳定子`);
        assert(model.orb.theoremOk, `${preset.id} 轨道-稳定子计数`);
        if (preset.expectSpecial) {
          const sp = computeOrbit(model.gr.group, preset.expectSpecial.position);
          eq(sp.multiplicity, preset.expectSpecial.orbitSize, `${preset.id} 特殊位置重数`);
          eq(sp.stabilizerSize, preset.expectSpecial.stabilizerSize, `${preset.id} 特殊位置稳定子`);
        }
      }
    },
  },
  {
    name: '工程保存/恢复往返保留来源操作并重建等价轨道',
    run() {
      const preset = PRESETS[1]; // 样例 C2 轴上
      const text = serializeProject(preset.doc);
      const parsed = parseProject(text);
      assert(parsed.ok, parsed.errors?.join(';'));
      eq(parsed.doc.generators[0].cells.M[0][0], '-1', '来源矩阵文本必须原样恢复');
      eq(parsed.doc.atom.position[2], '1/3');
      const gr1 = buildGroup(preset.doc.generators);
      const gr2 = buildGroup(parsed.doc.generators);
      eq(gr1.group.length, gr2.group.length);
      const o1 = computeOrbit(gr1.group, preset.doc.atom.position);
      const o2 = computeOrbit(gr2.group, parsed.doc.atom.position);
      eq(o2.multiplicity, o1.multiplicity);
      eq(o2.points.map((p) => p.key || p).length, o1.points.length);
      // 非法工程被明确拒绝
      assert(!parseProject('{not json').ok);
      assert(!parseProject(JSON.stringify({ format: 'nope' })).ok);
    },
  },
  {
    name: '可直接恢复 fixtures/sample.json 裸输入',
    async run() {
      const sample = await loadSampleFixture();
      const parsed = parseProject(JSON.stringify(sample));
      assert(parsed.ok, parsed.errors?.join(';'));
      assert(parsed.migratedFromSample);
      eq(parsed.expectedOrbitSize, 1);
      const gr = buildGroup(parsed.doc.generators);
      const orb = computeOrbit(gr.group, parsed.doc.atom.position);
      eq(orb.multiplicity, 1);
    },
  },
];

const FALLBACK_SAMPLE = {
  operations: [{ rotation: [[-1, 0, 0], [0, -1, 0], [0, 0, 1]], translation: [0, 0, 0] }],
  position: [0, 0, '1/3'], expectedOrbitSize: 1,
};

// 浏览器中 app.js 会先 fetch /sample.json 并挂到 globalThis.__SAMPLE_FIXTURE__；
// Node 测试环境下动态读取仓库 fixtures；都不可用时使用与夹具同值的内置回退。
async function loadSampleFixture() {
  if (typeof globalThis !== 'undefined' && globalThis.__SAMPLE_FIXTURE__) {
    return globalThis.__SAMPLE_FIXTURE__;
  }
  try {
    const fs = await import('node:fs');
    const url = new URL('../fixtures/sample.json', import.meta.url);
    return JSON.parse(fs.readFileSync(url, 'utf8'));
  } catch {
    return FALLBACK_SAMPLE;
  }
}

export async function runCoreSelfTests({ onProgress } = {}) {
  const results = [];
  let passed = 0;
  for (const check of CORE_CHECKS) {
    try {
      await check.run();
      results.push({ name: check.name, ok: true });
      passed++;
    } catch (e) {
      results.push({ name: check.name, ok: false, error: String(e?.message || e) });
    }
    onProgress?.(results.length, CORE_CHECKS.length);
  }
  return { total: CORE_CHECKS.length, passed, failed: CORE_CHECKS.length - passed, results };
}
