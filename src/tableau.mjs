// 单纯形表的纯数学层：精确分数矩阵、枢轴旋转、比值检验、Bland 选元。
// 不依赖 DOM，可被浏览器页面与 Node 测试共用。
//
// 表的约定（与 model.mjs 的标准化配套）：
//   rows[r][0..V-1] 为约束方程系数，rows[r][V] 为右端 b；
//   obj[0..V-1] 为目标方程 “OBJ + Σ q_j x_j = q0” 的系数，obj[V] = q0；
//   basis[r] 是第 r 个约束行当前基变量的列号；规范表中基列是单位向量，
//   且 obj[basis[r]] = 0。当前基可行解：基变量 = rows[r][V]，非基变量 = 0，
//   目标值 OBJ = obj[V]。
//   Crows/Cobj 是行来源组合矩阵：当前每一行 = 来源行的线性组合，
//   用于测试“每步等式关系”和生成冗余/矛盾证书。

import { F } from './fraction.mjs';

export class PivotError extends Error {}

export function cloneTableau(t) {
  return {
    ...t,
    vars: t.vars,
    rows: t.rows.map((r) => r.slice()),
    obj: t.obj.slice(),
    basis: t.basis.slice(),
    Crows: t.Crows.map((r) => r.slice()),
    Cobj: t.Cobj.slice(),
    rowOrigCombo: t.rowOrigCombo ? t.rowOrigCombo.map((r) => r.slice()) : null,
    rowMeta: t.rowMeta ? t.rowMeta.map((m) => ({ ...m })) : t.rowMeta,
  };
}

/** 行变换 target <- target - scale * source（同时作用于系数行与来源组合行）。 */
function eliminate(matrixRow, comboRow, sourceRow, sourceCombo, scale) {
  if (scale.isZero()) return;
  for (let j = 0; j < matrixRow.length; j++) {
    matrixRow[j] = matrixRow[j].sub(scale.mul(sourceRow[j]));
  }
  if (comboRow && sourceCombo) {
    for (let s = 0; s < comboRow.length; s++) {
      comboRow[s] = comboRow[s].sub(scale.mul(sourceCombo[s]));
    }
  }
}

/**
 * 在 (p, k) 处做枢轴：归一化第 p 行，再消去其余所有行（含目标行）。
 * 返回新表（不修改原表）。
 */
export function pivotTableau(t, p, k) {
  if (!Number.isInteger(p) || p < 0 || p >= t.m) throw new PivotError('枢轴行号越界');
  if (!Number.isInteger(k) || k < 0 || k >= t.V) throw new PivotError('枢轴列号越界');
  const nt = cloneTableau(t);
  const pivot = nt.rows[p][k];
  if (pivot.isZero()) throw new PivotError('枢轴元素为 0，不能旋转');

  // 1) 枢轴行归一化（矩阵行与来源组合行同步）
  for (let j = 0; j < nt.rows[p].length; j++) nt.rows[p][j] = nt.rows[p][j].div(pivot);
  for (let s = 0; s < nt.Crows[p].length; s++) nt.Crows[p][s] = nt.Crows[p][s].div(pivot);
  if (nt.rowOrigCombo) {
    for (let s = 0; s < nt.rowOrigCombo[p].length; s++) nt.rowOrigCombo[p][s] = nt.rowOrigCombo[p][s].div(pivot);
  }

  // 2) 消去其余约束行
  for (let r = 0; r < nt.m; r++) {
    if (r === p) continue;
    const f = nt.rows[r][k];
    eliminate(nt.rows[r], nt.Crows[r], nt.rows[p], nt.Crows[p], f);
    if (nt.rowOrigCombo) {
      // rowOrigCombo 与 Crows 中“标准化约束来源”部分同步变换；
      // 这里直接按同一缩放更新（它的行变换与矩阵行完全一致）。
      eliminate(nt.rowOrigCombo[r], null, nt.rowOrigCombo[p], null, f);
    }
  }
  // 3) 消去目标行（Cobj 同步记录其相对阶段来源行的组合系数）
  const fo = nt.obj[k];
  eliminate(nt.obj, nt.Cobj, nt.rows[p], nt.Crows[p], fo);

  nt.basis[p] = k;
  return nt;
}

