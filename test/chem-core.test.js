/**
 * 化学配平与限量试剂核心测试（Node 内置 test runner，零依赖）。
 * 运行：node --test test/  或  npm test
 */
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const Chem = require('../js/chem-core.js');

const {
  Q, parseFormula, analyze, applyConstraints, makePlan, ReactionSim,
  quantityToMoles, molesToUnit, convertQuantity, EXAMPLES, renderFormulaHTML
} = Chem;

const R = (reactants, products, constraints) =>
  analyze(
    reactants.map(raw => ({ side: 'react', raw }))
      .concat(products.map(raw => ({ side: 'prod', raw }))),
    constraints
  );

/* ---------------- Q 精确有理数 ---------------- */

test('Q 使用 BigInt 精确运算，0.1+0.2 不出现浮点误差', () => {
  assert.equal(Q.fromDecimal('0.1').add(Q.fromDecimal('0.2')).toString(), '3/10');
  assert.equal(new Q(1n, 3n).add(new Q(1n, 6n)).toString(), '1/2');
  assert.ok(Q.fromDecimal('2.15736').mul(Q.int(1000)).eq(Q.fromDecimal('2157.36')));
  assert.equal(Q.fromDecimal('1e-3').toString(), '1/1000');
  assert.equal(Q.fromDecimal('1.2e2').toString(), '120');
  const q = Q.fromDecimal('1').div(Q.int(3));
  assert.equal(q.toDecimal(6), '0.333333');
});

/* ---------------- 化学式解析 ---------------- */

test('解析括号：Ca(OH)2 = Ca1 O2 H2', () => {
  const p = parseFormula('Ca(OH)2');
  assert.equal(p.counts.Ca.toString(), '1');
  assert.equal(p.counts.O.toString(), '2');
  assert.equal(p.counts.H.toString(), '2');
  assert.ok(p.charge.isZero());
});

test('解析结晶水：CuSO4·5H2O = Cu1 S1 O9 H10', () => {
  const p = parseFormula('CuSO4·5H2O');
  assert.equal(p.counts.Cu.toString(), '1');
  assert.equal(p.counts.S.toString(), '1');
  assert.equal(p.counts.O.toString(), '9');
  assert.equal(p.counts.H.toString(), '10');
});

test('结晶水支持 ASCII 点号与默认 1 个水', () => {
  const a = parseFormula('CuSO4.5H2O');
  assert.equal(a.counts.O.toString(), '9');
  assert.equal(a.counts.H.toString(), '10');
  const b = parseFormula('CuSO4·H2O');
  assert.equal(b.counts.O.toString(), '5');
  assert.equal(b.counts.H.toString(), '2');
});

test('解析离子电荷的多种写法', () => {
  assert.equal(parseFormula('SO4^2-').charge.toString(), '-2');
  assert.equal(parseFormula('SO4^{2-}').charge.toString(), '-2');
  assert.equal(parseFormula('Fe^{3+}').charge.toString(), '3');
  assert.equal(parseFormula('Na+').charge.toString(), '1');
  assert.equal(parseFormula('Cl-').charge.toString(), '-1');
  assert.equal(parseFormula('Fe3+').charge.toString(), '3');
  assert.equal(parseFormula('SO4(2-)').charge.toString(), '-2');
  assert.equal(parseFormula('SO4(+2)').charge.toString(), '2');
  assert.equal(parseFormula('SO42-').charge.toString(), '-2'); // 裸连写：末位 2 为电荷
  assert.equal(parseFormula('SO42-').counts.O.toString(), '4');
  assert.equal(parseFormula('[Fe(CN)6]4-').charge.toString(), '-4');
  // Unicode 上下标
  const u = parseFormula('SO₄²⁻');
  assert.equal(u.charge.toString(), '-2');
  assert.equal(u.counts.S.toString(), '1');
  assert.equal(u.counts.O.toString(), '4');
  const f = parseFormula('Fe³⁺');
  assert.equal(f.charge.toString(), '3');
});

