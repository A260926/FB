// 双矩阵博弈核心：最佳回应、纯策略均衡、支持集枚举、精确约束检验、
// 退化集合（区间/线段/多边形）表示、概率锁定切片与新旧解对照。
// 全部线性运算来自 rat.mjs / linsolve.mjs，不做任何浮点猜测或负值裁零。
import { Rat, R } from './rat.mjs';
import { solveLinear, feasibleRegion, diagnoseInfeasible, mapParamsToX } from './linsolve.mjs';
import { formatVec, formatExpr, subscript } from './format.mjs';

export const EXAMPLES = [
  {
    id: 'pennies',
    name: '猜硬币',
    tag: '无纯策略 · 唯一混合',
    short: '双方收益严格对立，任何纯策略格子都不是均衡；全支持集给出唯一混合 (1/2, 1/2)。',
    m: 2,
    n: 2,
    A: [
      [1, -1],
      [-1, 1],
    ],
    B: [
      [-1, 1],
      [1, -1],
    ],
    expected: { pure: 0, mixed: [{ id: 'R12C12', p: ['1/2', '1/2'], q: ['1/2', '1/2'] }] },
  },
  {
    id: 'bos',
    name: '性别战',
    tag: '两个纯均衡 + 唯一混合',
    short: '两个协调格子是纯策略均衡；全支持集另有唯一混合：行 (3/4, 1/4)、列 (1/4, 3/4)。',
    m: 2,
    n: 2,
    A: [
      [3, 1],
      [0, 2],
    ],
    B: [
      [2, 1],
      [0, 3],
    ],
    expected: { pure: [[0, 0], [1, 1]], mixed: [{ id: 'R12C12', p: ['3/4', '1/4'], q: ['1/4', '3/4'] }] },
  },
  {
    id: 'degenerate',
    name: '退化收益线段',
    tag: '连续均衡集合',
    short: '行玩家两行收益完全相同（处处无差异），均衡不是孤立点：三条精确线段拼成 Z 形连续均衡集，端点共享。',
    m: 2,
    n: 2,
    A: [
      [1, 1],
      [1, 1],
    ],
    B: [
      [3, 0],
      [0, 2],
    ],
    expected: {
      pure: [
        [0, 0],
        [1, 1],
      ],
      segments: [
        { id: 'R12C1', p0: [2 / 5, 1], q0: [1, 1] },
        { id: 'R12C2', p0: [0, 2 / 5], q0: [0, 0] },
        { id: 'R12C12', p0: [2 / 5, 2 / 5], q0: [0, 1] },
      ],
    },
  },
];

/** 所有非空子集，按位掩码顺序（确定性）。 */
export function subsets(n) {
  const out = [];
  for (let mask = 1; mask < 1 << n; mask++) {
    const s = [];
    for (let i = 0; i < n; i++) if (mask & (1 << i)) s.push(i);
    out.push(s);
  }
  return out;
}

export function argmaxIndices(values) {
  const rs = values.map((v) => Rat.of(v));
  let best = rs[0];
  for (const v of rs) if (v.gt(best)) best = v;
  return rs.map((v, i) => (v.eq(best) ? i : -1)).filter((i) => i >= 0);
}

function dot(a, b) {
  let acc = R(0);
  for (let i = 0; i < a.length; i++) acc = acc.add(a[i].mul(b[i]));
  return acc;
}

function xFormToT(form, sol) {
  const f0 = form.c.add(dot(form.v, sol.x0));
  const f = sol.basis.map((bk) => dot(form.v, bk));
  return { f0, f };
}

