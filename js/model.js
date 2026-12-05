// 平面连杆装配模型：杆件/固定铰/转动铰/直线滑轨
// 纯数据 + 纯算法，不依赖 DOM。
import { EPS, dist, circleIntersections, projectToLine, matrixRank } from './geometry.js';

let SEQ = 0;
export function uid(prefix) {
  SEQ += 1;
  return prefix + '_' + SEQ.toString(36) + Math.floor(Math.random() * 46656).toString(36);
}

export function round(v) { return Math.round(v * 100) / 100; }

// ---------- 草稿（Draft） ----------
// joints: id -> {id, x, y, fixed, rail:null|{angle, through:jointId|null}}
// bars:   id -> {id, a, b, length}  length 只在创建时确定，求解永远不会修改
export function createDraft() {
  return {
    joints: new Map(),
    bars: new Map(),
    constraints: [], // {id, kind:'bar'|'fixed'|'rail', refId, detail}
    conflicts: [],
    redundant: [],
  };
}

export function addJoint(draft, x, y, opts = {}) {
  const id = opts.id || uid('j');
  draft.joints.set(id, {
    id, x, y,
    fixed: !!opts.fixed,
    rail: opts.rail || null,
  });
  return id;
}

export function addFixedHinge(draft, x, y) {
  const id = addJoint(draft, x, y, { fixed: true });
  draft.constraints.push({ id: uid('c'), kind: 'fixed', refId: id, detail: `固定铰 ${id}@(${round(x)},${round(y)})` });
  return id;
}

export function addRail(draft, jointId, angle, throughId = null) {
  const j = draft.joints.get(jointId);
  if (!j) throw new Error('unknown joint ' + jointId);
  j.rail = { angle, through: throughId };
  draft.constraints.push({
    id: uid('c'), kind: 'rail', refId: jointId,
    detail: `滑轨 ${jointId} 方向 ${(angle * 180 / Math.PI).toFixed(0)}°${throughId ? ' 过 ' + throughId : ''}`,
  });
}

// 杆长由创建时两铰当前距离确定，之后永不更改——矛盾时只报错，不偷偷改长度
export function addBar(draft, aId, bId, length = null) {
  const a = draft.joints.get(aId);
  const b = draft.joints.get(bId);
  if (!a || !b) throw new Error('unknown joint for bar');
  const L = length == null ? dist(a.x, a.y, b.x, b.y) : length;
  if (L <= EPS) throw new Error('杆长必须为正');
  const id = uid('bar');
  draft.bars.set(id, { id, a: aId, b: bId, length: L });
  draft.constraints.push({ id: uid('c'), kind: 'bar', refId: id, detail: `杆 ${aId}-${bId} 长 ${round(L)}` });
  return id;
}

// ---------- 图与定位顺序 ----------
function buildGraph(draft) {
  const adj = new Map();
  for (const id of draft.joints.keys()) adj.set(id, []);
  for (const bar of draft.bars.values()) {
    adj.get(bar.a).push({ to: bar.b, bar });
    adj.get(bar.b).push({ to: bar.a, bar });
  }
  return adj;
}

// 贪心定位顺序：每一步挑"已定位邻点最多"的未定位铰，
// 使闭环铰（如四杆的 C）在两个父杆都就位后再做两圆相交。
function placementOrder(draft, roots) {
  const adj = buildGraph(draft);
  const placed = new Set(roots);
  const order = [];
  const discovered = new Map();
  let tick = 0;
  while (true) {
    let best = null;
    for (const id of draft.joints.keys()) {
      if (placed.has(id)) continue;
      const neighbors = (adj.get(id) || []).filter((e) => placed.has(e.to));
      if (!neighbors.length) continue;
      if (!discovered.has(id)) discovered.set(id, tick++);
      const cand = {
        joint: id,
        parents: neighbors.map((e) => ({ id: e.to, bar: e.bar })),
        age: discovered.get(id),
      };
      if (!best || cand.parents.length > best.parents.length ||
          (cand.parents.length === best.parents.length && cand.age < best.age)) {
        best = cand;
      }
    }
    if (!best) break;
    order.push(best);
    placed.add(best.joint);
  }
  const unresolved = [...draft.joints.keys()].filter((id) => !placed.has(id));
  return { order, unresolved };
}

