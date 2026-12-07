// src/core.mjs
// 运输箱二维有限候选铺装原型（原创虚构输入，不代表任何实际运输标准）。
//
// 约束模型（全部为整数坐标轴对齐矩形，半开区间，边界接触不算重叠）：
//   1. 每个物件恰好选择输入 candidates 中的一个候选（candidateIndex 为原数组下标）；
//      候选已绑定 boxId / x / y / rotation，rotation 只允许 0 或 90（90 度交换宽高）。
//   2. 占地不得越出箱内矩形，不得与 blocked 禁放矩形内部相交。
//   3. 同箱两物件：不得重叠；且沿 x 或 y 至少一个轴的净分离 >= max(两者 gap)。
//      gap 取最大值而非相加，一个轴满足即可。
//   4. 每箱重量 = 箱内物件 weight 之和（不含空箱重），不得超过 maxWeight。
//   5. 每箱质心（按旋转后矩形中心加权，未舍入）必须落在 balance 闭矩形内，边界可取等；
//      空箱不检查质心。
//   6. incompatibleGroups 中配对的两个组的任何物件不得同箱。
//   7. input.fixed: { itemId: candidateIndex } 为用户固定条件，搜索时强制使用该候选，
//      绝不悄悄移动；固定项之间或固定项与约束冲突时直接给出 [固定] 原因。
//
// 优化目标：先最小化非空箱数 boxesUsed；箱数相同时，把每个布局的放置三元组
// (boxId, itemId, candidateIndex) 排序成序列，取字典序最小者。
// 规模上限 8 物件 / 6 候选 / 4 箱，因此采用确定性 DFS 穷举全部候选组合，
// 不使用随机搜索，结果可重跑复现。

const TAG = {
  input: '【输入】',
  fixed: '【固定】',
  candidate: '【候选】',
  boundary: '【边界】',
  blocked: '【禁放】',
  collision: '【碰撞】',
  gap: '【间距】',
  group: '【组配对】',
  weight: '【重量】',
  com: '【质心】',
  search: '【搜索】',
};

const CATEGORY_LABEL = {
  boundary: '越箱边界',
  blocked: '碰到禁放矩形',
  collision: '矩形重叠',
  gap: 'gap 间距不足',
  group: '不相容组同箱',
  weight: '箱重超过 maxWeight',
  com: '质心超出 balance 矩形',
  candidate: '候选本身不可用',
};

function fmtNum(n) {
  if (Number.isInteger(n)) return String(n);
  return String(Math.round(n * 1e6) / 1e6);
}

// 旋转后占地矩形。x/y 是候选给出的位姿原点（旋转后的左上角），90 度仅交换宽高。
export function candidateRect(item, cand) {
  const rotated = cand.rotation === 90;
  const w = rotated ? item.height : item.width;
  const h = rotated ? item.width : item.height;
  return { x: cand.x, y: cand.y, w, h, cx: cand.x + w / 2, cy: cand.y + h / 2 };
}

// 半开矩形重叠判定：仅在任一轴上“严格相交”才算重叠；边界相等（接触）返回 false。
export function rectsOverlap(a, b) {
  return (
    a.x < b.x + b.w &&
    a.x + a.w > b.x &&
    a.y < b.y + b.h &&
    a.y + a.h > b.y
  );
}

// 两个半开区间 [s1,e1)、[s2,e2) 之间的净距离；相交（或恰好接触）时为 0。
function intervalGap(s1, e1, s2, e2) {
  if (e1 <= s2) return s2 - e1;
  if (e2 <= s1) return s1 - e2;
  return 0;
}

export function axisSeparation(a, b) {
  return {
    x: intervalGap(a.x, a.x + a.w, b.x, b.x + b.w),
    y: intervalGap(a.y, a.y + a.h, b.y, b.y + b.h),
  };
}