function expandRegion(region, sol, allCount, ownSupport) {
  const expandT = (t) => mapParamsToX(sol.x0, sol.basis, t);
  const toFull = (xLocal) => {
    const full = Array.from({ length: allCount }, () => R(0));
    ownSupport.forEach((g, l) => {
      full[g] = xLocal[l];
    });
    return full;
  };
  if (region.type === 'empty') return { type: 'empty' };
  if (region.type === 'point') {
    const local = expandT(region.tPoints[0]);
    return { type: 'point', verticesLocal: [local], verticesFull: [toFull(local)], t: region.tPoints[0] };
  }
  if (region.type === 'segment') {
    const local = region.tEndpoints.map(expandT);
    return {
      type: 'segment',
      verticesLocal: local,
      verticesFull: local.map(toFull),
      tEndpoints: region.tEndpoints,
      lo: region.lo,
      hi: region.hi,
      loConstraint: region.loConstraint,
      hiConstraint: region.hiConstraint,
      unbounded: !!region.unbounded,
    };
  }
  const local = region.hull.map(expandT);
  return { type: 'polygon', verticesLocal: local, verticesFull: local.map(toFull), hullT: region.hull };
}

function coordRanges(view, ownSupport, varLabels) {
  if (!view || view.type === 'empty' || !Array.isArray(view.verticesLocal) || view.verticesLocal.length === 0) {
    return [];
  }
  return ownSupport.map((global, l) => {
    const vals = view.verticesLocal.map((v) => v[l]);
    let min = vals[0];
    let max = vals[0];
    for (const v of vals.slice(1)) {
      if (v.lt(min)) min = v;
      if (v.gt(max)) max = v;
    }
    return { global, label: varLabels[l], min, max };
  });
}

/**
 * 分析一个玩家的混合概率因子。
 * spec 描述线性方程组（归一化 + 对手支持集内无差异）与全部不等式约束
 * （自身概率非负 + 对手集外策略不得更优）。lockRows 为锁定时追加的等式。
 */
