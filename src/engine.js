/**
 * 斗拱装配讲解器 —— 纯领域引擎（无 DOM / 无 WebGL 依赖）
 *
 * 三类彼此独立的依赖关系，绝不在判定中互相替代：
 *   1. 几何通道  corridor：沿 exitDir 平移 retreat 距离时，轴对齐包围盒(AABB)扫掠是否被
 *      其他“当前已装入”的长方体挡住。只做 AABB 区间判断，不是刚体碰撞引擎。
 *   2. 承重支撑  support：supports 映射采用公开样例 fixtures/sample.json 的约定
 *      `supports[被支撑件id] = [支撑件id, ...]`（父/承重件在上游）。拆卸某件时，
 *      若它是某个仍在装的构件的唯一有效支撑（其他永久支撑均已拆、且没有临时支撑），
 *      则禁止拆卸。临时支撑 tempSupports[targetId] 只补偿承重，不参与几何通道。
 *   3. 装配偏序  requires：`requires[件id] = [必须先装入的件id, ...]`，是脚本/教学顺序
 *      元数据。环检测只使用这张图；几何遮挡关系不进入环检测。
 *
 * 浏览器中通过 <script type="module"> 引入，Node 测试直接 import。
 */

export const EPS = 1e-6;
export const TEMP_PROP_PREFIX = 'temp-prop:';

/* ------------------------------------------------------------------ */
/* 状态                                                                */
/* ------------------------------------------------------------------ */

/** 一份可快照的装配状态：installed 记录每件是否在位；tempSupports 记录临时支撑撑住的构件。 */
export function createInitialState(dataset) {
  const installed = {};
  const initialPresent = new Set(dataset.initialPresent || []);
  const initialAbsent = new Set(dataset.initialAbsent || []);
  for (const p of dataset.parts) {
    if (initialAbsent.has(p.id)) installed[p.id] = false;
    else if (initialPresent.size > 0) installed[p.id] = initialPresent.has(p.id);
    else installed[p.id] = true;
  }
  return { installed, tempSupports: {} };
}

export function cloneState(state) {
  return {
    installed: { ...state.installed },
    tempSupports: { ...state.tempSupports },
  };
}

/* ------------------------------------------------------------------ */
/* 数据集归一化与校验                                                    */
/* ------------------------------------------------------------------ */

function isVec3(v) {
  return Array.isArray(v) && v.length === 3 && v.every((n) => Number.isFinite(n));
}

/**
 * 把原始输入（JSON / fetch 来的对象 / 公开最小样例）归一化为引擎数据集。
 * 兼容两种支撑写法：
 *   - 公开约定（推荐）：raw.supports = { childId: [supporterId, ...] }
 *   - 构件自带：part.supports = [childId, ...]（本构件支撑的下游件）
 */