function snapshot(pose) {
  const m = new Map();
  for (const [k, v] of pose) m.set(k, { x: v.x, y: v.y });
  return m;
}

function nearer(hits, guess) {
  let best = hits[0]; let bd = Infinity;
  for (const h of hits) {
    const d = dist(h.x, h.y, guess.x, guess.y);
    if (d < bd) { bd = d; best = h; }
  }
  return best;
}

// 取离上一姿态较远的候选：用户在死点后"重新选择支路"时用
function farther(hits, guess) {
  let best = hits[0]; let bd = -Infinity;
  for (const h of hits) {
    const d = dist(h.x, h.y, guess.x, guess.y);
    if (d > bd) { bd = d; best = h; }
  }
  return best;
}

function railOrigin(joint, pose) {
  if (joint.rail && joint.rail.through && pose.has(joint.rail.through)) return pose.get(joint.rail.through);
  return { x: joint.x, y: joint.y };
}

// 杆 + 滑轨：求杆端在滑轨直线上的位置（二次方程，两个支路）
function solveRailBar(anchor, L, rail, p0, guess, strategy = 'nearest') {
  const c = Math.cos(rail.angle); const s = Math.sin(rail.angle);
  const ox = p0.x - anchor.x; const oy = p0.y - anchor.y;
  const B = 2 * (ox * c + oy * s);
  const C = ox * ox + oy * oy - L * L;
  const disc = B * B - 4 * C;
  if (disc < -1e-7 * 4 * L * L) return null;
  const root = Math.sqrt(Math.max(0, disc));
  const t1 = (-B - root) / 2;
  const t2 = (-B + root) / 2;
  const cands = [
    { x: p0.x + t1 * c, y: p0.y + t1 * s },
    { x: p0.x + t2 * c, y: p0.y + t2 * s },
  ];
  // 近死点：判别式相对杆长足够小（离散采样跨过共线位置）
  const nearTangent = disc <= 1e-4 * 4 * L * L;
  if (disc <= 1e-12) return { point: cands[0], tangent: true };
  return { point: (strategy === 'alternate' ? farther : nearer)(cands, guess), tangent: nearTangent };
}

// 放置单个铰。parents: [{id, bar}]（已定位邻点）。
// mode: 'hint'（初始装配，用 branchHints/草稿位置）或 'continuous'（拖动）
// strategy: 'nearest'（沿当前支路，靠近上一姿态）或 'alternate'（重新选择，取较远候选）
// 返回 {point, tangent, branchIndex} 或 {error:{message, bars, joints}}
function placeJoint(draft, pose, jointId, parents, mode, branchHints, prevPose, steps, strategy = 'nearest') {
  const j = draft.joints.get(jointId);
  const guess = mode === 'continuous' ? (prevPose.get(jointId) || j) : j;

  if (j.rail) {
    const p0 = railOrigin(j, pose);
    const p = parents[0];
    const anchor = pose.get(p.id);
    const r = solveRailBar(anchor, p.bar.length, j.rail, p0, guess, strategy);
    if (!r) {
      return { error: { message: `杆 ${p.bar.a}-${p.bar.b}（长 ${round(p.bar.length)}）与滑轨无交点：该装配支路消失`, bars: [p.bar.id], joints: [jointId] } };
    }
    return { point: r.point, tangent: r.tangent };
  }

  if (parents.length === 1) {
    const p = parents[0];
    const anchor = pose.get(p.id);
    // 单杆只把铰约束在圆上：沿"锚点→猜测点"的方向取距离 L 的点，
    // 保留草稿角度（拖动时即保留上一帧方向，天然连续）。
    let dx = guess.x - anchor.x; let dy = guess.y - anchor.y;
    const d = Math.hypot(dx, dy);
    if (d < EPS) { dx = 1; dy = 0; } else { dx /= d; dy /= d; }
    return { point: { x: anchor.x + p.bar.length * dx, y: anchor.y + p.bar.length * dy }, tangent: false };
  }

  // 多父铰：两圆相交（前两个父杆），其余父杆交由闭环校验
  const [p1, p2] = parents;
  const a1 = pose.get(p1.id); const a2 = pose.get(p2.id);
  const hits = circleIntersections(a1.x, a1.y, p1.bar.length, a2.x, a2.y, p2.bar.length);
  if (!hits) {
    return {
      error: {
        message: `闭环在铰 ${jointId} 无法闭合：杆 ${p1.bar.id}（长 ${round(p1.bar.length)}）与杆 ${p2.bar.id}（长 ${round(p2.bar.length)}）无交点`,
        bars: [p1.bar.id, p2.bar.id], joints: [jointId],
      },
    };
  }
  if (hits.length === 1) return { point: hits[0], tangent: true };
  const hint = branchHints.get(jointId);
  let point;
  if (mode === 'hint' && (hint === 0 || hint === 1)) point = hits[hint];
  else point = strategy === 'alternate' ? farther(hits, guess) : nearer(hits, guess);
  // hits.tangent：精确相切或离散采样跨过死点（仍返回两点，保证连续与精度）
  return { point, tangent: !!hits.tangent, branchIndex: hits.indexOf(point) };
}