test('括号嵌套 + 电荷：[Fe(CN)6]^4- 元素计数正确', () => {
  const p = parseFormula('[Fe(CN)6]^4-');
  assert.equal(p.counts.Fe.toString(), '1');
  assert.equal(p.counts.C.toString(), '6');
  assert.equal(p.counts.N.toString(), '6');
  assert.equal(p.charge.toString(), '-4');
});

test('非法化学式抛出可读错误', () => {
  assert.throws(() => parseFormula(''), /为空/);
  assert.throws(() => parseFormula('Ca(OH2'), /括号不匹配/);
  assert.throws(() => parseFormula('2H2O'), /不能.*数字|元素之前/);
});

test('renderFormulaHTML 输出 sub/sup 标记并转义', () => {
  const html = renderFormulaHTML('SO4^2-');
  assert.ok(html.includes('<sub>4</sub>'));
  assert.ok(html.includes('chem-charge'));
  assert.ok(html.includes('2−'));
  assert.ok(renderFormulaHTML('CuSO4·5H2O').includes('hyd-sep'));
});

test('splitSpeciesText 正确拆分带电荷的规范写法', () => {
  assert.deepEqual(Chem.splitSpeciesText('Na+ + Cl-'), ['Na+', 'Cl-']);
  assert.deepEqual(Chem.splitSpeciesText('H2 + O2'), ['H2', 'O2']);
  assert.deepEqual(Chem.splitSpeciesText('Fe^3+ + I-'), ['Fe^3+', 'I-']);
});

/* ---------------- 配平：基础与电荷守恒 ---------------- */

test('公开样例 H2 + O2 -> H2O 得 [2,1,2]', () => {
  const res = R(['H2', 'O2'], ['H2O']);
  assert.equal(res.status, Chem.STATUS.BALANCED);
  assert.deepEqual(res.coeffInts, [2, 1, 2]);
});

test('配平同时满足元素与电荷：Fe3+ + I- -> Fe2+ + I2 得 [2,2,2,1]', () => {
  const res = R(['Fe^3+', 'I^-'], ['Fe^2+', 'I2']);
  assert.equal(res.status, Chem.STATUS.BALANCED);
  assert.deepEqual(res.coeffInts, [2, 2, 2, 1]);
  // 校验电荷行：左 2*3 + 2*(-1) = +4；右 2*(+2) = +4
  const chargeRow = res.A[res.rowKeys.indexOf(Chem.CHARGE_KEY)];
  const c = res.coeffs;
  const sum = chargeRow.reduce((acc, q, i) => acc.add(q.mul(c[i])), Q.ZERO);
  assert.ok(sum.isZero());
});

test('水合物反应 Na2CO3 + CaCl2·2H2O -> CaCO3 + NaCl + H2O 得 [1,1,1,2,2]', () => {
  const res = R(['Na2CO3', 'CaCl2·2H2O'], ['CaCO3', 'NaCl', 'H2O']);
  assert.equal(res.status, Chem.STATUS.BALANCED, JSON.stringify(res.errors));
  assert.deepEqual(res.coeffInts, [1, 1, 1, 2, 2]);
});

test('整数化得到最小正整数：Fe + O2 -> Fe2O3 得 [4,3,2]', () => {
  const res = R(['Fe', 'O2'], ['Fe2O3']);
  assert.deepEqual(res.coeffInts, [4, 3, 2]);
  const gcd = [4, 3, 2].reduce((a, b) => {
    const g = (x, y) => y ? g(y, x % y) : x;
    return g(a, b);
  }, 0);
  assert.equal(gcd, 1);
});

test('元素与电荷矩阵确实逐行守恒', () => {
  const res = R(['Ag+', 'Cl-'], ['AgCl']);
  assert.deepEqual(res.coeffInts, [1, 1, 1]);
  for (const row of res.A) {
    const s = row.reduce((acc, q, i) => acc.add(q.mul(res.coeffs[i])), Q.ZERO);
    assert.ok(s.isZero(), '守恒行应为 0');
  }
});

/* ---------------- 配平歧义 ---------------- */