export function normalizeDataset(raw) {
  if (!raw || typeof raw !== 'object') throw new Error('数据集必须是对象');
  const rawParts = Array.isArray(raw.parts) ? raw.parts : null;

  let parts;
  if (rawParts) {
    parts = rawParts.map((p, i) => {
      if (!p || typeof p !== 'object') throw new Error(`第 ${i + 1} 个构件定义无效`);
      if (!p.id || typeof p.id !== 'string') throw new Error(`第 ${i + 1} 个构件缺少 id`);
      const box = p.box
        ? { min: [...p.box.min], max: [...p.box.max] }
        : null;
      if (box) {
        if (!isVec3(box.min) || !isVec3(box.max)) {
          throw new Error(`构件 ${p.id} 的 box.min/max 必须是三维数值数组`);
        }
        for (let a = 0; a < 3; a++) {
          if (box.max[a] < box.min[a]) {
            throw new Error(`构件 ${p.id} 的 box.max[${a}] 小于 min`);
          }
        }
      }
      const exitDir = isVec3(p.exitDir) ? [...p.exitDir] : [0, 1, 0];
      const retreat = Number.isFinite(p.retreat) ? Math.max(0, p.retreat) : 0;
      return {
        id: p.id,
        name: p.name || p.id,
        kind: p.kind || '构件',
        fixed: !!p.fixed,
        color: Array.isArray(p.color) && p.color.length === 3 ? p.color.map(Number) : null,
        box,
        exitDir,
        retreat,
        note: p.note || '',
        // 构件自带的“我支撑谁”出边，稍后并入统一 supports 映射
        supportsOut: Array.isArray(p.supports) ? [...p.supports] : [],
        requiresIn: Array.isArray(p.requires) ? [...p.requires] : [],
      };
    });
  } else {
    // 无 parts 数组：把 supports 映射里出现的所有 id 合成最小构件（公开样例路径）
    const ids = [];
    const pushId = (id) => { if (typeof id === 'string' && !ids.includes(id)) ids.push(id); };
    for (const [child, parents] of Object.entries(raw.supports || {})) {
      pushId(child);
      for (const p of Array.isArray(parents) ? parents : []) pushId(p);
    }
    for (const id of raw.present || []) pushId(id);
    if (raw.remove) pushId(raw.remove);
    parts = ids.map((id) => ({
      id, name: raw.names?.[id] || id, kind: '构件', fixed: false, color: null,
      box: null, exitDir: [0, 1, 0], retreat: 0, note: '',
      supportsOut: [], requiresIn: [],
    }));
  }

  const idSet = new Set(parts.map((p) => p.id));
  if (idSet.size !== parts.length) throw new Error('构件 id 存在重复');
  if (parts.length > 12) throw new Error(`输入要求十二件以内，当前 ${parts.length} 件`);

  // supports[child] -> [supporter]
  const supports = {};
  const addSupport = (child, parent) => {
    if (!idSet.has(child) || !idSet.has(parent)) return;
    if (!supports[child]) supports[child] = [];
    if (!supports[child].includes(parent)) supports[child].push(parent);
  };
  for (const [child, parents] of Object.entries(raw.supports || {})) {
    if (Array.isArray(parents)) for (const parent of parents) addSupport(child, parent);
  }
  for (const p of parts) for (const child of p.supportsOut) addSupport(child, p.id);

  // requires[part] -> [prereq]
  const requires = {};
  const addRequire = (id, req) => {
    if (!idSet.has(id) || !idSet.has(req)) return;
    if (!requires[id]) requires[id] = [];
    if (!requires[id].includes(req)) requires[id].push(req);
  };
  for (const [id, reqs] of Object.entries(raw.requires || {})) {
    if (Array.isArray(reqs)) for (const req of reqs) addRequire(id, req);
  }
  for (const p of parts) for (const req of p.requiresIn) addRequire(p.id, req);

  // 反向索引：childrenOf[parent] = [child]
  const childrenOf = {};
  for (const [child, parents] of Object.entries(supports)) {
    for (const parent of parents) {
      (childrenOf[parent] ||= []).push(child);
    }
  }

  const warnings = [];
  for (const [child, parents] of Object.entries(raw.supports || {})) {
    if (!idSet.has(child)) warnings.push(`supports 中出现未知构件「${child}」`);
    for (const p of Array.isArray(parents) ? parents : []) {
      if (!idSet.has(p)) warnings.push(`supports.${child} 引用了未知支撑件「${p}」`);
    }
  }
  for (const [id, reqs] of Object.entries(raw.requires || {})) {
    if (!idSet.has(id)) warnings.push('requires 中出现未知构件「' + id + '」');
    for (const r of Array.isArray(reqs) ? reqs : []) {
      if (!idSet.has(r)) warnings.push(`requires.${id} 引用了未知前置件「${r}」`);
    }
  }

  const scripts = normalizeScripts(raw.scripts ?? (raw.script ? [raw.script] : []), idSet);

  const dataset = {
    id: raw.id || 'dataset',
    title: raw.title || raw.name || '合成斗拱',
    description: raw.description || '',
    reference: raw.reference || null,
    initialPresent: Array.isArray(raw.initialPresent) ? [...raw.initialPresent] : null,
    initialAbsent: Array.isArray(raw.initialAbsent) ? [...raw.initialAbsent] : null,
    parts,
    partById: Object.fromEntries(parts.map((p) => [p.id, p])),
    supports,
    childrenOf,
    requires,
    scripts,
    warnings,
  };
  dataset.cycle = findCyclePath(dataset);
  dataset.cyclicMembers = cyclicMemberSet(dataset);
  return dataset;
}

