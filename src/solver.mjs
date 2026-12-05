// 教学台会话与状态机：
//  - 创建题目 → 标准化 → 第一阶段初始表（目标行已对初始基 canonical 化）
//  - 历史是一棵树：每个节点保存不可变表快照；回到任意历史节点后再枢轴即长出新分支
//  - 自动演示走 Bland；第一阶段结束后对“零值人工基行”做
//    “冗余删行 / 非零元换基驱逐”的二分判定（绝不直接删行）
//  - 第一阶段 w=0 且无人工基后，恢复原目标并 canonical 化进入第二阶段
//  - 分别产出 不可行矛盾证书 / 无界射线方向 / 最优解代回检验

import { F } from './fraction.mjs';
import {
  parseProblem, standardize, buildPhaseIRawObjective, buildPhaseIIRawObjective,
  fmtF, xName,
} from './model.mjs';
import {
  cloneTableau, pivotTableau, removeConstraintRow,
  blandChoice, evaluatePivot, ratioAnalysis,
  zeroArtificialRows, rowStructuralAllZero, structuralColumns,
  decisionValues, rayDirection, currentValues, isImproving, fmt,
} from './tableau.mjs';

const Z = F.zero();
const O = F.ONE;

let SESSION_SEQ = 0;

// ---------------------------------------------------------------- 建表

/** 构造第一阶段初始表：矩阵行为 m 条标准化约束 + w 目标行；来源组合矩阵 C 恒等起步。 */
export function createPhaseITableau(std) {
  const m = std.m;
  const V = std.V;
  const rows = std.rows.map((r) => r.row.slice());
  const obj = buildPhaseIRawObjective(std);
  const sourceCount = m + 1; // 来源 0 = 第一阶段原始目标行 O_I；来源 1..m = 标准化约束行
  const Crows = rows.map((_, r) => {
    const c = new Array(sourceCount).fill(Z);
    c[r + 1] = O;
    return c;
  });
  const Cobj = new Array(sourceCount).fill(Z);
  Cobj[0] = O;

  const t = {
    stage: 'phase1',
    sense: 'min',          // 第一阶段目标 w = Σ 人工变量，最小化
    objName: 'w',
    vars: std.vars,
    m, V,
    rows, obj,
    basis: std.rows.map((r) => r.baseCol),
    Crows, Cobj,
    rowOrigCombo: std.rows.map((_, i) => {
      const c = new Array(m).fill(Z);
      c[i] = O; // 每行当前就是第 i 条标准化约束
      return c;
    }),
    rowMeta: std.rows.map((r) => ({
      origIndex: r.index, flipped: r.flipped, origOp: r.origOp, normOp: r.normOp, normB: r.normB,
    })),
  };

  // 对初始基做目标行 canonical 化：消去目标行在各基列上的系数。
  // 基列在约束行中是单位向量，直接用行消去；C 同步更新，保持来源恒等式。
  for (let r = 0; r < m; r++) {
    const bc = t.basis[r];
    const factor = t.obj[bc];
    if (!factor.isZero()) {
      for (let j = 0; j < t.obj.length; j++) t.obj[j] = t.obj[j].sub(factor.mul(t.rows[r][j]));
      for (let s = 0; s < t.Cobj.length; s++) t.Cobj[s] = t.Cobj[s].sub(factor.mul(t.Crows[r][s]));
    }
  }
  return t;
}

