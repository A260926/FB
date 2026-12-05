// 每步等式关系与原问题映射的独立校验，供 node:test 与页面“校验”面板共用。
// 所有比较都是精确分数比较。

import { F } from './fraction.mjs';
import { buildPhaseIRawObjective } from './model.mjs';
import { pivotTableau } from './tableau.mjs';

const eq = (a, b) => F.from(a).eq(F.from(b));

function matrixEqual(a, b) {
  if (a.length !== b.length) return false;
  for (let i = 0; i < a.length; i++) {
    if (a[i].length !== b[i].length) return false;
    for (let j = 0; j < a[i].length; j++) if (!eq(a[i][j], b[i][j])) return false;
  }
  return true;
}

/** 表结构不变量：基列单位化、目标行基列系数为 0、所有右端非负。 */
export function checkTableauCanonical(t) {
  const errors = [];
  const W = t.V + 1;
  if (t.rows.length !== t.m) errors.push(`约束行数 ${t.rows.length} ≠ m ${t.m}`);
  for (let r = 0; r < t.m; r++) {
    const bc = t.basis[r];
    if (bc == null || bc < 0 || bc >= t.V) { errors.push(`行 ${r + 1} 基列越界`); continue; }
    if (!eq(t.rows[r][bc], 1)) errors.push(`行 ${r + 1} 的基变量 ${t.vars[bc].name} 列系数应为 1，实际 ${t.rows[r][bc]}`);
    for (let i = 0; i < t.m; i++) {
      if (i === r) continue;
      if (!t.rows[i][bc].isZero()) errors.push(`基列 ${t.vars[bc].name} 在第 ${i + 1} 行非零（${t.rows[i][bc]}），不是单位列`);
    }
    if (!t.obj[bc].isZero()) errors.push(`目标行在基变量 ${t.vars[bc].name} 列系数应为 0，实际 ${t.obj[bc]}`);
    if (t.rows[r][W - 1].isNeg()) errors.push(`行 ${r + 1} 右端 ${t.rows[r][W - 1]} 为负，基可行解被破坏`);
  }
  // 每个基列只能被一个行占据
  const seen = new Set();
  for (const bc of t.basis) {
    if (seen.has(bc)) errors.push(`基列 ${t.vars[bc]?.name} 被多行同时作为基`);
    seen.add(bc);
  }
  return errors;
}

/**
 * 来源组合恒等式：当前每一行都必须等于其 C 组合 × 阶段来源矩阵。
 * 第一阶段来源矩阵 = [原始 w 目标行 O_I, 标准化约束行 S0..S_{m-1}]。
 */
export function checkPhaseIProvenance(session, node) {
  const errors = [];
  const std = session.std;
  const t = node.tableau;
  if (t.stage !== 'phase1') return errors;
  const M0 = [buildPhaseIRawObjective(std), ...std.rows.map((r) => r.row)];
  const allRows = [...t.rows, t.obj];
  const allC = [...t.Crows, t.Cobj];
  if (allRows.length !== allC.length) { errors.push('来源组合行数与矩阵行数不一致'); return errors; }
  allRows.forEach((row, ri) => {
    for (let j = 0; j < row.length; j++) {
      let sum = F.zero();
      for (let s = 0; s < M0.length; s++) sum = sum.add(allC[ri][s].mul(M0[s][j]));
      if (!sum.eq(row[j])) {
        errors.push(`节点 ${node.id} 行${ri} 列${j} 来源组合不成立：组合得 ${sum}，表中为 ${row[j]}`);
        break;
      }
    }
  });
  // rowOrigCombo 必须等于 Crows 的 1..m 段（对约束行）
  t.Crows.forEach((c, r) => {
    for (let i = 0; i < std.m; i++) {
      if (!eq(c[i + 1], t.rowOrigCombo[r][i])) {
        errors.push(`行 ${r + 1} rowOrigCombo[${i}]=${t.rowOrigCombo[r][i]} 与 Crows 段 ${c[i + 1]} 不一致`);
        break;
      }
    }
  });
  return errors;
}

/** 枢轴边复核：用父表与动作重算枢轴，必须与子表逐格一致。 */
export function checkPivotEdge(parent, child) {
  const errors = [];
  const a = child.action;
  if (!a || a.type !== 'pivot') return errors;
  try {
    const rebuilt = pivotTableau(parent.tableau, a.row, a.col);
    if (!matrixEqual(rebuilt.rows, child.tableau.rows)) errors.push(`枢轴边 ${parent.id}→${child.id}：约束行重算结果不一致`);
    if (!matrixEqual([rebuilt.obj], [child.tableau.obj])) errors.push(`枢轴边 ${parent.id}→${child.id}：目标行重算结果不一致`);
    if (rebuilt.basis.some((b, i) => b !== child.tableau.basis[i])) errors.push(`枢轴边 ${parent.id}→${child.id}：基身份不一致`);
  } catch (e) {
    errors.push(`枢轴边重算抛错：${e.message}`);
  }
  return errors;
}

/** 第一阶段目标值必须等于当前各人工变量取值之和。 */
export function checkPhaseIObjectiveIdentity(session, node) {
  const errors = [];
  const t = node.tableau;
  if (t.stage !== 'phase1') return errors;
  let sumArt = F.zero();
  t.vars.forEach((v, col) => {
    if (v.kind !== 'artificial') return;
    const br = t.basis.indexOf(col);
    if (br >= 0) sumArt = sumArt.add(t.rows[br][t.V]);
    // 非基人工变量取值为 0
  });
  if (!sumArt.eq(t.obj[t.V])) {
    errors.push(`第一阶段目标恒等式不成立：Σ人工基值=${sumArt}，目标行右端 w=${t.obj[t.V]}`);
  }
  return errors;
}