export function analyzeFactor(spec, lockRows = []) {
  const k = spec.ownSupport.length;
  const equations = [...spec.systemRows, ...lockRows];
  const M = equations.map((r) => r.coeff);
  const b = equations.map((r) => r.rhs);
  const sol = solveLinear(M, b);

  const varLabels = spec.varLabels;
  const eForm = (l) => ({ c: R(0), v: Array.from({ length: k }, (_, i) => (i === l ? R(1) : R(0))) });

  // 每条不等式同时保留 x 空间形式与参数 t 空间形式。
  const nonnegForms = spec.ownSupport.map((g, l) => ({
    id: `nonneg-${l}`,
    kind: 'nonneg',
    label: `${varLabels[l]} ≥ 0`,
    xForm: eForm(l),
  }));
  const outsideForms = spec.outside.map((o) => ({
    id: `outside-${o.global}`,
    kind: 'outside',
    label: o.label,
    xForm: { c: R(0), v: o.margin },
    detail: o.detail || null,
  }));

  let nonnegView = { type: 'empty' };
  let region = { type: 'empty' };
  const problems = [];

  if (sol.consistent) {
    const d = sol.basis.length;
    const nonnegIcs = nonnegForms.map((f) => xFormToT(f.xForm, sol));
    const allIcs = [...nonnegIcs, ...outsideForms.map((f) => xFormToT(f.xForm, sol))];

    const nonnegRegionRaw = feasibleRegion(d, nonnegIcs);
    const fullRegionRaw = feasibleRegion(d, allIcs);
    nonnegView = expandRegion(nonnegRegionRaw, sol, spec.allCount, spec.ownSupport);
    region = expandRegion(fullRegionRaw, sol, spec.allCount, spec.ownSupport);

    // —— 非负检查证据 ——
    const nonnegItems = spec.ownSupport.map((g, l) => {
      if (nonnegView.type === 'point') {
        const value = nonnegView.verticesLocal[0][l];
        return { label: varLabels[l], value, min: value, max: value, ok: value.ge(R(0)) };
      }
      if (nonnegView.type === 'segment' || nonnegView.type === 'polygon') {
        const vals = nonnegView.verticesLocal.map((v) => v[l]);
        let min = vals[0];
        let max = vals[0];
        for (const v of vals.slice(1)) {
          if (v.lt(min)) min = v;
          if (v.gt(max)) max = v;
        }
        return { label: varLabels[l], min, max, ok: min.ge(R(0)) };
      }
      return { label: varLabels[l], ok: false };
    });

    // —— 集外约束证据 ——
    const outsideItems = spec.outside.map((o, oi) => {
      const form = outsideForms[oi].xForm;
      const marginExpr = formatExpr(form.v, varLabels, { prefix: '差额 ' });
      const item = {
        global: o.global,
        label: o.label,
        marginExpr,
        ok: true,
        values: [],
        minMargin: null,
        maxMargin: null,
      };
      if (region.type !== 'empty') {
        item.values = region.verticesLocal.map((x) => dot(form.v, x));
        item.minMargin = item.values[0];
        item.maxMargin = item.values[0];
        for (const v of item.values.slice(1)) {
          if (v.lt(item.minMargin)) item.minMargin = v;
          if (v.gt(item.maxMargin)) item.maxMargin = v;
        }
        item.ok = item.minMargin.ge(R(0));
      } else if (nonnegView.type !== 'empty') {
        // 仿射族在单纯形内但被集外约束切掉：在非负可行顶点上看差额。
        item.values = nonnegView.verticesLocal.map((x) => dot(form.v, x));
        item.minMargin = item.values[0];
        item.maxMargin = item.values[0];
        for (const v of item.values.slice(1)) {
          if (v.lt(item.minMargin)) item.minMargin = v;
          if (v.gt(item.maxMargin)) item.maxMargin = v;
        }
        item.ok = item.minMargin.ge(R(0));
      }
      return item;
    });

    // —— 失败归因 ——
    if (nonnegView.type === 'empty') {
      if (d === 0) {
        spec.ownSupport.forEach((g, l) => {
          const v = sol.x0[l];
          if (v.sign() < 0) {
            problems.push({
              kind: 'negative-prob',
              message: `概率 ${varLabels[l]} = ${v.toString()} < 0；线性解非法，按规则不得裁零为 0，该支持集候选剔除。`,
              label: varLabels[l],
              value: v,
            });
          }
        });
      } else {
        const raw = feasibleRegion(d, nonnegIcs);
        if (raw.intervalConflict) {
          problems.push({
            kind: 'nonneg-conflict',
            message: `非负约束区间矛盾：某概率要求 t ≥ ${raw.intervalConflict.lo.value.toString()}，另一约束要求 t ≤ ${raw.intervalConflict.hi.value.toString()}，无满足非负的概率。`,
          });
        } else {
          const crit = diagnoseInfeasible(d, nonnegIcs);
          problems.push({
            kind: 'nonneg-conflict',
            message: `概率非负约束联立后无可行解（关键约束下标 ${crit.join(',')}）；不做裁零处理。`,
          });
        }
      }
    }

    if (region.type === 'empty') {
      if (d === 0) {
        // 唯一解：逐条不等式求值；非负问题已在上面归因，这里只补集外约束失效。
        const allForms = [...nonnegForms, ...outsideForms];
        allIcs.forEach((ic, idx) => {
          const fdef = allForms[idx];
          const val = ic.f0; // d=0 时 f 为空，f0 即 x 空间形式在特解处的值
          if (val.sign() < 0 && fdef.kind === 'outside') {
            problems.push({
              kind: 'outside-fail',
              message: `${fdef.label} 的期望收益比支持集内高：在唯一解处差额 = ${val.toString()} < 0，候选剔除。`,
              constraintIndex: idx,
              value: val,
            });
          }
        });
      } else {
        const critIdx = diagnoseInfeasible(d, allIcs);
        const allForms = [...nonnegForms, ...outsideForms];
        const labels = critIdx.map((i) => allForms[i].label);
        const outsideCrit = critIdx.filter((i) => allForms[i].kind === 'outside');
        if (outsideCrit.length) {
          problems.push({
            kind: 'outside-conflict',
            message: `集外最优性约束与概率约束联立后不相容，关键失效约束：${labels.join('；')}。即锁定/枚举的支持集无法让集外策略不更优。`,
            critical: critIdx,
          });
        } else {
          problems.push({
            kind: 'constraint-conflict',
            message: `约束联立后可行域为空，关键失效约束：${labels.join('；')}。`,
            critical: critIdx,
          });
        }
      }
    }

    var factorChecks = { nonnegItems, outsideItems };
    return {
      side: spec.side,
      spec,
      k,
      varLabels,
      equations,
      solve: sol,
      consistent: true,
      locked: lockRows.length > 0,
      region,
      nonnegView,
      coordRanges: coordRanges(region.type === 'empty' ? nonnegView : region, spec.ownSupport, varLabels),
      checks: factorChecks,
      problems,
      status: region.type === 'empty' ? 'bad' : 'ok',
    };
  }

  // 方程组矛盾（含锁定等式与无差异/归一方程冲突）。
  const msg = `线性方程组矛盾：高斯消元得到 0 = ${sol.contradictionRhs.toString()}，${spec.side === 'row' ? '行' : '列'}玩家支持集内策略的期望收益无法同时相等（或锁定值与方程冲突）。`;
  return {
    side: spec.side,
    spec,
    k,
    varLabels,
    equations,
    solve: sol,
    consistent: false,
    locked: lockRows.length > 0,
    region: { type: 'empty' },
    nonnegView: { type: 'empty' },
    coordRanges: [],
    checks: { nonnegItems: [], outsideItems: [] },
    problems: [{ kind: 'inconsistent', message: msg, contradictionRhs: sol.contradictionRhs }],
    status: 'bad',
  };
}