/** 第二阶段目标恢复：丢弃人工列，携行当前规范约束行与基身份，换回原目标 z 并 canonical 化。 */
export function restorePhaseII(phase1Node, session) {
  const std = session.std;
  const t1 = phase1Node.tableau;
  const oldStructCols = structuralColumns(t1); // 第一阶段列号中的结构列（有序）
  const oldToNew = new Map();
  const newVars = oldStructCols.map((oldCol, nc) => {
    oldToNew.set(oldCol, nc);
    const v = { ...t1.vars[oldCol], col: nc };
    return v;
  });
  const V2 = newVars.length;
  const W2 = V2 + 1;

  const rows = t1.rows.map((r) => {
    const nr = new Array(W2).fill(Z);
    oldStructCols.forEach((oc, nc) => { nr[nc] = r[oc]; });
    nr[V2] = r[t1.V];
    return nr;
  });
  const basis = t1.basis.map((bc) => {
    if (!oldToNew.has(bc)) {
      throw new Error('第二阶段恢复失败：存在人工变量仍在基内，请先完成人工变量退出/冗余行处理');
    }
    return oldToNew.get(bc);
  });

  const m = t1.m;
  const rawObj = buildPhaseIIRawObjective(std, oldStructCols);
  const sourceCount = m + 1; // 来源 0 = 恢复的原目标原始行；1..m = 携行的当前约束行
  const Crows = rows.map((_, r) => {
    const c = new Array(sourceCount).fill(Z);
    c[r + 1] = O;
    return c;
  });
  const Cobj = new Array(sourceCount).fill(Z);
  Cobj[0] = O;

  const t2 = {
    stage: 'phase2',
    sense: session.input.sense,
    objName: 'z',
    vars: newVars,
    m, V: V2,
    rows, obj: rawObj,
    basis,
    Crows, Cobj,
    rowOrigCombo: t1.rowOrigCombo.map((r) => r.slice()), // 仍映射回最初的标准化约束
    rowMeta: t1.rowMeta.map((x) => ({ ...x })),
    recovery: { canonSteps: [] },
  };

  // 原目标行对当前基 canonical 化（消去基变量的目标系数）
  for (let r = 0; r < m; r++) {
    const bc = basis[r];
    const factor = t2.obj[bc];
    if (!factor.isZero()) {
      t2.recovery.canonSteps.push({
        row: r, basicName: newVars[bc].name, factor: factor.toString(),
      });
      for (let j = 0; j < t2.obj.length; j++) t2.obj[j] = t2.obj[j].sub(factor.mul(t2.rows[r][j]));
      for (let s = 0; s < t2.Cobj.length; s++) t2.Cobj[s] = t2.Cobj[s].sub(factor.mul(t2.Crows[r][s]));
    }
  }
  return t2;
}

// ---------------------------------------------------------------- 会话与历史树

export function createSession(rawInput) {
  const input = parseProblem(rawInput);
  const std = standardize(input);
  const t0 = createPhaseITableau(std);
  const session = {
    id: ++SESSION_SEQ,
    input, std,
    nodes: new Map(),
    rootId: null,
    currentId: null,
    lastNodeId: null,
    nodeSeq: 0,
    branchSeq: 0,
    auto: false,
  };
  const root = addNode(session, null, t0, {
    stage: 'phase1',
    kind: 'init',
    branch: '主线',
    label: '初始第一阶段表',
    title: '标准化完成，建立第一阶段表（目标 w = 人工变量之和，最小化）',
    action: { type: 'init-phase1' },
  });
  session.rootId = root.id;
  session.currentId = root.id;
  return session;
}

export function addNode(session, parent, tableau, spec) {
  const id = `s${session.id}-n${++session.nodeSeq}`;
  let branch = spec.branch;
  if (!branch) {
    if (!parent) branch = '主线';
    else if (parent.children.length === 0) branch = parent.branch;
    else {
      session.branchSeq += 1;
      branch = `分叉 ${session.branchSeq}`;
    }
  }
  const node = {
    id,
    parentId: parent ? parent.id : null,
    children: [],
    branch,
    depth: parent ? parent.depth + 1 : 0,
    stage: spec.stage ?? tableau.stage,
    kind: spec.kind ?? 'pivot',
    label: spec.label ?? '步骤',
    title: spec.title ?? spec.label ?? '',
    action: spec.action ?? null,
    tableau,
    outcome: null,
    createdAt: Date.now(),
  };
  session.nodes.set(id, node);
  if (parent) parent.children.push(id);
  session.lastNodeId = id;
  return node;
}