// 把多种可能的 incompatibleGroups 写法归一化为无序组对列表。
// 支持：[["dry","wet"]]、[["a","b","c"]]（组内两两不相容）、
// [{"a":"dry","b":"wet"}]、[{"groups":["dry","wet"]}]、
// {"dry":["wet"]} 以及 ["dry|wet"] 之类字符串。
export function normalizeIncompatibleGroups(raw) {
  const pairs = [];
  const seen = new Set();
  const add = (g1, g2) => {
    if (g1 === null || g1 === undefined || g2 === null || g2 === undefined) return;
    const a = String(g1).trim();
    const b = String(g2).trim();
    if (!a || !b || a === b) return;
    const key = [a, b].sort().join('\u0000');
    if (seen.has(key)) return;
    seen.add(key);
    pairs.push([a, b]);
  };
  const addAllPairs = (list) => {
    const gs = list.filter((g) => typeof g === 'string' && g.trim() !== '');
    for (let i = 0; i < gs.length; i++) {
      for (let j = i + 1; j < gs.length; j++) add(gs[i], gs[j]);
    }
  };
  if (Array.isArray(raw)) {
    for (const entry of raw) {
      if (Array.isArray(entry)) {
        addAllPairs(entry);
      } else if (entry && typeof entry === 'object') {
        if (Array.isArray(entry.groups)) addAllPairs(entry.groups);
        else if (Array.isArray(entry.pair)) addAllPairs(entry.pair);
        else if (typeof entry.group === 'string' && Array.isArray(entry.with)) {
          addAllPairs([entry.group, ...entry.with]);
        } else {
          const a = entry.a ?? entry.groupA ?? entry.group1 ?? entry.left ?? entry.x;
          const b = entry.b ?? entry.groupB ?? entry.group2 ?? entry.right ?? entry.y;
          if (a !== undefined && b !== undefined) add(a, b);
        }
      } else if (typeof entry === 'string') {
        const parts = entry.split(/\s*[|/、,，;；]\s*/);
        if (parts.length === 2) add(parts[0], parts[1]);
      }
    }
  } else if (raw && typeof raw === 'object') {
    for (const [k, v] of Object.entries(raw)) {
      if (Array.isArray(v)) for (const g of v) add(k, g);
      else if (typeof v === 'string') add(k, v);
    }
  }
  return pairs;
}

function isPosInt(v) {
  return typeof v === 'number' && Number.isInteger(v) && v > 0;
}

function isNonNegNum(v) {
  return typeof v === 'number' && Number.isFinite(v) && v >= 0;
}