// 全部已定位邻杆的闭环校验
function checkClosure(draft, pose, jointId) {
  const bad = [];
  for (const bar of draft.bars.values()) {
    if (bar.a !== jointId && bar.b !== jointId) continue;
    if (!pose.has(bar.a) || !pose.has(bar.b)) continue;
    const pa = pose.get(bar.a); const pb = pose.get(bar.b);
    const d = dist(pa.x, pa.y, pb.x, pb.y);
    if (Math.abs(d - bar.length) > 1e-5) bad.push(bar.id);
  }
  if (bad.length) {
    return { ok: false, bars: bad, message: `闭环约束矛盾：杆 ${bad.join(', ')} 的长度无法同时满足（杆长保持不变，未参与凑解）` };
  }
  return { ok: true, bars: [] };
}

function checkRails(draft, pose) {
  for (const j of draft.joints.values()) {
    if (!j.rail || j.fixed || !pose.has(j.id)) continue;
    const p = pose.get(j.id);
    const p0 = railOrigin(j, pose);
    const proj = projectToLine(p.x, p.y, p0.x, p0.y, j.rail.angle);
    if (dist(proj.x, proj.y, p.x, p.y) > 1e-5) {
      return { joints: [j.id], message: `铰 ${j.id} 偏离其滑轨约束` };
    }
  }
  return null;
}

// ---------- 初始装配 ----------
// extraRoots: Map(joinId -> {x,y})，观察件临时固定时作为附加根
export function assemble(draft, branchHint = new Map(), extraRoots = new Map()) {
  const fixed = [...draft.joints.values()].filter((j) => j.fixed).map((j) => j.id);
  const roots = [...new Set([...fixed, ...extraRoots.keys()])];
  if (!roots.length) return { ok: false, reason: 'no-ground', message: '至少需要一个固定铰作为装配根', steps: [] };

  const pose = new Map();
  for (const id of fixed) {
    const j = draft.joints.get(id);
    pose.set(id, { x: j.x, y: j.y });
  }
  for (const [id, p] of extraRoots) if (!pose.has(id)) pose.set(id, { x: p.x, y: p.y });

  const { order, unresolved } = placementOrder(draft, roots);
  const branch = new Map(branchHint);
  const steps = [snapshot(pose)];
  const stepMeta = [{ kind: 'root', joints: roots.slice(), note: '固定根就位' }];

  for (const node of order) {
    const r = placeJoint(draft, pose, node.joint, node.parents, 'hint', branch, null, steps);
    if (r.error) {
      return {
        ok: false, reason: 'conflict', message: r.error.message,
        pose, steps: steps.slice(), stepMeta: stepMeta.slice(),
        conflictBars: r.error.bars, conflictJoints: r.error.joints, branch,
      };
    }
    pose.set(node.joint, { x: r.point.x, y: r.point.y });
    if (r.branchIndex != null) branch.set(node.joint, r.branchIndex);
    steps.push(snapshot(pose));
    stepMeta.push({
      kind: r.tangent ? 'tangent' : 'locate',
      joints: [node.joint],
      note: `定位铰 ${node.joint}${r.tangent ? '（两圆相切，死点姿态）' : ''}`,
    });
    const closure = checkClosure(draft, pose, node.joint);
    if (!closure.ok) {
      return {
        ok: false, reason: 'conflict', message: closure.message,
        pose, steps: steps.slice(), stepMeta: stepMeta.slice(),
        conflictBars: closure.bars, conflictJoints: [node.joint], branch,
      };
    }
  }
  if (unresolved.length) {
    return { ok: false, reason: 'disconnected', message: `铰 ${unresolved.join(', ')} 与固定铰无杆路连接`, pose, steps: steps.slice(), stepMeta, branch };
  }
  const railErr = checkRails(draft, pose);
  if (railErr) {
    return { ok: false, reason: 'conflict', message: railErr.message, pose, steps: steps.slice(), stepMeta, conflictBars: [], conflictJoints: railErr.joints, branch };
  }
  return { ok: true, pose, steps, stepMeta, branch };
}