/** 学生在收尾面板显式确认删除某个“全零结构行”的冗余行。 */
export function applyRemoveRow(session, nodeId, r) {
  const node = getNode(session, nodeId);
  const t = node.tableau;
  if (!zeroArtificialRows(t).includes(r)) {
    return { ok: false, error: `第 ${r + 1} 行的基变量不是零值人工变量，不能按冗余行删除` };
  }
  if (!rowStructuralAllZero(t, r)) {
    return { ok: false, error: `第 ${r + 1} 行在非人工列上存在非零系数，应先换基驱逐人工变量，不能删行` };
  }
  const child = createRemoveRowNode(session, node, r);
  return { ok: true, node: child };
}

export function getNode(session, id) { return session.nodes.get(id ?? session.currentId); }
export function currentNode(session) { return getNode(session, session.currentId); }

export function gotoNode(session, id) {
  if (!session.nodes.has(id)) throw new Error('历史节点不存在');
  session.currentId = id;
  return currentNode(session);
}

export function undo(session) {
  const cur = currentNode(session);
  if (!cur || !cur.parentId) return null;
  return gotoNode(session, cur.parentId);
}

/** 从当前节点（或指定节点）执行一次学生手选枢轴。 */
export function applyManualPivot(session, nodeId, p, k) {
  const node = getNode(session, nodeId);
  if (!node) throw new Error('当前没有历史表');
  const t = node.tableau;
  const ev = evaluatePivot(t, p, k);
  if (!ev.ok) return { ok: false, evaluation: ev };
  const nt = pivotTableau(t, p, k);
  const enteringName = t.vars[k].name;
  const leavingName = t.vars[t.basis[p]].name;
  const special = ev.specialExpel;
  const action = {
    type: 'pivot',
    via: special ? 'expel-manual' : 'manual',
    row: p, col: k,
    pivot: ev.pivot.toString(),
    enteringName, leavingName,
    specialExpel: special,
    degenerate: t.rows[p][t.V].isZero(),
    ratios: ev.ratios ? ev.ratios.positives.map((e) => ({ row: e.row, theta: e.theta.toString(), coeff: e.coeff.toString() })) : [],
    minTheta: ev.ratios?.minTheta?.toString() ?? null,
    legalRows: ev.ratios?.legalRows ?? [],
    improving: isImproving(t.obj[k], t.sense),
  };
  const child = addNode(session, node, nt, {
    stage: nt.stage,
    kind: 'pivot',
    label: `枢轴 ${leavingName}→${enteringName}（行${p + 1}列${k + 1}）`,
    title: special
      ? `人工驱逐换基：第 ${p + 1} 行零值人工基 ${leavingName} 出基，${enteringName} 入基（枢轴 ${fmt(ev.pivot)}）`
      : `手动枢轴：第 ${p + 1} 行、${enteringName} 列，枢轴元素 ${fmt(ev.pivot)}；${leavingName} 出基，${enteringName} 入基`,
    action,
  });
  session.currentId = child.id;
  return { ok: true, node: child, evaluation: ev };
}

/** 执行一个 Bland 枢轴（单步演示用）。 */
export function applyBlandPivot(session, nodeId) {
  const node = getNode(session, nodeId);
  const t = node.tableau;
  const ch = blandChoice(t);
  if (ch.kind !== 'pivot') return { ok: false, choice: ch };
  const nt = pivotTableau(t, ch.row, ch.col);
  const enteringName = t.vars[ch.col].name;
  const leavingName = t.vars[t.basis[ch.row]].name;
  const action = {
    type: 'pivot', via: 'bland',
    row: ch.row, col: ch.col,
    pivot: t.rows[ch.row][ch.col].toString(),
    enteringName, leavingName,
    degenerate: ch.degenerate, tie: ch.tie,
    minTheta: ch.minTheta.toString(),
    tiedRows: ch.legalRows,
  };
  const child = addNode(session, node, nt, {
    stage: nt.stage, kind: 'pivot',
    label: `Bland ${leavingName}→${enteringName}`,
    title: `Bland 选元：最小下标改善列 ${enteringName} 入基；最小比值 θ*=${fmt(ch.minTheta)}${ch.tie ? `（${ch.legalRows.length} 行并列，按基变量最小下标选第 ${ch.row + 1} 行）` : ''}；${leavingName} 出基${ch.degenerate ? '（退化枢轴，出基值为 0）' : ''}`,
    action,
  });
  session.currentId = child.id;
  return { ok: true, node: child, choice: ch };
}

