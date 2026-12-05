// 问题输入解析与标准化（第一阶段之前的全部结构构建）。
//
// 约定（教学台统一口径）：
//  - 决策变量 x_1..x_n 全部非负；n <= 8，约束数 m <= 12。
//  - 目标 sense: 'max' | 'min'，目标系数 c_j 为有理数。
//  - 每条约束方向 op ∈ {'<=','>=','='}，右端 b 为有理数。
//  - 标准化时若 b < 0：整条约束两边乘 -1，系数与右端同时变号，
//    方向同时反转（<= ↔ >=，= 不变）。这是题目明确要求保留的区别。
//  - 对 b >= 0 的标准化方向：
//      <= 引入松弛变量 s_i（系数 +1），作为初始基；
//      >= 引入剩余变量 t_i（系数 -1）并引入人工变量 a_i（系数 +1），a_i 为初始基；
//      =  只引入人工变量 a_i（系数 +1），a_i 为初始基。
//  - 每个标准化行都保留 orig* 与 flipped 标记以及原约束序号，
//    供“原问题映射”、矛盾证书和行来源标签使用。

import { F, parseRationalOrZero } from './fraction.mjs';

export const MAX_VARS = 8;
export const MAX_CONSTRAINTS = 12;
export const OPS = ['<=', '>=', '='];

const SUBS = ['₀', '₁', '₂', '₃', '₄', '₅', '₆', '₇', '₈', '₉', '₁₀', '₁₁', '₁₂'];
export function sub(n) { return SUBS[n] ?? `_${n}`; }
export const xName = (j) => `x${sub(j + 1)}`;
export const sName = (i) => `s${sub(i + 1)}`;   // 松弛
export const tName = (i) => `t${sub(i + 1)}`;   // 剩余（surplus）
export const aName = (i) => `a${sub(i + 1)}`;   // 人工

export class InputError extends Error {}

/**
 * 把学生输入的普通对象（系数可以是字符串/数字/F）解析成精确的 InputProblem。
 * 输入形状：
 * { sense?: 'max'|'min', c: Array<string|number|F>,
 *   constraints: Array<{ a: Array<...>, op: string, b: string|number|F }> }
 */
export function parseProblem(raw) {
  if (!raw || typeof raw !== 'object') throw new InputError('题目数据为空');
  const sense = raw.sense === 'min' ? 'min' : 'max';
  // 兼容公开材料 fixtures/sample.json 使用的 objective 字段
  const cRaw = Array.isArray(raw.c) ? raw.c : Array.isArray(raw.objective) ? raw.objective : [];
  const n = raw.nVars ?? cRaw.length;
  if (!Number.isInteger(n) || n < 1 || n > MAX_VARS) {
    throw new InputError(`决策变量数必须在 1..${MAX_VARS} 之间（当前 ${n}）`);
  }
  if (cRaw.length !== n) {
    // 允许 c 比 n 短（空缺按 0），但不允许超长
    if (cRaw.length > n) throw new InputError(`目标系数有 ${cRaw.length} 个，超过变量数 ${n}`);
  }
  const c = [];
  for (let j = 0; j < n; j++) {
    try { c.push(cRaw[j] === undefined ? F.zero() : F.from(cRaw[j])); }
    catch (e) { throw new InputError(`目标系数 x${j + 1}：${e.message}`); }
  }

  const consRaw = Array.isArray(raw.constraints) ? raw.constraints : [];
  const m = consRaw.length;
  if (m < 1 || m > MAX_CONSTRAINTS) {
    throw new InputError(`约束数必须在 1..${MAX_CONSTRAINTS} 之间（当前 ${m}）`);
  }
  const constraints = consRaw.map((cr, i) => {
    if (!cr || typeof cr !== 'object') throw new InputError(`第 ${i + 1} 条约束不是有效对象`);
    const op = String(cr.op ?? '').trim();
    if (!OPS.includes(op)) throw new InputError(`第 ${i + 1} 条约束方向必须是 <=、>= 或 =（当前 “${cr.op}”）`);
    const aRaw = Array.isArray(cr.a) ? cr.a : [];
    if (aRaw.length > n) throw new InputError(`约束 ${i + 1} 的系数有 ${aRaw.length} 个，超过变量数 ${n}`);
    const a = [];
    for (let j = 0; j < n; j++) {
      try { a.push(aRaw[j] === undefined || aRaw[j] === '' ? F.zero() : F.from(aRaw[j])); }
      catch (e) { throw new InputError(`约束 ${i + 1} 中 x${j + 1} 的系数：${e.message}`); }
    }
    let b;
    try { b = parseRationalOrZero(cr.b); }
    catch (e) { throw new InputError(`约束 ${i + 1} 右端项：${e.message}`); }
    return { index: i, a, op, b };
  });

  return { n, m, sense, c, constraints };
}