// 把作为拖动根的输入铰，投影到它与"真正的根铰"（固定铰/被固定观察件）之间的杆长约束上。
// 例如曲柄端 B 被拖到任意位置后，必须回到以固定铰 A 为圆心、AB 为半径的圆上。
// 注意：不能使用尚未重新求解的普通邻铰旧姿态，否则会把输入铰错误地钉死。
function projectInputToConstraints(draft, pose, inputId, roots) {
  const linked = [];
  for (const bar of draft.bars.values()) {
    if (bar.a !== inputId && bar.b !== inputId) continue;
    const other = bar.a === inputId ? bar.b : bar.a;
    if (other !== inputId && roots.has(other)) linked.push({ bar, other });
  }
  if (!linked.length) return { ok: true };
  const cur = pose.get(inputId);
  const joint = draft.joints.get(inputId);

  if (joint.rail) {
    // 滑轨 + 杆：二次方程（取靠近当前位置的根）
    const { bar, other } = linked[0];
    const anchor = pose.get(other);
    const p0 = railOrigin(joint, pose);
    const r = solveRailBar(anchor, bar.length, joint.rail, p0, cur);
    if (!r) return { error: { message: `输入铰 ${inputId} 的杆与滑轨无交点：支路消失` } };
    pose.set(inputId, r.point);
    return { ok: true, tangent: r.tangent };
  }

  if (linked.length === 1) {
    const { bar, other } = linked[0];
    const anchor = pose.get(other);
    let dx = cur.x - anchor.x; let dy = cur.y - anchor.y;
    const d = Math.hypot(dx, dy);
    if (d < EPS) { dx = 1; dy = 0; } else { dx /= d; dy /= d; }
    pose.set(inputId, { x: anchor.x + bar.length * dx, y: anchor.y + bar.length * dy });
    return { ok: true };
  }

  // 两根以上根邻杆：两圆相交，取靠近当前位置的候选
  const [l1, l2] = linked;
  const a1 = pose.get(l1.other); const a2 = pose.get(l2.other);
  const hits = circleIntersections(a1.x, a1.y, l1.bar.length, a2.x, a2.y, l2.bar.length);
  if (!hits) {
    return { error: { message: `输入铰 ${inputId} 处闭环无法满足：支路消失（死点）` } };
  }
  const pick = hits.length === 1 ? hits[0] : nearer(hits, cur);
  pose.set(inputId, pick);
  return { ok: true, tangent: hits.length === 1 || !!hits.tangent };
}