function createRemoveRowNode(session, parent, r, detail) {
  const t = parent.tableau;
  const combo = t.rowOrigCombo[r].map((f) => f.toString());
  const nt = removeConstraintRow(t, r);
  const meta = t.rowMeta[r];
  const cert = buildRedundancyCert(session, parent, r, combo);
  const action = { type: 'remove-row', row: r, origIndex: meta.origIndex, combo, cert };
  const child = addNode(session, parent, nt, {
    stage: 'phase1', kind: 'remove-row',
    label: `删除冗余行 ${r + 1}（原约束 ${meta.origIndex + 1}）`,
    title: `第 ${r + 1} 行在全部非人工列上系数为 0，是标准化约束行的线性组合（冗余/派生约束），凭证书删除该行，不影响原问题可行域`,
    action,
  });
  session.currentId = child.id;
  return child;
}

function createPhaseIINode(session, parent) {
  const t2 = restorePhaseII(parent, session);
  const names = t2.vars.map((v) => v.name);
  const child = addNode(session, parent, t2, {
    stage: 'phase2', kind: 'phase2-restore',
    label: '恢复原目标 z → 第二阶段',
    title: '第一阶段结束（w*=0，人工变量均已退出基或冗余行已删）：移除人工列，用原目标系数重建目标行并消去基变量，进入第二阶段',
    action: { type: 'phase2-restore', canonSteps: t2.recovery.canonSteps, varNames: names },
  });
  session.currentId = child.id;
  return child;
}

/**
 * 自动演示推进一步（Bland + 第一阶段收尾判定）。
 * 返回 { done, outcome?, node? }；未结束时新建并返回下一节点。
 */
export function autoAdvance(session, nodeId = session.currentId) {
  const node = getNode(session, nodeId);
  const t = node.tableau;

  if (t.stage === 'phase1') {
    const ch = blandChoice(t);
    if (ch.kind === 'pivot') {
      const res = applyBlandPivot(session, node.id);
      return { done: false, node: res.node };
    }
    if (ch.kind === 'unbounded') {
      // 第一阶段目标 w 有下界 0，正常不会发生；保留防御
      node.outcome = { kind: 'phase1-unbounded', col: ch.col };
      return { done: true, outcome: node.outcome };
    }
    // 符号检验已最优
    const w = t.obj[t.V];
    if (w.isPos()) {
      node.outcome = { kind: 'infeasible', certificate: buildInfeasibilityCert(session, node) };
      return { done: true, outcome: node.outcome };
    }
    const zr = zeroArtificialRows(t);
    if (zr.length > 0) {
      const r = zr[0];
      if (rowStructuralAllZero(t, r)) {
        const child = createRemoveRowNode(session, node, r);
        return { done: false, node: child };
      }
      const nz = structuralColumns(t).filter((k) => !t.rows[r][k].isZero());
      const k = nz[0]; // 确定性：最小下标非零结构元
      const ev = evaluatePivot(t, r, k);
      if (!ev.ok) {
        node.outcome = { kind: 'error', message: '人工驱逐换基评估失败：' + ev.reasons.join('；') };
        return { done: true, outcome: node.outcome };
      }
      const nt = pivotTableau(t, r, k);
      const enteringName = t.vars[k].name;
      const leavingName = t.vars[t.basis[r]].name;
      const action = {
        type: 'pivot', via: 'expel-auto', row: r, col: k,
        pivot: ev.pivot.toString(), enteringName, leavingName, specialExpel: true,
        degenerate: true,
      };
      const child = addNode(session, node, nt, {
        stage: 'phase1', kind: 'pivot',
        label: `人工驱逐 ${leavingName}→${enteringName}`,
        title: `零值人工基行第 ${r + 1} 行存在非零结构系数：取最小下标非零元 ${fmt(ev.pivot)}（${enteringName} 列）换基，使 ${leavingName} 退出基；该行右端为 0，旋转后仍可行`,
        action,
      });
      session.currentId = child.id;
      return { done: false, node: child };
    }
    // w=0 且无人工基 → 恢复第二阶段
    const child = createPhaseIINode(session, node);
    return { done: false, node: child };
  }

  // phase2
  const ch = blandChoice(t);
  if (ch.kind === 'optimal') {
    node.outcome = { kind: 'optimal', solution: buildSolution(session, node) };
    return { done: true, outcome: node.outcome };
  }
  if (ch.kind === 'unbounded') {
    node.outcome = { kind: 'unbounded', certificate: buildUnboundedCert(session, node, ch.col) };
    return { done: true, outcome: node.outcome };
  }
  const res = applyBlandPivot(session, node.id);
  return { done: false, node: res.node };
}