/**
 * 标准化：生成列定义、每条约束的标准化行、以及教学事件日志。
 * 返回 StandardModel。
 */
export function standardize(input) {
  // 既接受原始输入对象，也接受 parseProblem 的产物（后者幂等）
  const p = parseProblem(input);
  const { n, m, sense, c, constraints } = p;

  // ---- 列定义：决策变量 → 各约束的松弛/剩余 → 各约束的人工变量 ----
  const vars = [];
  for (let j = 0; j < n; j++) {
    vars.push({ col: vars.length, id: `x${j + 1}`, name: xName(j), kind: 'decision', origVar: j });
  }
  /** 每条约束新增的结构变量（松弛或剩余） */
  const addedByConstraint = new Array(m).fill(null);
  for (let i = 0; i < m; i++) {
    const con = constraints[i];
    // 先按右端符号确定是否反转；方向用“原始方向”判定新增变量类型，
    // 反转后的方向在下面 flip 分支里重新计算。
    const flipped = con.b.isNeg();
    const normOp = flipped ? flipOp(con.op) : con.op;
    if (normOp === '<=') {
      const v = { col: vars.length, id: `s${i + 1}`, name: sName(i), kind: 'slack', constraintIndex: i };
      vars.push(v);
      addedByConstraint[i] = { var: v, coeff: F.ONE, kind: 'slack' };
    } else if (normOp === '>=') {
      const v = { col: vars.length, id: `t${i + 1}`, name: tName(i), kind: 'surplus', constraintIndex: i };
      vars.push(v);
      addedByConstraint[i] = { var: v, coeff: F.ONE.neg(), kind: 'surplus' };
    }
    // '=' 不新增松弛/剩余
  }
  /** 每条 >= 或 = 约束配一个人工变量（列排在所有结构变量之后） */
  const artByConstraint = new Array(m).fill(null);
  for (let i = 0; i < m; i++) {
    const con = constraints[i];
    const flipped = con.b.isNeg();
    const normOp = flipped ? flipOp(con.op) : con.op;
    if (normOp === '>=' || normOp === '=') {
      const v = { col: vars.length, id: `a${i + 1}`, name: aName(i), kind: 'artificial', constraintIndex: i };
      vars.push(v);
      artByConstraint[i] = v;
    }
  }

  const V = vars.length;
  const W = V + 1; // 最后一列是右端 b

  // ---- 逐行构造标准化约束行（第一阶段初始矩阵的约束行）----
  const rows = constraints.map((con, i) => {
    const flipped = con.b.isNeg();
    const normOp = flipped ? flipOp(con.op) : con.op;
    const sign = flipped ? F.ONE.neg() : F.ONE;
    const normA = con.a.map((ai) => ai.mul(sign));
    const normB = con.b.mul(sign); // b<0 时取反后必 >=0
    const row = new Array(W).fill(F.zero());
    for (let j = 0; j < n; j++) row[j] = normA[j];
    const added = addedByConstraint[i];
    if (added) row[added.var.col] = added.coeff;
    const art = artByConstraint[i];
    if (art) row[art.col] = F.ONE;
    row[V] = normB;

    // 初始基必须是单位列：<= 行用松弛变量（+1）；>= / = 行用人工变量（+1）。
    // 注意 >= 行的剩余变量系数是 -1，不能作为初始基。
    const baseCol = normOp === '<=' ? added.var.col : art.col;
    const baseKind = normOp === '<=' ? 'slack' : 'artificial';
    return {
      index: i,
      origA: con.a.slice(),
      origOp: con.op,
      origB: con.b,
      flipped,
      normA,
      normOp,
      normB,
      added: added ? { col: added.var.col, id: added.var.id, name: added.var.name, kind: added.kind, coeff: added.coeff } : null,
      artCol: art ? art.col : null,
      artId: art ? art.id : null,
      artName: art ? art.name : null,
      row,
      baseCol,
      baseKind,
    };
  });

  // ---- 教学事件日志（标准化逐步说明）----
  const events = [];
  events.push({
    kind: 'assume',
    text: `决策变量 ${n} 个（${Array.from({ length: n }, (_, j) => xName(j)).join('、')}）均取非负；共 ${m} 条约束。目标为${sense === 'max' ? '最大化' : '最小化'} z = ${formatObjective(c, n)}。`,
  });
  for (const r of rows) {
    const origEq = `${formatLinear(r.origA, 0, r.index)} ${r.origOp} ${fmtF(r.origB)}`;
    if (r.flipped) {
      events.push({
        kind: 'flip',
        constraintIndex: r.index,
        text: `约束 ${r.index + 1}：原行 ${origEq}。右端 b=${fmtF(r.origB)} < 0，两边同乘 −1：所有系数与右端变号，方向 ${r.origOp} 反转为 ${r.normOp}，得到 ${formatNormEquation(r)}。`,
      });
    } else if (r.origB.isZero()) {
      events.push({
        kind: 'zero-rhs',
        constraintIndex: r.index,
        text: `约束 ${r.index + 1}：右端为 0，不做符号反转（${origEq}），按方向 ${r.normOp} 处理。`,
      });
    } else {
      events.push({
        kind: 'keep',
        constraintIndex: r.index,
        text: `约束 ${r.index + 1}：右端 b=${fmtF(r.origB)} ≥ 0，保持方向不变：${origEq}。`,
      });
    }
    if (r.added) {
      const av = r.added;
      if (av.kind === 'slack') {
        events.push({
          kind: 'slack', constraintIndex: r.index,
          text: `约束 ${r.index + 1} 为 ${r.normOp} 且右端非负：引入松弛变量 ${av.name} ≥ 0（系数 +1），等式化为 ${formatNormEquation(r)}；${av.name} 作为该行初始基变量，初值 ${fmtF(r.normB)}。`,
        });
      } else {
        events.push({
          kind: 'surplus', constraintIndex: r.index,
          text: `约束 ${r.index + 1} 为 ${r.normOp}：引入剩余变量 ${av.name} ≥ 0（系数 −1，即减去剩余）。`,
        });
      }
    }
    if (r.artCol !== null) {
      events.push({
        kind: 'artificial', constraintIndex: r.index,
        text: `约束 ${r.index + 1} 还需引入人工变量 ${r.artName} ≥ 0（系数 +1）以获得单位基；第一阶段令 w = 所有人工变量之和并最小化 w。该人工变量初始值 = ${fmtF(r.normB)}。`,
      });
    }
  }
  const artCount = artByConstraint.filter(Boolean).length;
  events.push({
    kind: 'basis',
    text: artCount === 0
      ? '所有约束均为非负右端的 ≤ 型：松弛变量已构成单位初始基，第一阶段 w=0 平凡成立，可直接恢复原目标进入第二阶段。'
      : `初始基由 ${rows.map((r) => vars[r.baseCol].name).join('、')} 组成；共 ${artCount} 个人工变量。下一步对第一阶段目标行做基 canonical 化（消去基变量在目标行中的系数）。`,
  });

  return {
    input: p,
    n, m, sense, c,
    vars,
    V, W,
    rows,
    events,
    artCols: rows.filter((r) => r.artCol !== null).map((r) => r.artCol),
    structuralCols: vars.map((v, col) => ({ v, col })).filter(({ v }) => v.kind !== 'artificial').map(({ col }) => col),
  };
}