/** 列玩家混合 q：用行收益矩阵 A，对行支持集 SR 的无差异条件求解，变量为列支持 SC 上的 q。 */
function buildQSpec(A, SR, SC) {
  const k = SC.length;
  const varLabels = SC.map((j) => `q${subscript(j)}`);
  const systemRows = [
    { coeff: Array.from({ length: k }, () => R(1)), rhs: R(1), kind: 'norm', label: '归一化 Σq = 1' },
  ];
  const anchor = SR[0];
  for (const i of SR.slice(1)) {
    systemRows.push({
      coeff: SC.map((j) => A[i][j].sub(A[anchor][j])),
      rhs: R(0),
      kind: 'indiff',
      label: `行${i + 1} 与 行${anchor + 1} 期望收益相等`,
    });
  }
  const outside = [];
  for (let i = 0; i < A.length; i++) {
    if (SR.includes(i)) continue;
    outside.push({
      global: i,
      label: `集外行${i + 1}`,
      margin: SC.map((j) => A[anchor][j].sub(A[i][j])),
    });
  }
  return {
    side: 'col',
    ownSupport: SC,
    allCount: A[0].length,
    varLabels,
    systemRows,
    equalPayForms: SR.map((i) => ({ global: i, label: `行${i + 1}`, coeff: SC.map((j) => A[i][j]) })),
    outside,
  };
}

/** 行玩家混合 p：用列收益矩阵 B，对列支持集 SC 的无差异条件求解，变量为行支持 SR 上的 p。 */
function buildPSpec(B, SR, SC) {
  const k = SR.length;
  const varLabels = SR.map((i) => `p${subscript(i)}`);
  const systemRows = [
    { coeff: Array.from({ length: k }, () => R(1)), rhs: R(1), kind: 'norm', label: '归一化 Σp = 1' },
  ];
  const anchor = SC[0];
  for (const j of SC.slice(1)) {
    systemRows.push({
      coeff: SR.map((i) => B[i][j].sub(B[i][anchor])),
      rhs: R(0),
      kind: 'indiff',
      label: `列${j + 1} 与 列${anchor + 1} 期望收益相等`,
    });
  }
  const outside = [];
  for (let j = 0; j < B[0].length; j++) {
    if (SC.includes(j)) continue;
    outside.push({
      global: j,
      label: `集外列${j + 1}`,
      margin: SR.map((i) => B[i][anchor].sub(B[i][j])),
    });
  }
  return {
    side: 'row',
    ownSupport: SR,
    allCount: B.length,
    varLabels,
    systemRows,
    equalPayForms: SC.map((j) => ({ global: j, label: `列${j + 1}`, coeff: SR.map((i) => B[i][j]) })),
    outside,
  };
}