function normalizeScripts(rawScripts, idSet) {
  const list = Array.isArray(rawScripts) ? rawScripts : [rawScripts];
  return list.filter(Boolean).map((s, si) => {
    const rawSteps = Array.isArray(s.steps) ? s.steps : (Array.isArray(s) ? s : []);
    const steps = rawSteps.map((st, i) => {
      let action;
      if (st.action && typeof st.action === 'object') action = { ...st.action };
      else if (st.type) action = { type: st.type, id: st.id, target: st.target };
      else if (st.op) action = { type: st.op, id: st.id, target: st.target };
      else throw new Error(`脚本 ${s.id || si} 第 ${i + 1} 步缺少动作定义`);
      if (action.type === 'remove' || action.type === 'install') {
        if (!action.id) throw new Error(`脚本第 ${i + 1} 步缺少 id`);
        if (!idSet.has(action.id)) throw new Error(`脚本第 ${i + 1} 步引用未知构件 ${action.id}`);
      }
      if (action.type === 'addTemp' || action.type === 'removeTemp') {
        if (!action.target) action.target = action.id;
        if (!idSet.has(action.target)) throw new Error(`脚本第 ${i + 1} 步引用未知临时支撑目标 ${action.target}`);
      }
      return { index: i, action, label: st.label || actionLabel(action) };
    });
    return { id: s.id || `script-${si + 1}`, title: s.title || `播放脚本 ${si + 1}`, description: s.description || '', steps };
  });
}

export function actionLabel(action, ds) {
  const nameOf = (id) => ds?.partById?.[id]?.name || id;
  switch (action.type) {
    case 'install': return `装入「${nameOf(action.id)}」`;
    case 'remove': return `拆下「${nameOf(action.id)}」`;
    case 'addTemp': return `为「${nameOf(action.target)}」加临时支撑`;
    case 'removeTemp': return `解除「${nameOf(action.target)}」的临时支撑`;
    default: return action.type;
  }
}

/* ------------------------------------------------------------------ */
/* 几何：轴对齐包围盒 + 轴向扫掠通道                                      */
/* ------------------------------------------------------------------ */

/** 把退出方向归约为轴向运动 { k: 运动轴 0/1/2, s: 沿该轴正/负 }。非轴向返回 null。 */
export function axisMotion(dir) {
  if (!isVec3(dir)) return null;
  let k = -1;
  for (let a = 0; a < 3; a++) {
    if (Math.abs(dir[a]) > EPS) {
      if (k !== -1 && Math.abs(dir[a]) > EPS) return null; // 斜向不在本版 AABB 通道判定范围内
      k = a;
    }
  }
  if (k === -1) return null;
  return { k, s: dir[k] >= 0 ? 1 : -1 };
}

/**
 * 判断构件 part 沿 exitDir 平移 retreat 的退让通道。
 * obstacles：当前在位的其他构件定义（需含 box）。
 *
 * 对每个障碍：
 *  - 两个垂直轴上 AABB 投影必须都有正重叠（否则扫掠截面从旁边经过，不挡）；
 *  - 运动轴上把“中心距 + 半长和”写成区间，求首次接触时间 contactT（平移距离单位）；
 *  - 重叠深度超过 EPS 的区间起点 penStart 早于 retreat 即判定通道不足。
 * 返回每个遮挡件的首次接触距离与缺口，供 UI 量化展示。
 */