/** 从某节点一路自动到终止（测试与“自动演示”同步模式用）。 */
export function runAuto(session, startId = session.currentId, maxSteps = 400) {
  gotoNode(session, startId);
  const path = [currentNode(session)];
  for (let i = 0; i < maxSteps; i++) {
    const res = autoAdvance(session, session.currentId);
    if (res.done) return { outcome: res.outcome, path, steps: path.length - 1 };
    path.push(res.node);
  }
  throw new Error(`自动演示超过 ${maxSteps} 步上限（可能出现循环，请检查 Bland/退化处理）`);
}

// ---------------------------------------------------------------- 状态描述（UI 用）

export function describeState(session, node) {
  const t = node.tableau;
  const base = { stage: t.stage, bland: blandChoice(t) };
  if (t.stage === 'phase1') {
    const w = t.obj[t.V];
    const zr = zeroArtificialRows(t).map((r) => {
      const nz = structuralColumns(t).filter((k) => !t.rows[r][k].isZero());
      return {
        row: r,
        basicName: t.vars[t.basis[r]].name,
        rhs: t.rows[r][t.V].toString(),
        allStructZero: nz.length === 0,
        nonzero: nz.map((k) => ({ col: k, name: t.vars[k].name, value: t.rows[r][k].toString() })),
        combo: t.rowOrigCombo[r].map((f) => f.toString()),
      };
    });
    const optimal = base.bland.kind === 'optimal';
    return {
      ...base,
      w,
      wText: fmt(w),
      zeroArt: zr,
      phase1Optimal: optimal,
      infeasibleNow: optimal && w.isPos(),
      readyForPhase2: w.isZero() && zr.length === 0,
      certificate: optimal && w.isPos() ? buildInfeasibilityCert(session, node) : null,
    };
  }
  const sol = base.bland.kind === 'optimal' ? buildSolution(session, node) : null;
  const unb = base.bland.kind === 'unbounded' ? buildUnboundedCert(session, node, base.bland.col) : null;
  return { ...base, solution: sol, unbounded: unb };
}

// ---------------------------------------------------------------- 证书与解