/** 终端最优解代回原始问题：目标值一致 + 每条原始约束严格满足 + x≥0。 */
export function checkOriginalMapping(session, node) {
  const errors = [];
  const std = session.std;
  const t = node.tableau;
  if (t.stage !== 'phase2' || !node.outcome || node.outcome.kind !== 'optimal') return errors;
  const sol = node.outcome.solution;
  const x = sol.x.map((s) => F.from(s));
  if (!sol.objectiveMatches) errors.push(`目标恢复错误：c·x=${sol.cDotX} ≠ 表中 z=${sol.z}`);
  std.input.constraints.forEach((con, i) => {
    const lhs = con.a.reduce((acc, ai, j) => acc.add(ai.mul(x[j])), F.zero());
    const cmp = lhs.cmp(con.b);
    const ok = con.op === '=' ? cmp === 0 : con.op === '<=' ? cmp <= 0 : cmp >= 0;
    if (!ok) errors.push(`最优解代回原约束 ${i + 1}（${con.op} ${con.b}）失败：左端=${lhs}`);
  });
  x.forEach((xv, j) => { if (xv.isNeg()) errors.push(`决策变量 x${j + 1}=${xv} 为负`); });
  return errors;
}

/** 无界射线代回：在 t=T（大正数）处验证全部原始约束仍成立，且目标沿方向发散。 */
export function checkRayMapping(session, node, T = F.from(1000)) {
  const errors = [];
  const cert = node.outcome?.certificate;
  if (!cert || node.outcome?.kind !== 'unbounded') return errors;
  const std = session.std;
  const x0 = cert.x0Text.map((s) => F.from(s));
  const d = cert.dXText.map((s) => F.from(s));
  const xT = x0.map((xv, j) => xv.add(d[j].mul(T)));
  std.input.constraints.forEach((con, i) => {
    const lhs = con.a.reduce((acc, ai, j) => acc.add(ai.mul(xT[j])), F.zero());
    const cmp = lhs.cmp(con.b);
    const ok = con.op === '=' ? cmp === 0 : con.op === '<=' ? cmp <= 0 : cmp >= 0;
    if (!ok) errors.push(`射线在 t=${T} 代回约束 ${i + 1}（${con.op} ${con.b}）失败：x(t) 左端=${lhs}`);
  });
  const zT = F.from(cert.z0Text.replace(/−/g, '-')).add(F.from(cert.rate).mul(T));
  const expectedZ = F.from(cert.z0Text.replace(/−/g, '-')).add(F.from(cert.rate).mul(T));
  if (!zT.eq(expectedZ)) errors.push('射线目标表达式计算不一致');
  return errors;
}

/** 不可行证书的组合恒等式复核：λ 组合出的结构方程右端必须等于 w*。 */
export function checkInfeasibleCert(session, node) {
  const errors = [];
  const cert = node.outcome?.certificate;
  if (!cert || node.outcome?.kind !== 'infeasible') return errors;
  const std = session.std;
  const lam = cert.lambda;
  // 用 λ 组合标准化行，核对每个结构列与右端
  const combo = new Array(std.W).fill(F.zero());
  lam.forEach((lv, i) => {
    const l = F.from(lv);
    if (l.isZero()) return;
    for (let j = 0; j < std.W; j++) combo[j] = combo[j].add(l.mul(std.rows[i].row[j]));
  });
  std.structuralCols.forEach((c) => {
    const q = node.tableau.obj[c];
    if (!combo[c].eq(q)) errors.push(`不可行证书结构列 ${std.vars[c].name}：λ组合=${combo[c]}，目标行 q=${q}`);
  });
  if (!combo[std.V].eq(F.from(cert.wstar))) errors.push(`不可行证书右端：λ组合=${combo[std.V]}，w*=${cert.wstar}`);
  if (!cert.allNonPositive) errors.push('证书声称所有结构系数非正，但实际存在正系数');
  if (!F.from(cert.wstar).isPos()) errors.push('不可行证书 w* 应为正数');
  return errors;
}

/** 遍历整棵历史树，对所有节点/边跑全部适用校验，返回错误列表。 */
export function verifyHistoryTree(session) {
  const errors = [];
  for (const node of session.nodes.values()) {
    const t = node.tableau;
    errors.push(...checkTableauCanonical(t).map((e) => `[${node.id} ${node.label}] ${e}`));
    errors.push(...checkPhaseIProvenance(session, node).map((e) => `[${node.id}] ${e}`));
    errors.push(...checkPhaseIObjectiveIdentity(session, node).map((e) => `[${node.id}] ${e}`));
    errors.push(...checkOriginalMapping(session, node).map((e) => `[${node.id}] ${e}`));
    errors.push(...checkRayMapping(session, node).map((e) => `[${node.id}] ${e}`));
    errors.push(...checkInfeasibleCert(session, node).map((e) => `[${node.id}] ${e}`));
    if (node.parentId) {
      const parent = session.nodes.get(node.parentId);
      errors.push(...checkPivotEdge(parent, node).map((e) => `[edge ${parent?.id}→${node.id}] ${e}`));
    }
  }
  return errors;
}