test('歧义：C + O2 -> CO + CO2 有二维解空间，不擅自选解', () => {
  const res = R(['C', 'O2'], ['CO', 'CO2']);
  assert.equal(res.status, Chem.STATUS.AMBIGUOUS);
  assert.equal(res.nullity, 2);
  assert.equal(res.basis.length, 2);
  assert.equal(res.coeffInts, null);
  // 两个基解各自满足守恒
  for (const b of res.basis) {
    const bq = b.map(Q.int);
    for (const row of res.A) {
      const s = row.reduce((acc, q, i) => acc.add(q.mul(bq[i])), Q.ZERO);
      assert.ok(s.isZero());
    }
  }
});

test('歧义补充配比约束 CO:CO2=1:1 后得到唯一最简方程 [4,3,2,2]', () => {
  const base = R(['C', 'O2'], ['CO', 'CO2']);
  const idx = name => base.species.findIndex(sp => sp.raw === name);
  const constrained = applyConstraints(base, [
    { type: 'ratio', i: idx('CO'), j: idx('CO2'), ra: 1, rb: 1 }
  ]);
  assert.equal(constrained.status, Chem.STATUS.BALANCED, constrained.constraintMessage || '');
  assert.deepEqual(constrained.coeffInts, [4, 3, 2, 2]);
  // 方程核验：4C + 3O2 -> 2CO + 2CO2
  const plan = makePlan(constrained);
  assert.equal(plan.reactants.length, 2);
  assert.equal(plan.products.length, 2);
});

test('约束仍不足时保持歧义并报告剩余自由度', () => {
  const base = R(['C', 'O2'], ['CO', 'CO2']);
  const oneFixed = applyConstraints(base, [
    { type: 'fixed', i: base.species.findIndex(sp => sp.raw === 'CO'), value: '2' }
  ]);
  // 固定一个系数只钉住尺度/一个自由量，仍剩 1 维
  assert.equal(oneFixed.status, Chem.STATUS.AMBIGUOUS);
});

test('矛盾/过强约束被识别', () => {
  const base = R(['H2', 'O2'], ['H2O']);
  // 配比与守恒关系冲突：齐次方程组只剩零解 → 过约束
  const over = applyConstraints(base, [
    { type: 'ratio', i: 0, j: 1, ra: 1, rb: 1 }, // 要求 H2:O2=1:1，与 [2,1] 矛盾
    { type: 'ratio', i: 0, j: 2, ra: 1, rb: 1 }
  ]);
  assert.equal(over.status, Chem.STATUS.OVER_CONSTRAINED);
  // 两个互斥的固定系数构成 0=非零 矛盾
  const conflict = applyConstraints(base, [
    { type: 'fixed', i: 0, value: '2' },
    { type: 'fixed', i: 0, value: '3' }
  ]);
  assert.equal(conflict.status, Chem.STATUS.CONSTRAINT_CONFLICT);
});

/* ---------------- 方向冲突 / 无解 ---------------- */

test('方向分组错误：H2 + H2O -> O2 唯一解含负系数并指出负组', () => {
  const res = R(['H2', 'H2O'], ['O2']);
  assert.equal(res.status, Chem.STATUS.DIRECTION_CONFLICT);
  assert.ok(res.negative.includes(0), 'H2 应为负系数组');
  assert.deepEqual(res.signedInts, [-2, 2, 1]);
  // 把负系数物种移到对面后得到 2H2O -> 2H2 + O2
  const fixed = R(['H2O'], ['H2', 'O2']);
  assert.equal(fixed.status, Chem.STATUS.BALANCED);
  assert.deepEqual(fixed.coeffInts, [2, 2, 1]);
});

test('无关物种导致零系数：报告 unused', () => {
  const res = R(['H2', 'O2', 'He'], ['H2O']);
  // He 不出现在任何守恒行（矩阵全 0 列），零空间维数增加；唯一关系下 He 系数为 0
  assert.ok(
    res.status === Chem.STATUS.UNUSED || res.status === Chem.STATUS.AMBIGUOUS,
    '应识别多余物种，实际：' + res.status
  );
});

test('无守恒关系：H2 -> O2 为 no-solution', () => {
  const res = R(['H2'], ['O2']);
  assert.equal(res.status, Chem.STATUS.NO_SOLUTION);
});

/* ---------------- 单位换算 ---------------- */