export function analyzeCorridor(part, obstacles, opts = {}) {
  const eps = opts.eps ?? EPS;
  const required = Number.isFinite(part.retreat) ? part.retreat : 0;
  const motion = part.box ? axisMotion(part.exitDir) : null;
  const base = {
    hasGeometry: !!(part.box && motion && required > 0),
    ok: true,
    required,
    direction: part.exitDir ? [...part.exitDir] : [0, 1, 0],
    axis: motion,
    blockers: [],
    firstContact: Infinity,
    sweptBox: null,
  };
  if (!base.hasGeometry) return base;

  const { k, s } = motion;
  const pmin = part.box.min;
  const pmax = part.box.max;
  const r = required;

  // 扫掠体（起点姿态与退到 r 处姿态的 AABB 并集），供渲染半透明通道
  const endMin = [...pmin];
  const endMax = [...pmax];
  endMin[k] += s * r;
  endMax[k] += s * r;
  base.sweptBox = {
    min: [Math.min(pmin[0], endMin[0]), Math.min(pmin[1], endMin[1]), Math.min(pmin[2], endMin[2])],
    max: [Math.max(pmax[0], endMax[0]), Math.max(pmax[1], endMax[1]), Math.max(pmax[2], endMax[2])],
  };

  for (const q of obstacles || []) {
    if (!q?.box || q.id === part.id) continue;
    let perpOverlap = true;
    for (let j = 0; j < 3; j++) {
      if (j === k) continue;
      const overlap = Math.min(pmax[j], q.box.max[j]) - Math.max(pmin[j], q.box.min[j]);
      if (overlap <= eps) { perpOverlap = false; break; }
    }
    if (!perpOverlap) continue;

    const pc = (pmin[k] + pmax[k]) / 2;
    const ph = (pmax[k] - pmin[k]) / 2;
    const qc = (q.box.min[k] + q.box.max[k]) / 2;
    const qh = (q.box.max[k] - q.box.min[k]) / 2;
    const H = ph + qh; // 运动轴上两盒半长之和
    const Delta = pc - qc;

    // 接触（含贴面）区间：|Delta + s*t| <= H, t>=0
    let tLo;
    let tHi;
    if (s === 1) { tLo = -H - Delta; tHi = H - Delta; }
    else { tLo = Delta - H; tHi = Delta + H; }
    if (tHi <= eps) continue; // 障碍完全在运动反方向
    const contactT = Math.max(0, tLo);

    // 穿透深度 > eps 的区间（把 H 收缩 eps）
    const He = Math.max(0, H - eps);
    const penLo = s === 1 ? -He - Delta : Delta - He;
    const penStart = Math.max(0, penLo);

    const blocks = penStart < r; // 在需要的退让行程内发生穿透
    if (blocks) base.ok = false;
    base.blockers.push({
      id: q.id,
      name: q.name || q.id,
      contactT: round3(contactT),
      penetrationStart: round3(penStart),
      shortfall: round3(Math.max(0, r - contactT)),
      blocks,
    });
    if (contactT < base.firstContact) base.firstContact = contactT;
  }

  base.blockers.sort((a, b) => a.contactT - b.contactT);
  if (Number.isFinite(base.firstContact)) base.firstContact = round3(base.firstContact);
  else base.firstContact = null;
  return base;
}

function round3(n) { return Math.round(n * 1000) / 1000; }

/* ------------------------------------------------------------------ */
/* 承重支撑 + 临时支撑                                                  */
/* ------------------------------------------------------------------ */

/** 某构件当前的有效支撑：仍在位的永久支撑 + 指向它的临时支撑。 */
export function activeSupporters(dataset, state, childId) {
  const permanent = (dataset.supports[childId] || []).filter((pid) => state.installed[pid]);
  const temp = !!state.tempSupports[childId];
  return { permanent, temp, count: permanent.length + (temp ? 1 : 0) };
}

/**
 * 拆卸 id 的承重冲突清单：它作为支撑件支撑着的、仍在位的每个 child，
 * 若拆掉 id 后 child 没有任何其他有效支撑，就产生一条唯一支撑冲突。
 */
export function removalSupportBlocks(dataset, state, id) {
  const blocks = [];
  for (const childId of dataset.childrenOf[id] || []) {
    if (!state.installed[childId]) continue; // 上方件已拆，不再有承重问题
    const others = (dataset.supports[childId] || []).filter(
      (pid) => pid !== id && state.installed[pid],
    );
    const hasProp = !!state.tempSupports[childId];
    if (others.length === 0 && !hasProp) {
      blocks.push({
        kind: 'support-sole',
        supporter: id,
        child: childId,
        childName: dataset.partById[childId]?.name || childId,
        code: `blocked-unsupported-${childId}`,
        message: `「${dataset.partById[id]?.name || id}」是「${dataset.partById[childId]?.name || childId}」的唯一有效支撑`,
      });
    }
  }
  return blocks;
}

/**
 * 全场承重体检：
 *   unsupported ：在位但没有任何有效支撑（永久或临时）的构件；
 *   tempActive  ：当前挂有临时支撑且仍在位的构件（无论永久支撑是否还在）；
 *   tempOnly    ：有效支撑只剩临时支撑的构件（临时撑正在独立承重）；
 *   tempProps   ：状态中全部临时支撑目标（可能含目标已拆的遗留撑）。
 */
export function loadDiagnostics(dataset, state) {
  const unsupported = [];
  const tempActive = [];
  const tempOnly = [];
  for (const p of dataset.parts) {
    if (p.fixed || !state.installed[p.id]) continue;
    const sup = activeSupporters(dataset, state, p.id);
    if (sup.count === 0) unsupported.push(p.id);
    if (state.tempSupports[p.id]) {
      tempActive.push(p.id);
      if (sup.permanent.length === 0) tempOnly.push(p.id);
    }
  }
  return {
    unsupported,
    tempActive,
    tempOnly,
    tempProps: Object.keys(state.tempSupports),
    // 向后兼容的命名：UI/测试中的“临时支撑中的构件”
    heldByTemp: tempActive,
  };
}