// 结构性校验：返回 { ok, errors, boxes, items, boxById, groupPairKeys, fixed }。
function validateInput(input) {
  const errors = [];
  if (!input || typeof input !== 'object' || Array.isArray(input)) {
    return { ok: false, errors: [TAG.input + '输入必须是包含 boxes 与 items 的对象。'] };
  }
  if (!Array.isArray(input.boxes)) {
    errors.push(TAG.input + '缺少 boxes 数组。');
  }
  if (!Array.isArray(input.items)) {
    errors.push(TAG.input + '缺少 items 数组。');
  }
  if (errors.length) return { ok: false, errors };

  const boxes = [];
  const boxById = new Map();
  for (const b of input.boxes) {
    if (!b || typeof b !== 'object') {
      errors.push(TAG.input + 'boxes 中存在非对象条目。');
      continue;
    }
    if (typeof b.id !== 'string' || b.id.trim() === '') {
      errors.push(TAG.input + '箱缺少有效 id。');
      continue;
    }
    if (boxById.has(b.id)) {
      errors.push(TAG.input + `箱 id 重复：'${b.id}'。`);
      continue;
    }
    if (!isPosInt(b.width) || !isPosInt(b.height)) {
      errors.push(TAG.input + `箱 '${b.id}' 的 width/height 必须是正整数。`);
      continue;
    }
    if (!isNonNegNum(b.maxWeight)) {
      errors.push(TAG.input + `箱 '${b.id}' 的 maxWeight 必须是非负数值。`);
      continue;
    }
    let balance = null;
    if (b.balance !== undefined && b.balance !== null) {
      const bl = b.balance;
      if (
        !bl || typeof bl !== 'object' ||
        !Number.isInteger(bl.x) || !Number.isInteger(bl.y) ||
        !isPosInt(bl.width) || !isPosInt(bl.height)
      ) {
        errors.push(TAG.input + `箱 '${b.id}' 的 balance 必须是整数矩形 {x,y,width,height}。`);
        continue;
      }
      balance = { x: bl.x, y: bl.y, width: bl.width, height: bl.height };
    } else {
      // 未声明 balance 时以整个箱内区域为允许质心范围（宽松兜底）。
      balance = { x: 0, y: 0, width: b.width, height: b.height };
    }
    const blocked = [];
    for (const [i, r] of (Array.isArray(b.blocked) ? b.blocked : []).entries()) {
      if (
        !r || typeof r !== 'object' ||
        !Number.isInteger(r.x) || !Number.isInteger(r.y) ||
        !isPosInt(r.width) || !isPosInt(r.height)
      ) {
        errors.push(TAG.input + `箱 '${b.id}' 的 blocked[${i}] 必须是整数矩形。`);
        continue;
      }
      blocked.push({ x: r.x, y: r.y, width: r.width, height: r.height });
    }
    const box = { id: b.id, width: b.width, height: b.height, maxWeight: b.maxWeight, balance, blocked };
    boxes.push(box);
    boxById.set(box.id, box);
  }

  const items = [];
  const itemById = new Map();
  for (const it of input.items) {
    if (!it || typeof it !== 'object') {
      errors.push(TAG.input + 'items 中存在非对象条目。');
      continue;
    }
    if (typeof it.id !== 'string' || it.id.trim() === '') {
      errors.push(TAG.input + '物件缺少有效 id。');
      continue;
    }
    if (itemById.has(it.id)) {
      errors.push(TAG.input + `物件 id 重复：'${it.id}'。`);
      continue;
    }
    if (!isPosInt(it.width) || !isPosInt(it.height)) {
      errors.push(TAG.input + `物件 '${it.id}' 的 width/height 必须是正整数。`);
      continue;
    }
    if (!isNonNegNum(it.weight)) {
      errors.push(TAG.input + `物件 '${it.id}' 的 weight 必须是非负数值。`);
      continue;
    }
    const gap = it.gap === undefined || it.gap === null ? 0 : it.gap;
    if (!isNonNegNum(gap)) {
      errors.push(TAG.input + `物件 '${it.id}' 的 gap 必须是非负数值。`);
      continue;
    }
    if (!Array.isArray(it.candidates)) {
      errors.push(TAG.input + `物件 '${it.id}' 缺少 candidates 数组。`);
      continue;
    }
    const item = {
      id: it.id,
      width: it.width,
      height: it.height,
      weight: it.weight,
      gap,
      group: typeof it.group === 'string' && it.group.trim() !== '' ? it.group : null,
      candidates: it.candidates,
    };
    items.push(item);
    itemById.set(item.id, item);
  }

  if (errors.length) return { ok: false, errors };

  const groupPairs = normalizeIncompatibleGroups(input.incompatibleGroups);
  const groupPairKeys = new Set(groupPairs.map(([a, b]) => [a, b].sort().join('\u0000')));

  // fixed 兼容对象映射与 [{itemId,candidateIndex}] 数组两种写法。
  const fixed = {};
  const rawFixed = input.fixed;
  if (rawFixed && typeof rawFixed === 'object' && !Array.isArray(rawFixed)) {
    for (const [k, v] of Object.entries(rawFixed)) {
      if (v === null || v === undefined) continue; // 显式取消固定
      fixed[k] = v;
    }
  } else if (Array.isArray(rawFixed)) {
    for (const f of rawFixed) {
      if (f && typeof f === 'object' && typeof f.itemId === 'string') fixed[f.itemId] = f.candidateIndex;
    }
  }

  for (const itemId of Object.keys(fixed)) {
    if (!itemById.has(itemId)) {
      errors.push(TAG.fixed + `固定条件引用了不存在的物件 '${itemId}'；固定候选不可被优化器移动。`);
    }
  }
  if (errors.length) return { ok: false, errors };

  return { ok: true, boxes, items, boxById, itemById, groupPairKeys, fixed };
}

function groupConflict(groupPairKeys, g1, g2) {
  if (!g1 || !g2 || g1 === g2) return false;
  return groupPairKeys.has([g1, g2].sort().join('\u0000'));
}