test('单位换算：18.015 g 水 = 1 mol（原子量表为精确十进制）', () => {
  const M = Chem.MASS_Q.H.mul(Q.int(2)).add(Chem.MASS_Q.O); // 18.015
  assert.ok(M.eq(Q.fromDecimal('18.015')));
  assert.equal(M.toString(), '3603/200'); // Q 构造即约分
  const mol = quantityToMoles('18.015', 'g', M);
  assert.ok(mol.eq(Q.ONE));
  assert.ok(molesToUnit(Q.ONE, 'g', M).eq(Q.fromDecimal('18.015')));
});

test('单位换算：mol/mmol 前缀与 mg/g', () => {
  assert.ok(quantityToMoles('500', 'mmol').eq(Q.fromDecimal('0.5')));
  assert.ok(quantityToMoles('2.5', 'mmol').eq(Q.fromDecimal('0.0025')));
  const Mwater = Q.fromDecimal('18.015');
  assert.ok(quantityToMoles('18015', 'mg', Mwater).eq(Q.ONE));
  const g = molesToUnit(Q.fromDecimal('0.5'), 'g', Mwater);
  assert.ok(g.eq(Q.fromDecimal('9.0075')));
  const mmol = molesToUnit(Q.ONE, 'mmol', null);
  assert.ok(mmol.eq(Q.int(1000)));
  const back = convertQuantity('2', 'mol', 'mmol', null);
  assert.ok(back.eq(Q.int(2000)));
});

test('示例离子反应用克录入的数值正好对应 mmol 口径', () => {
  const ag = Chem.MASS_Q.Ag, cl = Chem.MASS_Q.Cl;
  assert.ok(quantityToMoles('2.15736', 'g', ag).eq(Q.fromDecimal('0.020')));
  assert.ok(quantityToMoles('0.53175', 'g', cl).eq(Q.fromDecimal('0.015')));
  assert.ok(quantityToMoles('1.07868', 'g', ag).eq(Q.fromDecimal('0.010')));
  assert.ok(quantityToMoles('0.17725', 'g', cl).eq(Q.fromDecimal('0.005')));
  assert.ok(quantityToMoles('0.53175', 'g', cl).eq(Q.fromDecimal('0.015')));
});

/* ---------------- 分批加料 + 撤销 + 总量守恒 ---------------- */

function buildHydrateSim() {
  const res = R(['Na2CO3', 'CaCl2·2H2O'], ['CaCO3', 'NaCl', 'H2O']);
  const plan = makePlan(res);
  const sim = new ReactionSim(plan);
  const uid = raw => plan.reactants.find(r => r.raw === raw).uid;
  return { res, plan, sim, uid };
}

test('水合物示例：初始载入后限量试剂与剩余量正确', () => {
  const { sim, uid } = buildHydrateSim();
  const na = uid('Na2CO3'), ca = uid('CaCl2·2H2O');
  sim.loadInitial({ [na]: Q.fromDecimal('0.010'), [ca]: Q.fromDecimal('0.008') });
  assert.ok(sim.remaining.get(na).eq(Q.fromDecimal('0.002')));
  assert.ok(sim.remaining.get(ca).isZero());
  const caco3 = sim.plan.products.find(p => p.raw === 'CaCO3').uid;
  const nacl = sim.plan.products.find(p => p.raw === 'NaCl').uid;
  const h2o = sim.plan.products.find(p => p.raw === 'H2O').uid;
  assert.ok(sim.productAmount.get(caco3).eq(Q.fromDecimal('0.008')));
  assert.ok(sim.productAmount.get(nacl).eq(Q.fromDecimal('0.016')));
  assert.ok(sim.productAmount.get(h2o).eq(Q.fromDecimal('0.016')));
  assert.ok(sim.allConserved());
});