// ---------- 拖动求解（连续支路） ----------
// 连续性策略：每个多解铰都选离上一姿态最近的候选，保证帧间不翻面；
// 仅当两圆完全无交点（支路消失）才报死点失败。
// strategy='alternate' 时取较远候选，用于用户显式"重新选择支路"。
export function solveDrag(draft, currentPose, inputId, target, pinned = new Map(), strategy = 'nearest') {
  const input = draft.joints.get(inputId);
  if (!input) return { ok: false, message: '未知输入铰' };
  if (input.fixed) return { ok: false, message: '固定铰不能拖动' };
  if (pinned.has(inputId)) return { ok: false, message: '该观察件已被固定，请先取消固定再拖动' };

  const pose = snapshot(currentPose);
  if (input.rail) {
    const p0 = railOrigin(input, pose);
    pose.set(inputId, projectToLine(target.x, target.y, p0.x, p0.y, input.rail.angle));
  } else {
    pose.set(inputId, { x: target.x, y: target.y });
  }
  const roots = new Set([...draft.joints.values()].filter((j) => j.fixed).map((j) => j.id));
  for (const id of pinned.keys()) roots.add(id);
  roots.add(inputId);
  // 输入铰作为根，但仍须满足它与"真正的根铰"之间的杆长约束（不能用尚未重解的旧姿态铰）
  const proj = projectInputToConstraints(draft, pose, inputId, roots);
  if (proj.error) {
    return { ok: false, pose: currentPose, deadPoint: true, joints: [inputId], message: proj.error.message };
  }
  const { order, unresolved } = placementOrder(draft, [...roots]);
  const hints = new Map(); // 连续模式下不使用固定支路编号
  const tangentJoints = proj.tangent ? [inputId] : [];

  for (const node of order) {
    if (node.joint === inputId) continue;
    const r = placeJoint(draft, pose, node.joint, node.parents, 'continuous', hints, currentPose, null, strategy);
    if (r.error) {
      return {
        ok: false, pose: currentPose, deadPoint: true,
        joints: r.error.joints, bars: r.error.bars,
        message: r.error.message.replace('闭环矛盾或', '') + '，请重新选择装配支路',
      };
    }
    pose.set(node.joint, { x: r.point.x, y: r.point.y });
    if (r.tangent) tangentJoints.push(node.joint);
    const closure = checkClosure(draft, pose, node.joint);
    if (!closure.ok) {
      return { ok: false, pose: currentPose, message: closure.message, conflictBars: closure.bars };
    }
  }
  if (unresolved.length) return { ok: false, pose: currentPose, message: `铰 ${unresolved.join(', ')} 未连接到机构` };
  const railErr = checkRails(draft, pose);
  if (railErr) return { ok: false, pose: currentPose, message: railErr.message };
  return { ok: true, pose, deadPoint: tangentJoints.length > 0, tangentJoints };
}

// 死点后重新选择支路：以当前输入位置为根，用 alternate 策略整体重装配。
// pinnedPose: 被固定观察件的当前位置（Map<id,{x,y}>）。
export function reselectBranch(draft, currentPose, inputId, pinnedPose = new Map()) {
  const input = draft.joints.get(inputId);
  if (!input || input.fixed) return { ok: false, message: '无法为该输入重新选择支路' };
  const extra = new Map(pinnedPose);
  extra.set(inputId, currentPose.get(inputId));
  const result = assemble(draft, new Map(), extra);
  if (!result.ok) return result;
  // assemble 的 hint 模式按草稿位置选支；再用 alternate 拖一次，强制取远侧
  const alt = solveDrag(draft, result.pose, inputId, currentPose.get(inputId), pinnedPose, 'alternate');
  return alt.ok ? alt : result;
}

// ---------- 自由度（约束矩阵秩） ----------
// 变量：自由非滑轨铰 2 个，滑轨铰 1 个（滑轨限制已体现在降维，不再单列约束行）。
// 每根杆 1 个距离约束，在当前姿态处线性化；秩不足的行即冗余约束。
export function analyzeDOF(draft, pose) {
  const freeJoints = [...draft.joints.values()].filter((j) => !j.fixed);
  let variables = 0;
  const varIndex = new Map();
  for (const j of freeJoints) {
    if (j.rail) { varIndex.set(j.id, [variables]); variables += 1; }
    else { varIndex.set(j.id, [variables, variables + 1]); variables += 2; }
  }
  const rows = [];
  const rowMeta = [];
  const pos = (id) => (pose && pose.has(id) ? pose.get(id) : draft.joints.get(id));
  for (const bar of draft.bars.values()) {
    const row = new Array(variables).fill(0);
    const pa = pos(bar.a); const pb = pos(bar.b);
    const dx = pb.x - pa.x; const dy = pb.y - pa.y;
    putGrad(row, bar.a, [dx, dy], varIndex, draft, -1);
    putGrad(row, bar.b, [dx, dy], varIndex, draft, +1);
    rows.push(row);
    rowMeta.push({ kind: 'bar', refId: bar.id });
  }
  const rank = matrixRank(rows, 1e-8);
  const dof = variables - rank;
  const redundant = [];
  for (let i = 0; i < rows.length; i++) {
    const reduced = rows.filter((_, k) => k !== i);
    if (matrixRank(reduced, 1e-8) === rank) redundant.push(rowMeta[i]);
  }
  return { dof, variables, constraints: rows.length, rank, redundant, rowMeta };
}