// 分析单个候选的静态可用性（不依赖其他物件）。
function analyzeCandidate(item, itemIndex, cand, index, boxById) {
  const problems = [];
  if (!cand || typeof cand !== 'object') {
    return { item, itemIndex, index, cand: null, box: null, rect: null, problems: [{ code: 'candidate', message: `${TAG.candidate}物件 '${item.id}' 候选 #${index} 不是对象。` }] };
  }
  if (cand.rotation !== 0 && cand.rotation !== 90) {
    problems.push({
      code: 'candidate',
      message: `${TAG.candidate}物件 '${item.id}' 候选 #${index} 的 rotation=${fmtNum(cand.rotation)} 非法，只允许 0 或 90。`,
    });
  }
  if (!Number.isInteger(cand.x) || !Number.isInteger(cand.y)) {
    problems.push({
      code: 'candidate',
      message: `${TAG.candidate}物件 '${item.id}' 候选 #${index} 的 x/y 必须是整数（收到 x=${fmtNum(cand.x)}, y=${fmtNum(cand.y)}）。`,
    });
  }
  const box = boxById.get(cand.boxId);
  if (!box) {
    problems.push({
      code: 'candidate',
      message: `${TAG.candidate}物件 '${item.id}' 候选 #${index} 引用了不存在的箱 '${String(cand.boxId)}'。`,
    });
    return { item, itemIndex, index, cand, box: null, rect: null, problems };
  }
  let rect = null;
  if (cand.rotation === 0 || cand.rotation === 90) rect = candidateRect(item, cand);
  if (rect && Number.isInteger(cand.x) && Number.isInteger(cand.y)) {
    const out =
      rect.x < 0 || rect.y < 0 ||
      rect.x + rect.w > box.width || rect.y + rect.h > box.height;
    if (out) {
      problems.push({
        code: 'boundary',
        message:
          `${TAG.boundary}物件 '${item.id}' 候选 #${index}（箱 '${box.id}' @ (${cand.x},${cand.y}) rotation=${cand.rotation}，` +
          `旋转后占地 ${rect.w}×${rect.h}）越出箱内 ${box.width}×${box.height}：` +
          `范围 x[${rect.x},${rect.x + rect.w}) y[${rect.y},${rect.y + rect.h})。`,
      });
    }
    for (const bl of box.blocked) {
      const br = { x: bl.x, y: bl.y, w: bl.width, h: bl.height };
      if (rectsOverlap(rect, br)) {
        problems.push({
          code: 'blocked',
          message:
            `${TAG.blocked}物件 '${item.id}' 候选 #${index}（箱 '${box.id}' @ (${cand.x},${cand.y})）与禁放矩形 ` +
            `x[${bl.x},${bl.x + bl.width}) y[${bl.y},${bl.y + bl.height}) 内部相交（占地 x[${rect.x},${rect.x + rect.w}) ` +
            `y[${rect.y},${rect.y + rect.h})）；仅边界接触允许。`,
        });
      }
    }
  }
  return { item, itemIndex, index, cand, box, rect, problems };
}

function compareTriple(a, b) {
  if (a[0] !== b[0]) return a[0] < b[0] ? -1 : 1;
  if (a[1] !== b[1]) return a[1] < b[1] ? -1 : 1;
  return a[2] - b[2];
}

function lexLess(seqA, seqB) {
  const len = Math.min(seqA.length, seqB.length);
  for (let i = 0; i < len; i++) {
    const c = compareTriple(seqA[i], seqB[i]);
    if (c !== 0) return c < 0;
  }
  return seqA.length < seqB.length;
}