function factorShort(factor) {
  const r = factor.region;
  if (r.type === 'point') return formatVec(r.verticesLocal[0]);
  if (r.type === 'segment') {
    return `线段 ${formatVec(r.verticesLocal[0])} ↔ ${formatVec(r.verticesLocal[1])}`;
  }
  if (r.type === 'polygon') return `凸多边形（${r.verticesLocal.length} 顶点）`;
  return '无解';
}

/** 分析完整双矩阵博弈，枚举全部非空支持集对。 */
export function analyzeGame(A, B) {
  const m = A.length;
  const n = A[0].length;
  const brRowToCol = Array.from({ length: n }, (_, j) => argmaxIndices(A.map((row) => row[j])));
  const brColToRow = Array.from({ length: m }, (_, i) => argmaxIndices(B[i]));

  const pureNE = [];
  for (let i = 0; i < m; i++) {
    for (let j = 0; j < n; j++) {
      if (brRowToCol[j].includes(i) && brColToRow[i].includes(j)) {
        pureNE.push({ i, j, rowPay: A[i][j], colPay: B[i][j] });
      }
    }
  }

  const candidates = [];
  for (const SR of subsets(m)) {
    for (const SC of subsets(n)) {
      const pSpec = buildPSpec(B, SR, SC);
      const qSpec = buildQSpec(A, SR, SC);
      const p = analyzeFactor(pSpec);
      const q = analyzeFactor(qSpec);

      const retained = p.status === 'ok' && q.status === 'ok';
      const reasons = [];
      if (!p.consistent || p.status === 'bad') p.problems.forEach((x) => reasons.push(`【行混合 p】${x.message}`));
      if (!q.consistent || q.status === 'bad') q.problems.forEach((x) => reasons.push(`【列混合 q】${x.message}`));
      const uniqueReasons = [...new Set(reasons)];

      let kind = 'invalid';
      let boundary = false;
      if (retained) {
        if (SR.length === 1 && SC.length === 1) kind = 'pure';
        else if (p.region.type !== 'point' || q.region.type !== 'point') kind = 'continuum';
        else kind = 'point';
        const zeroOnSupport = (factor) =>
          factor.region.verticesFull.some((v) =>
            factor.spec.ownSupport.some((g) => v[g].isZero()),
          );
        boundary = zeroOnSupport(p) || zeroOnSupport(q);
        if (boundary && kind === 'pure') boundary = false; // 单策略本来就是单位向量
      }

      const id = `R${SR.map((i) => i + 1).join('')}C${SC.map((j) => j + 1).join('')}`;
      candidates.push({
        id,
        SR: SR.slice(),
        SC: SC.slice(),
        p,
        q,
        verdict: retained ? 'retain' : 'reject',
        kind,
        boundary,
        reasons: uniqueReasons,
        summary: `p(行${SR.map((i) => i + 1).join(',')}) = ${factorShort(p)}；q(列${SC.map((j) => j + 1).join(',')}) = ${factorShort(q)}`,
      });
    }
  }

  return { m, n, A, B, brRowToCol, brColToRow, pureNE, candidates };
}