export function flipOp(op) {
  if (op === '<=') return '>=';
  if (op === '>=') return '<=';
  return '=';
}

/** 第一阶段原始目标行：w − Σ a_i = 0（q 在人工列上为 −1，右端 0）。 */
export function buildPhaseIRawObjective(std) {
  const row = new Array(std.W).fill(F.zero());
  for (const col of std.artCols) row[col] = F.ONE.neg();
  row[std.V] = F.zero();
  return row;
}

/** 第二阶段恢复的原目标原始行（结构列版本）：z − Σ c_j x_j = 0。 */
export function buildPhaseIIRawObjective(std, structuralVarCols) {
  // structuralVarCols: 第二阶段列顺序对应的“旧列号”数组（决策+松弛+剩余）
  const W2 = structuralVarCols.length + 1;
  const row = new Array(W2).fill(F.zero());
  structuralVarCols.forEach((oldCol, newCol) => {
    const v = std.vars[oldCol];
    if (v.kind === 'decision') row[newCol] = std.c[v.origVar].neg(); // z - c·x = 0
  });
  row[structuralVarCols.length] = F.zero();
  return row;
}

// ---------- 显示/表达式辅助 ----------

export function fmtF(f) {
  if (f == null) return '0';
  if (!(f instanceof F)) f = F.from(f);
  return f.toString().replace(/^-/, '−');
}