/** 删除第 r 个约束行（用于第一阶段判定为冗余后删行）。 */
export function removeConstraintRow(t, r) {
  if (r < 0 || r >= t.m) throw new PivotError('删除行号越界');
  const nt = cloneTableau(t);
  nt.rows.splice(r, 1);
  nt.Crows.splice(r, 1);
  nt.basis.splice(r, 1);
  if (nt.rowOrigCombo) nt.rowOrigCombo.splice(r, 1);
  if (nt.rowMeta) nt.rowMeta.splice(r, 1);
  nt.m -= 1;
  return nt;
}

/** 目标行系数 q_k 是否为“改善方向”。约定见文件头。 */
export function isImproving(qCoef, sense) {
  return sense === 'max' ? qCoef.isNeg() : qCoef.isPos();
}

/** 对进入列 k 做比值检验（只看正系数行）。 */
export function ratioAnalysis(t, k) {
  const positives = [];
  for (let r = 0; r < t.m; r++) {
    const a = t.rows[r][k];
    if (a.isPos()) {
      positives.push({ row: r, coeff: a, theta: t.rows[r][t.V].div(a) });
    }
  }
  if (positives.length === 0) return { positives, minTheta: null, legalRows: [] };
  let minTheta = positives[0].theta;
  for (const e of positives) if (e.theta.lt(minTheta)) minTheta = e.theta;
  const legalRows = positives.filter((e) => e.theta.eq(minTheta)).map((e) => e.row);
  return { positives, minTheta, legalRows };
}

/**
 * Bland 规则选元：
 *  进入列 = 满足改善符号的最小列号变量（列号顺序 = 变量固定编号）；
 *  离开行 = 最小比值并列时，基变量列号最小的行。
 * 返回 {kind:'optimal'} / {kind:'unbounded', col} / {kind:'pivot', col, row, ...}。
 */
export function blandChoice(t) {
  for (let k = 0; k < t.V; k++) {
    if (!isImproving(t.obj[k], t.sense)) continue;
    const ra = ratioAnalysis(t, k);
    if (ra.positives.length === 0) return { kind: 'unbounded', col: k };
    let p = ra.legalRows[0];
    for (const r of ra.legalRows) {
      if (t.basis[r] < t.basis[p]) p = r;
    }
    return { kind: 'pivot', col: k, row: p, ...ra,
      degenerate: t.rows[p][t.V].isZero(),
      tie: ra.legalRows.length > 1 };
  }
  return { kind: 'optimal' };
}

/**
 * 评估学生手选枢轴 (p,k) 的合法性与教学信息。
 * 合法性的最终判据是旋转后所有右端项仍非负（保持基可行）。
 */