/** 冗余证书：被删/待删行 = Σ combo_i · 原始标准化约束行，结构部分组合为 0=0。 */
export function buildRedundancyCert(session, node, r, comboOverride) {
  const std = session.std;
  const t = node.tableau;
  const combo = (comboOverride ? comboOverride.map((s) => F.from(s)) : t.rowOrigCombo[r].slice());
  const terms = [];
  combo.forEach((lam, i) => {
    if (!lam.isZero()) {
      terms.push({
        origIndex: i,
        lambda: lam.toString(),
        lambdaText: fmt(lam),
        original: std.input.constraints[i],
        stdRow: std.rows[i],
      });
    }
  });
  // 验证组合的结构行 + 右端确实为零（当前行结构全零时必然）
  const check = new Array(std.W).fill(Z);
  combo.forEach((lam, i) => {
    for (let j = 0; j < std.W; j++) check[j] = check[j].add(lam.mul(std.rows[i].row[j]));
  });
  return {
    row: r,
    terms,
    combinedVector: check.map((f) => f.toString()),
    structuralZero: std.structuralCols.every((c) => check[c].isZero()),
    rhsZero: check[std.V].isZero(),
    conclusion: '该行（含右端）是各标准化约束行的线性组合且组合结果为零行：对应约束在等式组中线性相关，属于冗余/派生约束，删除该行不改变原问题可行域。',
  };
}

/**
 * 不可行证书（第一阶段最优 w* > 0）：
 * 目标行的来源组合给出 λ，当前目标行在所有非人工列上的系数 q 全部 ≤ 0
 * （最优符号条件），而这些列对应的变量（x、松弛、剩余）全部 ≥ 0，
 * 故组合方程 Σ q_j v_j = w* > 0 左边 ≤ 0，矛盾。
 */
export function buildInfeasibilityCert(session, node) {
  const std = session.std;
  const t = node.tableau;
  const m0 = std.m;
  const lambda = [];
  for (let i = 0; i < m0; i++) lambda.push(t.Cobj[i + 1] ?? Z);
  const wstar = t.obj[t.V];

  const qTerms = std.structuralCols.map((col) => ({
    col,
    name: t.vars[col]?.name ?? std.vars[col].name,
    kind: t.vars[col]?.kind ?? std.vars[col].kind,
    q: t.obj[col],
    qText: fmt(t.obj[col]),
  }));
  const allNonPositive = qTerms.every((e) => e.q.le(Z));

  const mapping = std.structuralCols.map((col) => {
    const v = std.vars[col];
    if (v.kind === 'decision') {
      return { name: v.name, meaning: `决策变量，按题设 ${v.name} ≥ 0` };
    }
    const ri = v.constraintIndex;
    const sr = std.rows[ri];
    if (v.kind === 'slack') {
      return {
        name: v.name,
        meaning: `约束 ${ri + 1} 标准化为 ${formatNorm(sr)}，故 ${v.name} = ${fmtF(sr.normB)} − (${formatLinearShort(sr.normA)})·x ≥ 0`,
      };
    }
    return {
      name: v.name,
      meaning: `约束 ${ri + 1} 标准化为 ${formatNorm(sr)}，故 ${v.name} = (${formatLinearShort(sr.normA)})·x − ${fmtF(sr.normB)} ≥ 0`,
    };
  });

  const lambdaLines = lambda.map((lam, i) => ({
    index: i,
    lambdaText: fmt(lam),
    active: !lam.isZero(),
    constraint: std.input.constraints[i],
    stdRow: std.rows[i],
  })).filter((x) => x.active);

  return {
    wstar: wstar.toString(),
    wstarText: fmt(wstar),
    lambda,
    lambdaLines,
    qTerms,
    allNonPositive,
    mapping,
    equation: `Σ q_j·v_j = w* = ${fmt(wstar)}`,
    contradiction: allNonPositive
      ? `第一阶段已到最优且 w*=${fmt(wstar)}>0。目标行组合表明：对原约束的标准化等式作 λ 加权后，所有非人工变量系数 q_j ≤ 0，而 x、松弛、剩余变量均 ≥ 0，因此左边 Σ q_j v_j ≤ 0，却等于正数 ${fmt(wstar)}，构成矛盾。不存在令全部人工变量为 0 的可行解，原问题不可行。`
      : '第一阶段目标行尚非全部系数非正（可能未到最优），证书不完整。',
  };
}