/** 独立复核一个完整混合策略对是否为纳什均衡（精确比较，供测试与页面校验）。 */
export function verifyNE(A, B, pFull, qFull) {
  const m = A.length;
  const n = A[0].length;
  const validProb =
    pFull.length === m &&
    qFull.length === n &&
    pFull.every((x) => x.ge(R(0))) &&
    qFull.every((x) => x.ge(R(0))) &&
    dot(pFull, Array.from({ length: m }, () => R(1))).eq(R(1)) &&
    dot(qFull, Array.from({ length: n }, () => R(1))).eq(R(1));
  const rowPay = A.map((row) => dot(row, qFull));
  const expectedRow = dot(pFull, rowPay);
  const colPay = B[0].map((_, j) => dot(B.map((row) => row[j]), pFull));
  const expectedCol = dot(qFull, colPay);
  const rowDeviation = rowPay.map((v, i) => ({ i, pay: v, gain: v.sub(expectedRow) }));
  const colDeviation = colPay.map((v, j) => ({ j, pay: v, gain: v.sub(expectedCol) }));
  const rowOk = rowDeviation.every((d) => d.gain.le(R(0)));
  const colOk = colDeviation.every((d) => d.gain.le(R(0)));
  return {
    ok: validProb && rowOk && colOk,
    validProb,
    rowPay,
    expectedRow,
    colPay,
    expectedCol,
    rowDeviation,
    colDeviation,
  };
}

/**
 * 锁定一个概率坐标后重算该因子的剩余可行集合。
 * side: 'p'（行玩家）或 'q'（列玩家）；globalIndex 为全局策略下标；value 为 Rat。
 */
export function analyzeLock(game, candId, side, globalIndex, value) {
  const cand = game.candidates.find((c) => c.id === candId) || game.candidates[0];
  const base = side === 'p' ? cand.p : cand.q;
  const support = base.spec.ownSupport;
  const k = support.length;
  const local = support.indexOf(globalIndex);
  const varLabel = base.varLabels[local >= 0 ? local : 0] || `x${globalIndex + 1}`;

  if (local === -1) {
    return {
      cand,
      side,
      index: globalIndex,
      value,
      lockInfo: {
        kind: 'outside-support',
        structuralZero: true,
        conflict: !value.isZero(),
        message: `该候选的支持集不含${side === 'p' ? '行' : '列'}策略 ${globalIndex + 1}，其概率在枚举中恒为 0；锁定为 ${value.toString()} 与支持集定义冲突。`,
      },
      lockedFactor: null,
      otherFactor: side === 'p' ? cand.q : cand.p,
    };
  }

  let expected = null;
  let mismatch = false;
  let diff = null;
  if (base.consistent && base.solve.basis.length === 0) {
    expected = base.solve.x0[local];
    mismatch = !expected.eq(value);
    diff = value.sub(expected);
  }

  const lockRow = {
    coeff: Array.from({ length: k }, (_, l) => (l === local ? R(1) : R(0))),
    rhs: value,
    kind: 'lock',
    label: `锁定 ${varLabel} = ${value.toString()}`,
  };
  const lockedFactor = analyzeFactor(base.spec, [lockRow]);

  return {
    cand,
    side,
    index: globalIndex,
    value,
    lockInfo: {
      kind: 'coordinate',
      local,
      varLabel,
      expected,
      mismatch,
      diff,
      message: mismatch
        ? `锁定值 ${varLabel}=${value.toString()} 与无差异/归一方程组给出的唯一值 ${expected.toString()} 不符（差 ${diff.toString()}）。`
        : expected
          ? `锁定值与方程组解一致：${varLabel}=${expected.toString()}。`
          : `锁定 ${varLabel}=${value.toString()} 后，剩余自由度由重算的可行域给出（退化集合被切片）。`,
    },
    lockedFactor,
    otherFactor: side === 'p' ? cand.q : cand.p,
  };
}

function regionDigest(factor) {
  const r = factor.region;
  if (r.type === 'empty') return { type: 'empty' };
  return {
    type: r.type,
    vertices: r.verticesFull.map((v) => formatVec(v)),
    coordRanges: factor.coordRanges.map((c) => ({
      index: c.global,
      label: c.label,
      min: c.min.toString(),
      max: c.max.toString(),
    })),
  };
}