/* ------------------------------------------------------------------ */
/* 装配偏序环检测（只使用 requires 图）                                  */
/* ------------------------------------------------------------------ */

function requiresAdjacency(dataset) {
  const adj = new Map();
  for (const p of dataset.parts) adj.set(p.id, []);
  for (const [id, reqs] of Object.entries(dataset.requires)) {
    if (!adj.has(id)) adj.set(id, []);
    for (const req of reqs) {
      if (!adj.has(req)) adj.set(req, []);
      // 边：前置件 req -> 依赖件 id（装配顺序方向）
      adj.get(req).push(id);
    }
  }
  return adj;
}

/** DFS 找到一条有向环，返回环上 id（按环的行进顺序）；无环返回 null。 */
export function findCyclePath(dataset) {
  const adj = requiresAdjacency(dataset);
  const color = new Map(); // 0 未访问 1 在栈 2 完成
  const stack = [];
  let cycle = null;
  const dfs = (u) => {
    color.set(u, 1);
    stack.push(u);
    for (const v of adj.get(u) || []) {
      if (color.get(v) === 1) {
        const start = stack.indexOf(v);
        cycle = stack.slice(start);
        return true;
      }
      if (!color.get(v) && dfs(v)) return true;
    }
    stack.pop();
    color.set(u, 2);
    return false;
  };
  for (const id of adj.keys()) {
    if (!color.get(id) && dfs(id)) break;
  }
  return cycle;
}

/** Tarjan SCC：返回所有处于有向环内（含自环）的构件 id 集合（排序）。 */
export function cyclicMemberSet(dataset) {
  const adj = requiresAdjacency(dataset);
  const index = new Map();
  const low = new Map();
  const onStack = new Set();
  const stack = [];
  let seq = 0;
  const cyclic = new Set();
  const strongConnect = (u) => {
    index.set(u, seq); low.set(u, seq); seq++;
    stack.push(u); onStack.add(u);
    for (const v of adj.get(u) || []) {
      if (!index.has(v)) { strongConnect(v); low.set(u, Math.min(low.get(u), low.get(v))); }
      else if (onStack.has(v)) low.set(u, Math.min(low.get(u), index.get(v)));
    }
    if (low.get(u) === index.get(u)) {
      const comp = [];
      let w;
      do { w = stack.pop(); onStack.delete(w); comp.push(w); } while (w !== u);
      if (comp.length > 1 || (adj.get(u) || []).includes(u)) {
        for (const id of comp) cyclic.add(id);
      }
    }
  };
  for (const id of adj.keys()) if (!index.has(id)) strongConnect(id);
  return [...cyclic].sort();
}

/** Kahn 拓扑序（前置在前）；有环时 order 为可排序前缀，cycle 为环内成员。 */
export function topologicalOrder(dataset) {
  const adj = requiresAdjacency(dataset);
  const indeg = new Map();
  for (const id of adj.keys()) indeg.set(id, 0);
  for (const [u, vs] of adj) for (const v of vs) indeg.set(v, (indeg.get(v) || 0) + 1);
  const queue = [...indeg.keys()].filter((id) => indeg.get(id) === 0).sort();
  const order = [];
  while (queue.length) {
    const u = queue.shift();
    order.push(u);
    for (const v of adj.get(u) || []) {
      indeg.set(v, indeg.get(v) - 1);
      if (indeg.get(v) === 0) queue.push(v);
    }
    queue.sort();
  }
  const cycle = cyclicMemberSet(dataset);
  return { order, cycle, acyclic: cycle.length === 0 };
}

/* ------------------------------------------------------------------ */
/* 动作校验与状态迁移                                                    */
/* ------------------------------------------------------------------ */

function installedObstacles(dataset, state, excludeId) {
  return dataset.parts.filter((p) => state.installed[p.id] && p.id !== excludeId);
}

/**
 * 校验一个动作（不改状态）。成功返回 { ok:true, channel? }；
 * 失败返回 { ok:false, code, message, channel?, supportBlocks? }，
 * 几何与承重两类分析都会附上，便于 UI 同时展示全部原因。
 */