/** 最优解 + 代回原始约束的逐项检验。 */
export function buildSolution(session, node) {
  const std = session.std;
  const t = node.tableau;
  const n = std.n;
  const x = decisionValues(t, n);
  const z = t.obj[t.V];
  const cDotX = std.c.reduce((acc, cj, j) => acc.add(cj.mul(x[j])), Z);

  const constraintChecks = std.input.constraints.map((con, i) => {
    const lhs = con.a.reduce((acc, ai, j) => acc.add(ai.mul(x[j])), Z);
    const cmp = lhs.cmp(con.b);
    const satisfied = con.op === '=' ? cmp === 0 : con.op === '<=' ? cmp <= 0 : cmp >= 0;
    const sr = std.rows[i];
    return {
      index: i,
      op: con.op,
      b: con.b.toString(),
      lhs: lhs.toString(),
      lhsText: fmt(lhs),
      bText: fmt(con.b),
      satisfied,
      flipped: sr.flipped,
      normOp: sr.normOp,
      relationText: `${formatOriginalConstraint(con)}  ⇒  代回得 ${fmt(lhs)} ${con.op} ${fmt(con.b)}`,
    };
  });

  const valueByName = new Map();
  t.vars.forEach((v, col) => {
    const br = t.basis.indexOf(col);
    valueByName.set(v.name, br >= 0 ? t.rows[br][t.V] : Z);
  });
  const basicVars = t.basis.map((col, r) => ({
    name: t.vars[col].name, value: t.rows[r][t.V].toString(), valueText: fmt(t.rows[r][t.V]), row: r,
  }));
  const zeroBasics = basicVars.filter((b) => F.from(b.value).isZero());
  // 非基且目标行系数为 0 的列：存在另一个同优顶点（可继续分叉探索）
  const alternativeCols = [];
  t.vars.forEach((v, col) => {
    if (!t.basis.includes(col) && t.obj[col].isZero()) alternativeCols.push(v.name);
  });

  return {
    x: x.map((f) => f.toString()),
    xText: x.map((f) => fmt(f)),
    z: z.toString(), zText: fmt(z),
    sense: session.input.sense,
    cDotX: cDotX.toString(),
    objectiveMatches: cDotX.eq(z),
    constraintChecks,
    allConstraintsSatisfied: constraintChecks.every((c) => c.satisfied),
    allXNonNegative: x.every((f) => f.ge(Z)),
    basicVars,
    zeroBasics,
    alternativeCols,
    degenerate: zeroBasics.length > 0,
    valueByName,
  };
}