test('两次加料只让新增量与此前剩余反应，结果与手算一致', () => {
  const { sim, uid } = buildHydrateSim();
  const na = uid('Na2CO3'), ca = uid('CaCl2·2H2O');
  sim.loadInitial({ [na]: Q.fromDecimal('0.010'), [ca]: Q.fromDecimal('0.008') });

  // 第一批：Na +0.005，Ca +0.004
  const b1 = sim.addBatch({ [na]: Q.fromDecimal('0.005'), [ca]: Q.fromDecimal('0.004') });
  assert.ok(b1.step.limiting.includes(ca));
  assert.ok(sim.remaining.get(na).eq(Q.fromDecimal('0.003')));
  assert.ok(sim.remaining.get(ca).isZero());

  // 第二批：只加 Ca 0.006；与此前剩余 Na 0.003 反应，Na 成为限量
  const b2 = sim.addBatch({ [ca]: Q.fromDecimal('0.006') });
  assert.ok(b2.step.limiting.includes(na), '第二批限量应为 Na2CO3');
  assert.ok(sim.remaining.get(na).isZero());
  assert.ok(sim.remaining.get(ca).eq(Q.fromDecimal('0.003')));

  const get = raw => sim.productAmount.get(sim.plan.products.find(p => p.raw === raw).uid);
  assert.ok(get('CaCO3').eq(Q.fromDecimal('0.015')));
  assert.ok(get('NaCl').eq(Q.fromDecimal('0.030')));
  assert.ok(get('H2O').eq(Q.fromDecimal('0.030')));
  assert.ok(sim.allConserved(), '每一步后元素/电荷/质量台账都必须守恒');

  // 逐行核对守恒表差值全为 0
  for (const row of sim.conservationRows()) assert.ok(row.ok, row.label + ' 不守恒');
});

test('撤销第二次加料：恢复第一批后的剩余与生成物，且总量仍守恒', () => {
  const { sim, uid } = buildHydrateSim();
  const na = uid('Na2CO3'), ca = uid('CaCl2·2H2O');
  sim.loadInitial({ [na]: Q.fromDecimal('0.010'), [ca]: Q.fromDecimal('0.008') });
  sim.addBatch({ [na]: Q.fromDecimal('0.005'), [ca]: Q.fromDecimal('0.004') });
  sim.addBatch({ [ca]: Q.fromDecimal('0.006') });

  const restored = sim.undoLast();
  assert.equal(restored.seq, 2);
  assert.equal(sim.batches.length, 1);
  // 恢复到第一批之后
  assert.ok(sim.remaining.get(na).eq(Q.fromDecimal('0.003')));
  assert.ok(sim.remaining.get(ca).isZero());
  const get = raw => sim.productAmount.get(sim.plan.products.find(p => p.raw === raw).uid);
  assert.ok(get('CaCO3').eq(Q.fromDecimal('0.012')));
  assert.ok(get('NaCl').eq(Q.fromDecimal('0.024')));
  assert.ok(get('H2O').eq(Q.fromDecimal('0.024')));
  assert.ok(sim.allConserved());

  // 再撤销第一批：恢复到初始载入后
  sim.undoLast();
  assert.equal(sim.batches.length, 0);
  assert.ok(sim.remaining.get(na).eq(Q.fromDecimal('0.002')));
  assert.ok(sim.remaining.get(ca).isZero());
  assert.ok(get('CaCO3').eq(Q.fromDecimal('0.008')));
  assert.ok(sim.allConserved());

  // 没有更多可撤销
  assert.equal(sim.undoLast(), null);
});

test('撤销后重新加料，状态与直接执行该批一致（总量守恒）', () => {
  const { sim, uid } = buildHydrateSim();
  const na = uid('Na2CO3'), ca = uid('CaCl2·2H2O');
  sim.loadInitial({ [na]: Q.fromDecimal('0.010'), [ca]: Q.fromDecimal('0.008') });
  sim.addBatch({ [na]: Q.fromDecimal('0.005'), [ca]: Q.fromDecimal('0.004') });
  sim.addBatch({ [ca]: Q.fromDecimal('0.006') });
  sim.undoLast();
  // 改用不同的第二批（Ca 0.002）
  sim.addBatch({ [ca]: Q.fromDecimal('0.002') });
  // 可用 Ca=0.002, Na=0.003 -> Ca 限量 xi=0.002
  assert.ok(sim.remaining.get(ca).isZero());
  assert.ok(sim.remaining.get(na).eq(Q.fromDecimal('0.001')));
  assert.ok(sim.allConserved());
});