export function formatLinear(a, n, firstIndex = 0) {
  const parts = [];
  for (let j = 0; j < n; j++) {
    const coef = a[j] instanceof F ? a[j] : F.from(a[j]);
    if (coef.isZero()) continue;
    const name = xName(j);
    const abs = coef.abs();
    const coefStr = abs.d === 1n ? abs.n.toString() : `${abs.n}/${abs.d}`;
    const body = abs.eq(F.ONE) ? name : `${coefStr}·${name}`;
    if (parts.length === 0) parts.push((coef.isNeg() ? '−' : '') + body);
    else parts.push((coef.isNeg() ? '− ' : '+ ') + body);
  }
  return parts.length ? parts.join(' ') : '0';
}

export function formatObjective(c, n) {
  return formatLinear(c, n);
}

/** 标准化后行的完整等式（含新增变量），用于事件文本。 */
export function formatNormEquation(r) {
  const parts = [];
  const pushTerm = (coef, name) => {
    if (coef.isZero()) return;
    const abs = coef.abs();
    const coefStr = abs.d === 1n ? abs.n.toString() : `${abs.n}/${abs.d}`;
    const body = abs.eq(F.ONE) ? name : `${coefStr}·${name}`;
    if (parts.length === 0) parts.push((coef.isNeg() ? '−' : '') + body);
    else parts.push((coef.isNeg() ? '− ' : '+ ') + body);
  };
  for (let j = 0; j < r.normA.length; j++) pushTerm(r.normA[j], xName(j));
  if (r.added) pushTerm(r.added.coeff, r.added.name);
  if (r.artCol !== null) pushTerm(F.ONE, r.artName);
  const lhs = parts.length ? parts.join(' ') : '0';
  return `${lhs} = ${fmtF(r.normB)}`;
}

/** 把普通输入对象序列化为可放进案例库的纯 JSON（F → 字符串）。 */
export function problemToJSON(p) {
  return {
    sense: p.sense,
    c: p.c.map((f) => f.toString()),
    constraints: p.constraints.map((c) => ({
      a: c.a.map((f) => f.toString()),
      op: c.op,
      b: c.b.toString(),
    })),
  };
}