/** 无界证书：射线方向映射回原决策变量，并逐条代回原始约束。 */
export function buildUnboundedCert(session, node, enterCol) {
  const std = session.std;
  const t = node.tableau;
  const dAug = rayDirection(t, enterCol);
  const x0 = decisionValues(t, std.n);
  // 原决策变量在当前表中的列
  const decisionColOf = new Map();
  t.vars.forEach((v, col) => { if (v.kind === 'decision') decisionColOf.set(v.origVar, col); });
  const dX = [];
  for (let j = 0; j < std.n; j++) {
    const col = decisionColOf.get(j);
    dX.push(col != null ? dAug[col] : Z);
  }
  const z0 = t.obj[t.V];
  const rate = t.obj[enterCol].neg(); // z(t) = z0 - q_k t
  const enteringName = t.vars[enterCol].name;

  const constraintChecks = std.input.constraints.map((con, i) => {
    const lhs0 = con.a.reduce((acc, ai, j) => acc.add(ai.mul(x0[j])), Z);
    const slope = con.a.reduce((acc, ai, j) => acc.add(ai.mul(dX[j])), Z);
    const at0 = con.op === '=' ? lhs0.eq(con.b) : con.op === '<=' ? lhs0.le(con.b) : lhs0.ge(con.b);
    // 对所有 t>=0 成立的斜率相容性
    let rayCompatible = true;
    let slopeNote = '';
    if (con.op === '<=') {
      rayCompatible = slope.le(Z); // L(t)=L0+slope t，上界约束要求斜率 ≤0（或常数裕度）
      slopeNote = slope.isPos() ? '方向沿该约束的左侧表达式增长，需结合初始裕度；本表射线已保证可行' : '斜率 ≤ 0，沿方向不会突破上界';
    } else if (con.op === '>=') {
      rayCompatible = slope.ge(Z);
      slopeNote = slope.isNeg() ? '方向使左侧下降' : '斜率 ≥ 0，沿方向不会跌破下界';
    } else {
      rayCompatible = slope.isZero() && lhs0.eq(con.b);
      slopeNote = slope.isZero() ? '等式沿方向保持不变' : '等式约束不允许该方向';
    }
    return {
      index: i, op: con.op, b: con.b.toString(),
      lhs0Text: fmt(lhs0), slopeText: fmt(slope),
      expression: `${formatLinearShort(con.a)}·x(t) = ${fmt(lhs0)}${slope.isZero() ? '' : ` + (${fmt(slope)})·t`}`,
      at0, rayCompatible, slopeNote,
    };
  });

  const rayVars = t.vars.map((v, col) => ({ name: v.name, d: dAug[col], dText: fmt(dAug[col]) }))
    .filter((e) => !e.d.isZero() || e.name === enteringName);

  return {
    enterCol, enteringName,
    x0Text: x0.map((f) => fmt(f)),
    dXText: dX.map((f) => fmt(f)),
    z0Text: fmt(z0), rateText: fmt(rate),
    rate: rate.toString(),
    sense: session.input.sense,
    objectiveExpression: `z(t) = ${fmt(z0)} + (${fmt(rate)})·t`,
    conclusion: session.input.sense === 'max'
      ? `存在可行射线 x(t)=x⁰+t·d（t≥0），目标值 z(t)=${fmt(z0)}+(${fmt(rate)})·t 随 t 趋于 +∞，故最大化问题无界。`
      : `存在可行射线 x(t)=x⁰+t·d（t≥0），目标值 z(t)=${fmt(z0)}+(${fmt(rate)})·t 随 t 趋于 −∞，故最小化问题无界。`,
    constraintChecks,
    rayVars,
    xExpression: x0.map((x, j) => `${xName(j)}(t)=${fmt(x)}${dX[j].isZero() ? '' : ` + (${fmt(dX[j])})·t`}`),
  };
}

// ---------------------------------------------------------------- 文本辅助

function formatNorm(sr) {
  const parts = [];
  sr.normA.forEach((coef, j) => {
    if (coef.isZero()) return;
    const name = xName(j);
    const abs = coef.abs();
    const body = abs.eq(O) ? name : `${fmt(abs)}·${name}`;
    if (!parts.length) parts.push((coef.isNeg() ? '−' : '') + body);
    else parts.push((coef.isNeg() ? '− ' : '+ ') + body);
  });
  if (sr.added) {
    const c = sr.added.coeff;
    const abs = c.abs();
    const body = abs.eq(O) ? sr.added.name : `${fmt(abs)}·${sr.added.name}`;
    if (!parts.length) parts.push((c.isNeg() ? '−' : '') + body);
    else parts.push((c.isNeg() ? '− ' : '+ ') + body);
  }
  return `${parts.length ? parts.join(' ') : '0'} ${sr.normOp} ${fmtF(sr.normB)}`;
}

function formatLinearShort(a) {
  const parts = [];
  a.forEach((coef, j) => {
    if (coef.isZero()) return;
    const name = xName(j);
    const abs = coef.abs();
    const body = abs.eq(O) ? name : `${fmt(abs)}·${name}`;
    if (!parts.length) parts.push((coef.isNeg() ? '−' : '') + body);
    else parts.push((coef.isNeg() ? '− ' : '+ ') + body);
  });
  return parts.length ? parts.join(' ') : '0';
}

function formatOriginalConstraint(con) {
  return `${formatLinearShort(con.a)} ${con.op} ${fmtF(con.b)}`;
}
export { formatOriginalConstraint };

export { cloneTableau };