export function evaluateAction(dataset, state, action) {
  if (!action || typeof action.type !== 'string') return fail('BAD_ACTION', '动作格式无效');
  const { type } = action;

  if (type === 'addTemp' || type === 'removeTemp') {
    const target = action.target || action.id;
    const p = dataset.partById[target];
    if (!p) return fail('UNKNOWN_PART', `未知构件「${target}」`);
    if (type === 'addTemp') {
      if (!state.installed[target]) return fail('TARGET_NOT_INSTALLED', `「${p.name}」不在位，无法对其设置临时支撑`);
      if (state.tempSupports[target]) {
        return { ok: true, duplicate: true, message: `「${p.name}」已有临时支撑` };
      }
      return { ok: true };
    }
    // 解除临时支撑：允许目标构件已被拆走（清理遗留撑状态），只要确有支撑记录
    if (!state.tempSupports[target]) {
      return fail('NO_TEMP_SUPPORT', `「${p.name}」当前没有临时支撑`);
    }
    return { ok: true };
  }

  const id = action.id;
  const part = dataset.partById[id];
  if (!part) return fail('UNKNOWN_PART', `未知构件「${id}」`);

  if (part.fixed) return fail('FIXED_ANCHOR', `「${part.name}」是固定基座，不参与装入/拆下`);

  if (type === 'remove') {
    if (!state.installed[id]) return fail('NOT_INSTALLED', `「${part.name}」当前不在装配位`);
    const channel = analyzeCorridor(part, installedObstacles(dataset, state, id));
    const supportBlocks = removalSupportBlocks(dataset, state, id);
    const channelOk = channel.ok;
    const supportOk = supportBlocks.length === 0;
    if (channelOk && supportOk) return { ok: true, channel };
    const reasons = [];
    if (!channelOk) {
      reasons.push({ kind: 'channel', message: `退让通道不足：需要退让 ${fmt(channel.required)}，最先接触距离仅 ${fmt(channel.firstContact ?? 0)}` });
    }
    if (!supportOk) reasons.push({ kind: 'support', message: supportBlocks[0].message });
    const code = !channelOk ? 'BLOCKED_CHANNEL' : supportBlocks[0].code;
    return { ok: false, code, message: reasons.map((r) => r.message).join('；'), reasons, channel, supportBlocks };
  }

  if (type === 'install') {
    if (state.installed[id]) return fail('ALREADY_INSTALLED', `「${part.name}」已经在装配位`);
    const channel = analyzeCorridor(part, dataset.parts.filter((p) => state.installed[p.id]));
    if (!channel.ok) {
      return {
        ok: false, code: 'BLOCKED_CHANNEL',
        message: `装入通道被遮挡：沿反向退回方向同样存在 AABB 遮挡`,
        reasons: [{ kind: 'channel', message: `装入路径通道不足：需要退让 ${fmt(channel.required)}，最先接触距离仅 ${fmt(channel.firstContact ?? 0)}` }],
        channel, supportBlocks: [],
      };
    }
    return { ok: true, channel };
  }

  return fail('BAD_ACTION', `不支持的动作类型「${type}」`);
}

function fail(code, message, extra = {}) {
  return { ok: false, code, message, ...extra };
}

function fmt(n) { return Number.isFinite(n) ? String(Math.round(n * 100) / 100) : '∞'; }

/** 校验并返回新状态（纯函数）。失败时不返回 state。 */
export function applyAction(dataset, state, action) {
  const verdict = evaluateAction(dataset, state, action);
  if (!verdict.ok) return verdict;
  const next = cloneState(state);
  if (action.type === 'remove') next.installed[action.id] = false;
  else if (action.type === 'install') next.installed[action.id] = true;
  else if (action.type === 'addTemp') next.tempSupports[action.target || action.id] = true;
  else if (action.type === 'removeTemp') delete next.tempSupports[action.target || action.id];
  return { ...verdict, state: next };
}

/* ------------------------------------------------------------------ */
/* 下一步可操作列表                                                      */
/* ------------------------------------------------------------------ */

/**
 * 计算每个构件当前的操作可行性，以及三个列表：
 *   removable ：当前在位且“可以拆下”的构件 id（通道 + 承重均通过）
 *   installable：当前不在位且“可以装入”的构件 id（装入通道通过）
 *   operable  ：上述两者按数据集顺序合并（即“下一步可操作列表”）
 * 固定基座不进入列表。承重悬空等诊断单独给出，不与操作许可混为一谈。
 */