// 主入口：返回 { placements, boxesUsed, errors, search }。
export function planPacking(input) {
  const v = validateInput(input);
  if (!v.ok) {
    return { placements: [], boxesUsed: 0, errors: v.errors, search: { stage: 'validation', exhaustive: false } };
  }
  const { items, boxById, groupPairKeys, fixed } = v;
  const n = items.length;

  // 固定下标合法性（引用不存在的下标直接指出，不进入搜索）。
  for (const item of items) {
    if (!Object.prototype.hasOwnProperty.call(fixed, item.id)) continue;
    const k = fixed[item.id];
    if (!Number.isInteger(k) || k < 0 || k >= item.candidates.length) {
      return {
        placements: [],
        boxesUsed: 0,
        errors: [
          `${TAG.fixed}物件 '${item.id}' 的固定候选下标 ${String(k)} 无效：该物件只有 ${item.candidates.length} 个候选（下标 0..${item.candidates.length - 1}）。固定候选不会被优化器移动。`,
        ],
        search: { stage: 'fixed-validation', exhaustive: false, itemCount: n },
      };
    }
  }

  const analyzed = items.map((item, ii) =>
    item.candidates.map((cand, ci) => analyzeCandidate(item, ii, cand, ci, boxById)),
  );

  // 每个物件的搜索域：未固定物件排除静态不可用候选；固定物件强制其下标（即使该候选
  // 本身越界/碰禁放，也带入搜索并在扩展点拒绝，以便给出固定冲突的直接原因）。
  const domains = [];
  const fixedChoice = new Set(); // 被固定的 (itemIndex, candidateIndex)
  for (let ii = 0; ii < n; ii++) {
    const item = items[ii];
    if (Object.prototype.hasOwnProperty.call(fixed, item.id)) {
      const k = fixed[item.id];
      fixedChoice.add(`${ii}:${k}`);
      domains.push([analyzed[ii][k]]);
    } else {
      domains.push(analyzed[ii].filter((d) => d.problems.length === 0));
    }
  }

  const stats = {
    stage: 'search',
    algorithm: 'deterministic-exhaustive-dfs',
    exhaustive: true,
    itemCount: n,
    boxCount: v.boxes.length,
    candidateCount: items.reduce((s, it) => s + it.candidates.length, 0),
    domainSizes: domains.map((d) => d.length),
    combinations: domains.reduce((s, d) => s * d.length, 1),
    nodes: 0,
    leaves: 0,
    feasible: 0,
    counts: { boundary: 0, blocked: 0, collision: 0, gap: 0, group: 0, weight: 0, com: 0, candidate: 0 },
    staticRejected: { boundary: 0, blocked: 0, candidate: 0 },
    examples: { boundary: [], blocked: [], collision: [], gap: [], group: [], weight: [], com: [], candidate: [], fixed: [] },
  };
  for (const row of analyzed) {
    for (const d of row) {
      for (const p of d.problems) {
        if (p.code === 'boundary') stats.staticRejected.boundary++;
        else if (p.code === 'blocked') stats.staticRejected.blocked++;
        else stats.staticRejected.candidate++;
      }
    }
  }

  const note = (code, message, fixedInvolved = false) => {
    stats.counts[code] = (stats.counts[code] || 0) + 1;
    const bucket = stats.examples[code];
    if (bucket && bucket.length < 4 && !bucket.includes(message)) bucket.push(message);
    if (fixedInvolved) {
      const fm = `${TAG.fixed}固定摆位不可行：${message.replace(/^【[^】]+】/, '')}`;
      if (stats.examples.fixed.length < 6 && !stats.examples.fixed.includes(fm)) {
        stats.examples.fixed.push(fm);
      }
    }
  };

  let best = null; // { boxesUsed, seq, placements }
  const chosen = []; // 已选 domain 条目（按 items 输入顺序）
  const acc = new Map(); // boxId -> { box, weight, sx2, sy2 }（质心分子按 2*中心 加权）

  const dfs = (i) => {
    stats.nodes++;
    if (i === n) {
      stats.leaves++;
      // 箱级重量已在扩展时增量约束；此处做质心闭矩形精确判定。
      for (const a of acc.values()) {
        if (a.weight <= 0) continue; // 空箱/零重量箱不检查质心
        const bal = a.box.balance;
        const w = a.weight;
        const xLo = 2 * bal.x * w;
        const xHi = 2 * (bal.x + bal.width) * w;
        const yLo = 2 * bal.y * w;
        const yHi = 2 * (bal.y + bal.height) * w;
        if (a.sx2 < xLo || a.sx2 > xHi || a.sy2 < yLo || a.sy2 > yHi) {
          const cx = a.sx2 / (2 * w);
          const cy = a.sy2 / (2 * w);
          const members = a.items
            .map((d) => `'${d.item.id}'#${d.index}`)
            .join(', ');
          note(
            'com',
            `${TAG.com}箱 '${a.box.id}' 质心 (${fmtNum(cx)}, ${fmtNum(cy)}) 不在 balance 闭矩形 ` +
              `x[${bal.x},${bal.x + bal.width}] y[${bal.y},${bal.y + bal.height}] 内（重量 ${fmtNum(w)}，物件 ${members}）。`,
          );
          return;
        }
      }
      stats.feasible++;
      const placements = chosen.map((d) => ({
        itemId: d.item.id,
        boxId: d.box.id,
        candidateIndex: d.index,
      }));
      const boxesUsed = new Set(placements.map((p) => p.boxId)).size;
      const seq = placements
        .map((p) => [p.boxId, p.itemId, p.candidateIndex])
        .sort(compareTriple);
      if (!best || boxesUsed < best.boxesUsed || (boxesUsed === best.boxesUsed && lexLess(seq, best.seq))) {
        best = { boxesUsed, seq, placements: placements.map((p) => ({ ...p })) };
      }
      return;
    }

    const item = items[i];
    for (const d of domains[i]) {
      const isFixed = fixedChoice.has(`${i}:${d.index}`);
      if (d.problems.length > 0) {
        for (const p of d.problems) note(p.code === 'boundary' || p.code === 'blocked' ? p.code : 'candidate', p.message, isFixed);
        continue;
      }
      const box = d.box;
      let a = acc.get(box.id);
      const created = !a;
      if (created) a = { box, weight: 0, sx2: 0, sy2: 0, items: [] };

      // 重量上界（权重非负，超出后不可能恢复，直接剪枝）。
      const nextWeight = a.weight + item.weight;
      if (nextWeight > box.maxWeight) {
        note(
          'weight',
          `${TAG.weight}箱 '${box.id}' 装入 '${item.id}' 候选 #${d.index} 后总重 ${fmtNum(nextWeight)} 超过 maxWeight ${fmtNum(box.maxWeight)}。`,
          isFixed,
        );
        continue;
      }

      // 与已放置物件的同箱两两约束：组配对 -> 重叠/碰撞 -> gap 分离。
      let reject = null;
      for (const prev of chosen) {
        if (prev.box.id !== box.id) continue;
        const prevFixed = fixedChoice.has(`${prev.itemIndex}:${prev.index}`);
        const bothFixed = isFixed || prevFixed;
        if (groupConflict(groupPairKeys, prev.item.group, item.group)) {
          reject = {
            code: 'group',
            fixed: bothFixed,
            message:
              `${TAG.group}组 '${prev.item.group}' 的物件 '${prev.item.id}'#${prev.index} 与组 '${item.group}' 的物件 ` +
              `'${item.id}'#${d.index} 被 incompatibleGroups 禁止同箱（箱 '${box.id}'）。`,
          };
          break;
        }
        if (rectsOverlap(prev.rect, d.rect)) {
          reject = {
            code: 'collision',
            fixed: bothFixed,
            message:
              `${TAG.collision}箱 '${box.id}' 内 '${prev.item.id}' 候选 #${prev.index} 占地 ` +
              `x[${prev.rect.x},${prev.rect.x + prev.rect.w}) y[${prev.rect.y},${prev.rect.y + prev.rect.h}) ` +
              `与 '${item.id}' 候选 #${d.index} 占地 x[${d.rect.x},${d.rect.x + d.rect.w}) ` +
              `y[${d.rect.y},${d.rect.y + d.rect.h}) 内部相交。`,
          };
          break;
        }
        const sep = axisSeparation(prev.rect, d.rect);
        const needGap = Math.max(prev.item.gap ?? 0, item.gap ?? 0);
        if (sep.x < needGap && sep.y < needGap) {
          reject = {
            code: 'gap',
            fixed: bothFixed,
            message:
              `${TAG.gap}箱 '${box.id}' 内 '${prev.item.id}'#${prev.index}（gap=${fmtNum(prev.item.gap ?? 0)}）与 ` +
              `'${item.id}'#${d.index}（gap=${fmtNum(item.gap ?? 0)}）需要至少 ${fmtNum(needGap)} 的轴向分离` +
              `（取两者最大值，不相加），实际 x 分离=${fmtNum(sep.x)}，y 分离=${fmtNum(sep.y)}。`,
          };
          break;
        }
      }
      if (reject) {
        note(reject.code, reject.message, reject.fixed);
        continue;
      }

      // 提交增量状态并递归。
      const addX2 = item.weight * (2 * d.rect.x + d.rect.w);
      const addY2 = item.weight * (2 * d.rect.y + d.rect.h);
      const oldWeight = a.weight;
      a.weight = nextWeight;
      a.sx2 += addX2;
      a.sy2 += addY2;
      a.items.push(d);
      acc.set(box.id, a);
      chosen.push(d);
      dfs(i + 1);
      chosen.pop();
      a.items.pop();
      a.weight = oldWeight;
      a.sx2 -= addX2;
      a.sy2 -= addY2;
      if (created && a.weight === 0) acc.delete(box.id);
    }
  };

  dfs(0);

  if (best) {
    return {
      placements: best.placements,
      boxesUsed: best.boxesUsed,
      errors: [],
      search: { ...stats, bestSequence: best.seq.map((t) => ({ boxId: t[0], itemId: t[1], candidateIndex: t[2] })) },
    };
  }

  // 无解：汇总各类拒绝原因与可重跑搜索统计。
  const errors = [];
  for (const row of analyzed) {
    for (const d of row) {
      for (const p of d.problems) errors.push(p.message);
    }
  }
  for (const m of stats.examples.fixed) errors.push(m);
  const order = ['boundary', 'blocked', 'collision', 'gap', 'group', 'weight', 'com', 'candidate'];
  for (const code of order) {
    const count = stats.counts[code];
    if (!count) continue;
    const example = stats.examples[code][0];
    errors.push(
      `${TAG.search}拒绝类别「${CATEGORY_LABEL[code] || code}」：${count} 次。${example ? `代表原因：${example}` : ''}`,
    );
  }
  errors.push(
    `${TAG.search}搜索汇总（可使用同一输入重跑，结果确定）：穷举候选组合 ${stats.combinations} 个，` +
      `DFS 节点 ${stats.nodes} 个，到达完整布局 ${stats.leaves} 个，其中可行 ${stats.feasible} 个；` +
      `剪枝/拒绝计数 ${JSON.stringify(stats.counts)}；候选静态拒绝 ${JSON.stringify(stats.staticRejected)}。`,
  );
  if (errors.length === 0) {
    errors.push(`${TAG.search}已穷举全部 ${stats.combinations} 个候选组合，均不满足约束。`);
  }
  return { placements: [], boxesUsed: 0, errors, search: stats };
}