export function evaluatePivot(t, p, k) {
  const result = { row: p, col: k, ok: false, reasons: [], warnings: [], ratios: null, newRhs: null };
  if (p == null || k == null) { result.reasons.push('未选择枢轴单元格'); return result; }
  if (p < 0 || p >= t.m) { result.reasons.push('枢轴行必须是约束行（不能选目标行）'); return result; }
  if (k < 0 || k >= t.V) { result.reasons.push('枢轴列号越界'); return result; }
  const pivot = t.rows[p][k];
  result.pivot = pivot;
  if (pivot.isZero()) { result.reasons.push('该单元格系数为 0，不能作为枢轴元素'); return result; }

  const ra = ratioAnalysis(t, k);
  result.ratios = ra;
  const pivotRhsNorm = t.rows[p][t.V].div(pivot);
  const newRhs = t.rows.map((row, r) => (r === p ? pivotRhsNorm : row[t.V].sub(row[k].mul(pivotRhsNorm))));
  result.newRhs = newRhs;
  const violations = newRhs.map((b, r) => ({ row: r, value: b })).filter((x) => x.value.isNeg());
  result.violations = violations;

  const basisCol = t.basis[p];
  const basisVar = t.vars[basisCol];
  const rowRhsZero = t.rows[p][t.V].isZero();
  const isZeroArtRow = basisVar && basisVar.kind === 'artificial' && rowRhsZero;
  result.specialExpel = !!isZeroArtRow && !pivot.isPos();
  result.zeroArtRow = !!isZeroArtRow;

  if (violations.length === 0) {
    result.ok = true;
    if (pivot.isPos() && !ra.legalRows.includes(p)) {
      // 理论上不会发生（可行性已保证），保留防御性提示
      result.warnings.push('该行不是最小比值行');
    }
    if (!isImproving(t.obj[k], t.sense)) {
      result.warnings.push('该列在当前目标方向下不是改善列；枢轴仍保持可行，但不会改善目标值（可用于探索分叉）');
    }
    if (result.specialExpel) {
      result.reasons.push('零值人工基行驱逐换基：该行右端为 0，枢轴元素为负也可旋转，旋转后各行右端不变（仍可行），人工变量退出基。');
    } else if (rowRhsZero) {
      result.warnings.push('枢轴行右端为 0：这是退化枢轴，换基后新基变量取值为 0。');
    }
  } else {
    for (const v of violations) {
      result.reasons.push(`旋转后第 ${v.row + 1} 行右端将变为 ${fmt(v.value)} < 0，对应基变量取负值，破坏可行性`);
    }
    if (pivot.isNeg() && !isZeroArtRow) {
      result.reasons.push('枢轴元素为负且枢轴行右端为正：归一化后该行基变量为负，非法');
    }
    if (pivot.isPos() && ra.legalRows.length && !ra.legalRows.includes(p)) {
      const mine = t.rows[p][t.V].div(pivot);
      result.reasons.push(`比值检验：第 ${p + 1} 行 θ=${fmt(mine)}，大于最小比值 θ*=${fmt(ra.minTheta)}（第 ${ra.legalRows.map((r) => r + 1).join('、')} 行），不能选此行`);
    }
  }
  return result;
}

export function fmt(f) {
  if (f == null) return '';
  if (!(f instanceof F)) f = F.from(f);
  return f.toString().replace(/^-/, '−');
}

/** 仍以人工变量为基、且基值为 0 的行（第一阶段收尾的关键判定对象）。 */
export function zeroArtificialRows(t) {
  const out = [];
  for (let r = 0; r < t.m; r++) {
    const bv = t.vars[t.basis[r]];
    if (bv && bv.kind === 'artificial' && t.rows[r][t.V].isZero()) out.push(r);
  }
  return out;
}

/** 当前表中“非人工”列（决策 + 松弛 + 剩余）的列号。 */
export function structuralColumns(t) {
  return t.vars.map((v, col) => ({ v, col })).filter(({ v }) => v.kind !== 'artificial').map(({ col }) => col);
}

/** 行 r 在结构列上是否全为 0（冗余行判据）。 */
export function rowStructuralAllZero(t, r) {
  return structuralColumns(t).every((k) => t.rows[r][k].isZero());
}

/** 取出当前基可行解中各决策变量的值（按原问题 x_1..x_n 编号）。 */
export function decisionValues(t, n) {
  const x = new Array(n).fill(F.zero());
  t.vars.forEach((v, col) => {
    if (v.kind === 'decision' && Number.isInteger(v.origVar)) {
      const br = t.basis.indexOf(col);
      x[v.origVar] = br >= 0 ? t.rows[br][t.V] : F.zero();
    }
  });
  return x;
}

/** 生成无界射线的增强空间方向向量（长度 V）与起点基值。 */
export function rayDirection(t, k) {
  const d = new Array(t.V).fill(F.zero());
  d[k] = F.ONE;
  for (let r = 0; r < t.m; r++) {
    d[t.basis[r]] = t.rows[r][k].neg();
  }
  return d;
}

/** 表格当前基可行解（每个变量列的取值）。 */
export function currentValues(t) {
  const val = new Array(t.V).fill(F.zero());
  for (let r = 0; r < t.m; r++) val[t.basis[r]] = t.rows[r][t.V];
  return val;
}