export function computeOperability(dataset, state) {
  const perPart = {};
  const removable = [];
  const installable = [];
  const operable = [];

  for (const p of dataset.parts) {
    if (p.fixed) {
      perPart[p.id] = { id: p.id, name: p.name, fixed: true, installed: true };
      continue;
    }
    const installed = !!state.installed[p.id];
    if (installed) {
      const channel = analyzeCorridor(p, installedObstacles(dataset, state, p.id));
      const supportBlocks = removalSupportBlocks(dataset, state, p.id);
      const allowed = channel.ok && supportBlocks.length === 0;
      perPart[p.id] = {
        id: p.id, name: p.name, fixed: false, installed: true,
        canRemove: allowed,
        remove: { allowed, channel, supportBlocks },
      };
      if (allowed) { removable.push(p.id); operable.push(p.id); }
    } else {
      const channel = analyzeCorridor(p, dataset.parts.filter((q) => state.installed[q.id]));
      const allowed = channel.ok;
      perPart[p.id] = {
        id: p.id, name: p.name, fixed: false, installed: false,
        canInstall: allowed,
        install: { allowed, channel },
      };
      if (allowed) { installable.push(p.id); operable.push(p.id); }
    }
  }

  const diag = loadDiagnostics(dataset, state);
  return {
    perPart,
    removable,
    installable,
    operable,
    unsupported: diag.unsupported,
    tempActive: diag.tempActive,
    tempOnly: diag.tempOnly,
    tempProps: diag.tempProps,
    heldByTemp: diag.heldByTemp,
  };
}

/* ------------------------------------------------------------------ */
/* 脚本播放校验（供播放器与测试共用）                                     */
/* ------------------------------------------------------------------ */

/** 从 fromIndex 开始逐条校验脚本；遇到第一条失效步骤即显式停下并返回详情。 */
export function evaluateScript(dataset, state, script, fromIndex = 0) {
  const steps = script.steps || script;
  let s = cloneState(state);
  const results = [];
  for (let i = fromIndex; i < steps.length; i++) {
    const step = steps[i];
    const action = step.action || step;
    const res = applyAction(dataset, s, action);
    if (!res.ok) {
      results.push({ index: i, step, ok: false, code: res.code, message: res.message });
      return { ok: false, firstFailure: i, results, state: s };
    }
    s = res.state;
    results.push({ index: i, step, ok: true });
  }
  return { ok: true, firstFailure: null, results, state: s };
}

/**
 * 带历史栈的装配仓库：UI 与测试都通过它改状态。
 * 每次成功动作记录动作前快照；undo 恢复完整快照（构件在位状态 + 临时支撑状态）。
 */
export class AssemblyStore {
  constructor(dataset, state) {
    this.dataset = dataset;
    this.state = state ? cloneState(state) : createInitialState(dataset);
    this.past = [];
    this.future = [];
    this._listeners = new Set();
  }

  subscribe(fn) { this._listeners.add(fn); return () => this._listeners.delete(fn); }
  emit(event) { for (const fn of this._listeners) fn(event || {}); }

  get canUndo() { return this.past.length > 0; }
  get canRedo() { return this.future.length > 0; }

  dispatch(action) {
    const res = applyAction(this.dataset, this.state, action);
    if (!res.ok) { this.emit({ type: 'rejected', action, result: res }); return res; }
    this.past.push(cloneState(this.state));
    if (this.past.length > 200) this.past.shift();
    this.future = [];
    this.state = res.state;
    this.emit({ type: 'action', action, result: res });
    return res;
  }

  undo() {
    if (!this.past.length) return { ok: false, code: 'NOTHING_TO_UNDO', message: '没有可撤销的操作' };
    this.future.push(cloneState(this.state));
    this.state = this.past.pop();
    this.emit({ type: 'undo' });
    return { ok: true };
  }

  redo() {
    if (!this.future.length) return { ok: false, code: 'NOTHING_TO_REDO', message: '没有可重做的操作' };
    this.past.push(cloneState(this.state));
    this.state = this.future.pop();
    this.emit({ type: 'redo' });
    return { ok: true };
  }

  reset() {
    this.past.push(cloneState(this.state));
    this.future = [];
    this.state = createInitialState(this.dataset);
    this.emit({ type: 'reset' });
    return { ok: true };
  }

  operability() { return computeOperability(this.dataset, this.state); }
}