// 由最终 placements 计算每箱重量、质心与平衡判定，供页面展示（与 core 同一套公式）。
export function buildReport(input, placements) {
  if (!input || !Array.isArray(placements) || placements.length === 0) return [];
  const boxById = new Map((input.boxes || []).map((b) => [b.id, b]));
  const itemById = new Map((input.items || []).map((i) => [i.id, i]));
  const fixed = input.fixed && typeof input.fixed === 'object' && !Array.isArray(input.fixed) ? input.fixed : {};
  const accMap = new Map();

  for (const p of placements) {
    const box = boxById.get(p.boxId);
    const item = itemById.get(p.itemId);
    const cand = item && Array.isArray(item.candidates) ? item.candidates[p.candidateIndex] : null;
    if (!box || !item || !cand) continue;
    const rect = candidateRect(item, cand);
    let a = accMap.get(box.id);
    if (!a) {
      a = { box, weight: 0, sx2: 0, sy2: 0, items: [] };
      accMap.set(box.id, a);
    }
    a.weight += item.weight;
    a.sx2 += item.weight * (2 * rect.x + rect.w);
    a.sy2 += item.weight * (2 * rect.y + rect.h);
    a.items.push({
      itemId: item.id,
      candidateIndex: p.candidateIndex,
      rect,
      weight: item.weight,
      gap: item.gap ?? 0,
      group: item.group ?? null,
      fixed: fixed[item.id] === p.candidateIndex,
    });
  }

  return [...accMap.values()].map((a) => {
    const b = a.box;
    const bal = b.balance ?? { x: 0, y: 0, width: b.width, height: b.height };
    const comX = a.weight > 0 ? a.sx2 / (2 * a.weight) : null;
    const comY = a.weight > 0 ? a.sy2 / (2 * a.weight) : null;
    const comOk =
      a.weight > 0
        ? a.sx2 >= 2 * bal.x * a.weight &&
          a.sx2 <= 2 * (bal.x + bal.width) * a.weight &&
          a.sy2 >= 2 * bal.y * a.weight &&
          a.sy2 <= 2 * (bal.y + bal.height) * a.weight
        : true;
    return {
      boxId: b.id,
      width: b.width,
      height: b.height,
      maxWeight: b.maxWeight,
      weight: a.weight,
      balance: bal,
      blocked: b.blocked || [],
      comX,
      comY,
      comOk,
      items: a.items,
    };
  });
}