/** 可 JSON 序列化的解摘要，用于课堂日志与旧解对照。 */
export function solutionDigest(game) {
  return {
    m: game.m,
    n: game.n,
    pureNE: game.pureNE.map(({ i, j }) => `${i + 1}-${j + 1}`),
    candidates: game.candidates.map((c) => ({
      id: c.id,
      SR: c.SR.map((i) => i + 1),
      SC: c.SC.map((j) => j + 1),
      verdict: c.verdict,
      kind: c.kind,
      boundary: c.boundary,
      summary: c.summary,
      p: regionDigest(c.p),
      q: regionDigest(c.q),
      reasons: c.reasons,
    })),
  };
}

/** 比较两份解摘要，给出逐项变化。 */
export function diffDigest(oldD, newD) {
  const oldPure = new Set(oldD.pureNE);
  const newPure = new Set(newD.pureNE);
  const pureAdded = [...newPure].filter((x) => !oldPure.has(x));
  const pureRemoved = [...oldPure].filter((x) => !newPure.has(x));

  const oldMap = new Map(oldD.candidates.map((c) => [c.id, c]));
  const newMap = new Map(newD.candidates.map((c) => [c.id, c]));
  const candidates = [];
  for (const id of new Set([...oldMap.keys(), ...newMap.keys()])) {
    const o = oldMap.get(id);
    const nw = newMap.get(id);
    if (o && !nw) {
      candidates.push({ id, change: 'gone', old: o.verdict, new: null, lines: [`候选 ${id} 在新收益下不再被枚举保留/出现`] });
      continue;
    }
    if (!o && nw) {
      candidates.push({ id, change: 'added', old: null, new: nw.verdict, lines: [`候选 ${id} 为新收益下出现的支持集对（${nw.verdict === 'retain' ? '保留' : '剔除'}）`] });
      continue;
    }
    const lines = [];
    let change = 'same';
    if (o.verdict !== nw.verdict) {
      change = 'verdict-flip';
      lines.push(`结论翻转：${o.verdict === 'retain' ? '保留' : '剔除'} → ${nw.verdict === 'retain' ? '保留' : '剔除'}`);
    }
    const og = JSON.stringify({ p: o.p, q: o.q });
    const ng = JSON.stringify({ p: nw.p, q: nw.q });
    if (og !== ng) {
      if (change === 'same') change = 'changed';
      if (o.p.type !== nw.p.type || JSON.stringify(o.p.coordRanges) !== JSON.stringify(nw.p.coordRanges)) {
        lines.push(`行混合 p：${o.p.type} ${JSON.stringify(o.p.coordRanges)} → ${nw.p.type} ${JSON.stringify(nw.p.coordRanges)}`);
      }
      if (o.q.type !== nw.q.type || JSON.stringify(o.q.coordRanges) !== JSON.stringify(nw.q.coordRanges)) {
        lines.push(`列混合 q：${o.q.type} ${JSON.stringify(o.q.coordRanges)} → ${nw.q.type} ${JSON.stringify(nw.q.coordRanges)}`);
      }
    }
    if (change === 'same') lines.push('支持集结论与概率集合均未变化');
    candidates.push({ id, change, old: o.verdict, new: nw.verdict, lines });
  }
  return { pureAdded, pureRemoved, candidates };
}

/** 2×2 最佳回应对应关系图数据（归一化坐标 x=p₀, y=q₀，端点均为 Rat）。 */
export function brGraph2x2(game) {
  const { A, B } = game;
  if (game.m !== 2 || game.n !== 2) return null;

  // 行玩家对 q0 的最佳回应：D(q) = u(行0) - u(行1) = c + d q
  const cR = A[0][1].sub(A[1][1]); // q=0（列1 纯策略）时的差
  const dR = A[0][0].sub(A[1][0]).sub(cR);
  const row = correspondence1D(cR, dR, 'y'); // 自变量 y=q0，决定 x=p0

  // 列玩家对 p0 的最佳回应：E(p) = v(列0) - v(列1) = c + d p
  const cC = B[1][0].sub(B[1][1]); // p=0（行1）时的差
  const dC = B[0][0].sub(B[0][1]).sub(cC);
  const col = correspondence1D(cC, dC, 'x'); // 自变量 x=p0，决定 y=q0

  // 叠加枚举得到的均衡几何（每个保留候选的 p0/q0 区间乘积）。
  const eqShapes = [];
  for (const cand of game.candidates.filter((c) => c.verdict === 'retain')) {
    const pRange = cand.p.coordRanges.find((r) => r.global === 0) || null;
    const qRange = cand.q.coordRanges.find((r) => r.global === 0) || null;
    const xLo = pRange ? pRange.min : R(0);
    const xHi = pRange ? pRange.max : R(0);
    const yLo = qRange ? qRange.min : R(0);
    const yHi = qRange ? qRange.max : R(0);
    eqShapes.push({ xLo, xHi, yLo, yHi, candId: cand.id, kind: cand.kind });
  }
  return { row, col, eqShapes };
}