test('公开 fixtures/sample.json 数值：H2=3,O2=1 载入后剩余 H2=1', () => {
  const sample = JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'fixtures', 'sample.json'), 'utf8'));
  const res = R(['H2', 'O2'], ['H2O']);
  assert.deepEqual(res.coeffInts, sample.expectedCoefficients);
  const plan = makePlan(res);
  const sim = new ReactionSim(plan);
  const h2 = plan.reactants.find(r => r.raw === 'H2').uid;
  const o2 = plan.reactants.find(r => r.raw === 'O2').uid;
  sim.loadInitial({ [h2]: Q.int(sample.moles.H2), [o2]: Q.int(sample.moles.O2) });
  assert.ok(sim.remaining.get(h2).eq(Q.int(sample.expectedRemainingH2)));
  assert.ok(sim.remaining.get(o2).isZero());
  assert.ok(sim.allConserved());
});

test('离子示例（克输入）两批加料 + 撤销守恒', () => {
  const res = R(['Ag+', 'Cl-'], ['AgCl']);
  const plan = makePlan(res);
  const sim = new ReactionSim(plan);
  const ag = plan.reactants.find(r => r.raw === 'Ag+');
  const cl = plan.reactants.find(r => r.raw === 'Cl-');
  const agMol = v => quantityToMoles(v, 'g', ag.molarMass);
  const clMol = v => quantityToMoles(v, 'g', cl.molarMass);
  sim.loadInitial({ [ag.uid]: agMol('2.15736'), [cl.uid]: clMol('0.53175') });
  assert.ok(sim.remaining.get(ag.uid).eq(Q.fromDecimal('0.005'))); // 20-15 mmol
  sim.addBatch({ [ag.uid]: agMol('1.07868'), [cl.uid]: clMol('0.17725') });
  assert.ok(sim.remaining.get(ag.uid).eq(Q.fromDecimal('0.010')));
  assert.ok(sim.remaining.get(cl.uid).isZero());
  sim.addBatch({ [cl.uid]: clMol('0.53175') });
  assert.ok(sim.remaining.get(ag.uid).isZero());
  assert.ok(sim.remaining.get(cl.uid).eq(Q.fromDecimal('0.005')));
  assert.ok(sim.allConserved());
  sim.undoLast();
  assert.ok(sim.remaining.get(ag.uid).eq(Q.fromDecimal('0.010')));
  assert.ok(sim.remaining.get(cl.uid).isZero());
  assert.ok(sim.allConserved());
});

test('所有内置示例都能解析；可配平示例系数为正且模拟守恒', () => {
  for (const ex of EXAMPLES) {
    const res = R(ex.reactants, ex.products);
    if (ex.id === 'ambiguous' || ex.id === 'direction') {
      assert.ok(
        [Chem.STATUS.AMBIGUOUS, Chem.STATUS.DIRECTION_CONFLICT].includes(res.status),
        ex.id + ' 状态异常: ' + res.status
      );
      continue;
    }
    assert.equal(res.status, Chem.STATUS.BALANCED, ex.id + ': ' + (res.errors || []).map(e => e.message).join(';'));
    const plan = makePlan(res);
    const sim = new ReactionSim(plan);
    const amounts = {};
    for (const [raw, spec] of Object.entries(ex.initial || {})) {
      const r = plan.reactants.find(x => x.raw === raw);
      assert.ok(r, ex.id + ' 初始物种未找到: ' + raw);
      amounts[r.uid] = quantityToMoles(spec.amount, spec.unit, r.molarMass);
    }
    sim.loadInitial(amounts);
    assert.ok(sim.allConserved(), ex.id + ' 初始台账不守恒');
    for (const batch of ex.batches || []) {
      const deltas = {};
      for (const [raw, spec] of Object.entries(batch)) {
        const r = plan.reactants.find(x => x.raw === raw);
        deltas[r.uid] = quantityToMoles(spec.amount, spec.unit, r.molarMass);
      }
      sim.addBatch(deltas);
      assert.ok(sim.allConserved(), ex.id + ' 加料后台账不守恒');
    }
    if ((ex.batches || []).length) {
      sim.undoLast();
      assert.ok(sim.allConserved(), ex.id + ' 撤销后台账不守恒');
    }
  }
});