function putGrad(row, jointId, grad, varIndex, draft, sign) {
  const j = draft.joints.get(jointId);
  if (j.fixed) return;
  const idx = varIndex.get(jointId);
  if (j.rail) {
    const c = Math.cos(j.rail.angle); const s = Math.sin(j.rail.angle);
    row[idx[0]] += sign * (grad[0] * c + grad[1] * s);
  } else {
    row[idx[0]] += sign * grad[0];
    row[idx[1]] += sign * grad[1];
  }
}

// ---------- 冗余表达 vs 矛盾 ----------
export function findRedundant(draft) {
  const seen = new Map();
  const redundant = [];
  for (const bar of draft.bars.values()) {
    const key = [bar.a, bar.b].sort().join('|');
    if (!seen.has(key)) seen.set(key, []);
    seen.get(key).push(bar);
  }
  for (const [, bars] of seen) {
    if (bars.length < 2) continue;
    const lengths = bars.map((b) => b.length);
    const same = lengths.every((L) => Math.abs(L - lengths[0]) < 1e-6);
    for (let i = 1; i < bars.length; i++) {
      redundant.push({
        barId: bars[i].id,
        kind: same ? 'duplicate' : 'conflicting-length',
        message: same
          ? `杆 ${bars[i].id} 与杆 ${bars[0].id} 约束同一对铰且等长：重复表达（冗余，不矛盾）`
          : `杆 ${bars[i].id} 与杆 ${bars[0].id} 约束同一对铰但长度 ${round(bars[i].length)}≠${round(bars[0].length)}：直接矛盾`,
      });
    }
  }
  return redundant;
}

// 最小冲突集：逐杆移除，移除后即可装配的杆都参与冲突
export function minimalConflictSet(draft) {
  const barIds = [...draft.bars.keys()];
  const baseline = assemble(draft);
  if (baseline.ok) return { conflict: false, bars: [], joints: [], message: '' };
  const needed = [];
  for (const id of barIds) {
    const sub = cloneDraft(draft);
    sub.bars.delete(id);
    sub.constraints = sub.constraints.filter((c) => !(c.kind === 'bar' && c.refId === id));
    if (assemble(sub).ok) needed.push(id);
  }
  const joints = new Set();
  for (const id of needed) {
    const b = draft.bars.get(id);
    joints.add(b.a); joints.add(b.b);
  }
  return { conflict: true, bars: needed, joints: [...joints], message: baseline.message, raw: baseline };
}

export function cloneDraft(draft) {
  const d = createDraft();
  for (const [id, j] of draft.joints) d.joints.set(id, { ...j, rail: j.rail ? { ...j.rail } : null });
  for (const [id, b] of draft.bars) d.bars.set(id, { ...b });
  d.constraints = draft.constraints.map((c) => ({ ...c }));
  d.conflicts = draft.conflicts.slice();
  d.redundant = draft.redundant.slice();
  return d;
}

export function clonePose(pose) {
  const m = new Map();
  for (const [k, v] of pose) m.set(k, { x: v.x, y: v.y });
  return m;
}

// ---------- 历史栈（撤销恢复支路） ----------
export class History {
  constructor(limit = 100) { this.stack = []; this.limit = limit; }
  push(state) {
    this.stack.push(JSON.stringify(state, mapReplacer));
    if (this.stack.length > this.limit) this.stack.shift();
  }
  undo() {
    if (!this.stack.length) return null;
    return JSON.parse(this.stack.pop(), mapReviver);
  }
  get depth() { return this.stack.length; }
  clear() { this.stack.length = 0; }
}

export function mapReplacer(key, value) {
  if (value instanceof Map) return { __map: true, entries: [...value] };
  if (value instanceof Set) return { __set: true, entries: [...value] };
  return value;
}
export function mapReviver(key, value) {
  if (value && typeof value === 'object' && value.__map) return new Map(value.entries);
  if (value && typeof value === 'object' && value.__set) return new Set(value.entries);
  return value;
}