/**
 * 一维线性差额的最佳回应对应段。
 * axis='y'：差额关于 y，正→输出 x=1（行0），负→x=0，零点→水平线 y=root。
 * axis='x'：差额关于 x，正→输出 y=1（列0），负→y=0，零点→垂直线 x=root。
 */
function correspondence1D(c, d, axis) {
  const zero = R(0);
  if (d.isZero()) {
    if (c.isZero()) return { identity: true, pieces: [], root: null, note: '两行（列）收益在所有对手混合下完全相同，该玩家处处无差异' };
    const preferZero = c.sign() > 0; // 差额恒正 → 总选策略0
    const pieces =
      axis === 'y'
        ? [{ fixed: 'x', value: preferZero ? R(1) : R(0), y0: zero, y1: R(1), kind: 'edge' }]
        : [{ fixed: 'y', value: preferZero ? R(1) : R(0), x0: zero, x1: R(1), kind: 'edge' }];
    return { identity: false, pieces, root: null, constantSign: c.sign() };
  }
  const root = c.neg().div(d);
  const rootIn = root.ge(zero) && root.le(R(1));
  const pieces = [];
  if (!rootIn) {
    // 区间内符号不变：看 c 与 c+d（端点）。
    const signAt0 = c.sign();
    const preferZero = signAt0 > 0;
    pieces.push(
      axis === 'y'
        ? { fixed: 'x', value: preferZero ? R(1) : R(0), y0: zero, y1: R(1), kind: 'edge' }
        : { fixed: 'y', value: preferZero ? R(1) : R(0), x0: zero, x1: R(1), kind: 'edge' },
    );
    return { identity: false, pieces, root: null, constantSign: signAt0 };
  }
  // 两段边界 + 零点处的无差异整段。
  // [0,root] 上的符号由 c 决定（root 是唯一零点）。
  const signLeft = c.sign();
  const pick = (sign) => (sign > 0 ? R(1) : R(0)); // 差额>0 → 选编号0策略 → 坐标1
  if (axis === 'y') {
    pieces.push({ fixed: 'x', value: pick(signLeft), y0: zero, y1: root, kind: 'edge' });
    pieces.push({ fixed: 'x', value: pick(-signLeft), y0: root, y1: R(1), kind: 'edge' });
    pieces.push({ fixed: 'y', value: root, x0: zero, x1: R(1), kind: 'indiff' });
  } else {
    pieces.push({ fixed: 'y', value: pick(signLeft), x0: zero, x1: root, kind: 'edge' });
    pieces.push({ fixed: 'y', value: pick(-signLeft), x0: root, x1: R(1), kind: 'edge' });
    pieces.push({ fixed: 'x', value: root, y0: zero, y1: R(1), kind: 'indiff' });
  }
  return { identity: false, pieces, root };
}

/** 用示例 id 直接得到 Rat 矩阵并分析。 */
export function analyzeExample(id) {
  const ex = EXAMPLES.find((e) => e.id === id) || EXAMPLES[0];
  const A = ex.A.map((row) => row.map((v) => R(v)));
  const B = ex.B.map((row) => row.map((v) => R(v)));
  return { example: ex, game: analyzeGame(A, B) };
}
