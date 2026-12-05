// model.mjs — 绳结教学的纯逻辑模型（无 DOM 依赖，可在 Node 中测试）。
//
// 核心约定：
// - 绳子 Rope：有向折线；closed=true 时首尾相接成环，originPointId 是阅读起点。
// - 交叉 Crossing：同时属于两段绳（self-cross 时属于同一根绳的两个绳段），
//   有稳定 id；普通拖动只改坐标，重算后按“绳股相同 + 距离最近”重新认领身份，
//   绝不改动已确认的上穿/下穿决定。
// - 新检测到的交点一律是 pending（待确认），不进入讲解；老师显式确认后才 confirmed。
import { edgesIntersection } from './geometry.mjs';

export const PENDING = 'pending';
export const CONFIRMED = 'confirmed';

// 拖动/分裂后，旧交叉点与新交点在该距离内视为同一个交叉（身份保持）。
const RELINK_DIST = 80;

export function createModel() {
  return { version: 1, idSeq: 0, ropes: [], crossings: [] };
}

export function clone(model) {
  return structuredClone(model);
}

export function uid(model, prefix) {
  model.idSeq += 1;
  return prefix + model.idSeq;
}

export function getRope(model, ropeId) {
  return model.ropes.find((r) => r.id === ropeId) || null;
}

export function getPoint(model, ropeId, pointId) {
  const rope = getRope(model, ropeId);
  const point = rope && rope.points.find((p) => p.id === pointId);
  return { rope, point };
}

export function makeRope(model, spec) {
  const rope = {
    id: uid(model, 'r'),
    name: spec.name || '绳子',
    color: spec.color || '#2f6fed',
    closed: !!spec.closed,
    originPointId: null,
    points: spec.points.map((p) => ({ id: uid(model, 'p'), x: p.x, y: p.y })),
  };
  if (rope.closed) rope.originPointId = rope.points[0].id;
  return rope;
}

function ropeEdges(rope) {
  const n = rope.points.length;
  const limit = rope.closed ? n : n - 1;
  const edges = [];
  for (let k = 0; k < limit; k += 1) {
    const a = rope.points[k];
    const b = rope.points[(k + 1) % n];
    edges.push({ ropeId: rope.id, i: k, j: (k + 1) % n, a, b });
  }
  return edges;
}

function allEdgePairs(model) {
  const edgesByRope = new Map(model.ropes.map((r) => [r.id, ropeEdges(r)]));
  const pairs = [];
  for (let a = 0; a < model.ropes.length; a += 1) {
    for (let b = a; b < model.ropes.length; b += 1) {
      const ea = edgesByRope.get(model.ropes[a].id);
      const eb = edgesByRope.get(model.ropes[b].id);
      for (let i = 0; i < ea.length; i += 1) {
        const jStart = a === b ? i + 1 : 0;
        for (let j = jStart; j < eb.length; j += 1) pairs.push([ea[i], eb[j]]);
      }
    }
  }
  return pairs;
}

function memberOf(edge, t) {
  return {
    ropeId: edge.ropeId,
    edgeIndex: edge.i,
    t,
    beforePointId: edge.a.id,
    afterPointId: edge.b.id,
    over: false,
  };
}

function strandSignature(crossing) {
  return [...new Set(crossing.members.map((m) => m.ropeId))].sort().join('|');
}

function hitSignature(hit) {
  return [...new Set(hit.members.map((m) => m.ropeId))].sort().join('|');
}

// 重算后把旧交叉的“哪一股在上”解析到新成员上。
// 分裂（插入节点）时旧边 P→R 变成 P→Q、Q→R，穿越点落在其中一条子边上，仍算同一股。
function resolveOverSide(old, newMembers) {
  const oldOver = old.members.find((m) => m.over);
  if (!oldOver) return 0;
  const exact = newMembers.findIndex(
    (m) => m.ropeId === oldOver.ropeId && m.beforePointId === oldOver.beforePointId && m.afterPointId === oldOver.afterPointId,
  );
  if (exact >= 0) return exact;
  const sub = newMembers.findIndex(
    (m) => m.ropeId === oldOver.ropeId &&
      (m.beforePointId === oldOver.beforePointId || m.afterPointId === oldOver.afterPointId),
  );
  if (sub >= 0) return sub;
  const byRope = newMembers.findIndex((m) => m.ropeId === old.overRopeId);
  return byRope >= 0 ? byRope : 0;
}

// 根据当前几何重算所有交叉：保持身份与上下决定，新交点留作待确认。
// 返回事件列表（例如新建了哪些待确认点）。
export function normalize(model) {
  const events = [];
  const hits = [];
  for (const [e1, e2] of allEdgePairs(model)) {
    const hit = edgesIntersection(e1, e2);
    if (!hit) continue;
    hits.push({
      x: hit.x,
      y: hit.y,
      members: [memberOf(e1, hit.t), memberOf(e2, hit.u)],
    });
  }

  const used = new Set();
  const next = [];
  for (const old of model.crossings) {
    let best = -1;
    let bestDist = RELINK_DIST * RELINK_DIST;
    hits.forEach((h, idx) => {
      if (used.has(idx) || strandSignature(old) !== hitSignature(h)) return;
      const d = (h.x - old.x) ** 2 + (h.y - old.y) ** 2;
      if (d < bestDist) {
        bestDist = d;
        best = idx;
      }
    });
    if (best < 0) {
      if (old.status === PENDING) {
        events.push({ type: 'pending-vanished', crossingId: old.id });
        continue; // 待确认点随几何消失，直接丢弃，不影响讲解
      }
      next.push({ ...old, members: old.members.map((m) => ({ ...m })), dangling: true });
      events.push({ type: 'confirmed-dangling', crossingId: old.id });
      continue;
    }
    used.add(best);
    const h = hits[best];
    const members = h.members.map((m) => ({ ...m, over: false }));
    let overRopeId = old.overRopeId || null;
    if (old.status === CONFIRMED) {
      const overIdx = resolveOverSide(old, members);
      members[overIdx].over = true;
      members[1 - overIdx].over = false;
      overRopeId = members[overIdx].ropeId;
    }
    next.push({
      id: old.id,
      status: old.status,
      dangling: false,
      x: h.x,
      y: h.y,
      overRopeId,
      members,
    });
  }

  hits.forEach((h, idx) => {
    if (used.has(idx)) return;
    const id = uid(model, 'x');
    next.push({
      id,
      status: PENDING,
      dangling: false,
      x: h.x,
      y: h.y,
      overRopeId: null,
      members: h.members.map((m) => ({ ...m, over: false })),
    });
    events.push({ type: 'pending-created', crossingId: id });
  });

  model.crossings = next;
  return events;
}

// ---------- 沿绳次序与穿越词 ----------

export function traversalMembers(model, ropeId) {
  const rope = getRope(model, ropeId);
  if (!rope) return [];
  const entries = [];
  for (const crossing of model.crossings) {
    crossing.members.forEach((member) => {
      if (member.ropeId !== ropeId) return;
      entries.push({
        crossing,
        member,
        edgeIndex: member.edgeIndex,
        t: member.t,
        dangling: !!crossing.dangling,
      });
    });
  }
  entries.sort((a, b) => a.edgeIndex - b.edgeIndex || a.t - b.t);
  if (rope.closed && rope.originPointId) {
    const originIdx = rope.points.findIndex((p) => p.id === rope.originPointId);
    const k = entries.findIndex((e) => e.edgeIndex >= originIdx);
    if (k > 0) entries.push(...entries.splice(0, k));
  }
  return entries;
}

// 每根绳的穿越词：O=该股上穿，U=该股下穿，?=待确认，⚠=几何已消失的悬空确认点
export function crossingWord(model, ropeId) {
  return traversalMembers(model, ropeId).map(({ crossing, member }) => {
    if (crossing.dangling) return { symbol: '⚠', status: 'dangling', crossingId: crossing.id, over: null };
    if (crossing.status === PENDING) return { symbol: '?', status: PENDING, crossingId: crossing.id, over: null };
    return { symbol: member.over ? 'O' : 'U', status: CONFIRMED, crossingId: crossing.id, over: member.over };
  });
}

// 循环穿越词等价：同一循环词的不同起点（旋转）视为等价。
export function cyclicEquivalent(wordA, wordB) {
  if (wordA.length !== wordB.length) return false;
  if (wordA.length === 0) return true;
  const a = wordA.map((w) => w.symbol).join('');
  const b = wordB.map((w) => w.symbol).join('');
  for (let k = 0; k < a.length; k += 1) {
    if (a.slice(k) + a.slice(0, k) === b) return true;
  }
  return false;
}

export function endpoints(model, ropeId) {
  const rope = getRope(model, ropeId);
  if (!rope || rope.closed) return null;
  return { start: rope.points[0], end: rope.points[rope.points.length - 1] };
}

// ---------- 动作 reducer（全部为纯函数：clone → 修改 → normalize） ----------

export function applyAction(model, action) {
  const m = clone(model);
  switch (action.type) {
    case 'addRope': {
      m.ropes.push(makeRope(m, action.rope));
      break;
    }
    case 'movePoint': {
      const { point } = getPoint(m, action.ropeId, action.pointId);
      point.x = action.x;
      point.y = action.y;
      break;
    }
    case 'addPoint': {
      const rope = getRope(m, action.ropeId);
      const index = Math.max(0, Math.min(action.index, rope.points.length));
      rope.points.splice(index, 0, { id: uid(m, 'p'), x: action.x, y: action.y });
      break;
    }
    case 'deletePoint': {
      const rope = getRope(m, action.ropeId);
      const minPoints = rope.closed ? 4 : 2;
      if (rope.points.length <= minPoints) {
        throw new Error('节点过少，删除会使绳子失去形状');
      }
      const idx = rope.points.findIndex((p) => p.id === action.pointId);
      rope.points.splice(idx, 1);
      if (rope.closed && rope.originPointId === action.pointId) {
        rope.originPointId = rope.points[0].id;
      }
      break;
    }
    case 'toggleClosed': {
      const rope = getRope(m, action.ropeId);
      if (!rope.closed && rope.points.length < 3) throw new Error('至少需要 3 个节点才能封闭成环');
      rope.closed = !rope.closed;
      rope.originPointId = rope.closed ? rope.points[0].id : null;
      break;
    }
    case 'setOrigin': {
      const rope = getRope(m, action.ropeId);
      if (!rope.closed) throw new Error('只有封闭绳环可以更换阅读起点');
      if (!rope.points.some((p) => p.id === action.pointId)) throw new Error('起点必须是绳环上的节点');
      rope.originPointId = action.pointId;
      return m; // 纯拓扑标注，无需几何重算
    }
    case 'renameRope': {
      const rope = getRope(m, action.ropeId);
      rope.name = action.name;
      return m;
    }
    case 'confirmCrossing': {
      const crossing = m.crossings.find((c) => c.id === action.crossingId);
      if (!crossing || crossing.status !== PENDING || crossing.dangling) {
        throw new Error('只能确认待确认交叉点');
      }
      const overIdx = crossing.members.findIndex(
        (mm) => mm.ropeId === action.overMember.ropeId &&
          mm.beforePointId === action.overMember.beforePointId &&
          mm.afterPointId === action.overMember.afterPointId,
      );
      if (overIdx < 0) throw new Error('指定的上穿绳股不属于该交叉');
      crossing.members.forEach((mm, i) => { mm.over = i === overIdx; });
      crossing.status = CONFIRMED;
      crossing.overRopeId = crossing.members[overIdx].ropeId;
      return m;
    }
    case 'flipCrossing': {
      const crossing = m.crossings.find((c) => c.id === action.crossingId);
      if (!crossing || crossing.status !== CONFIRMED || crossing.dangling) {
        throw new Error('只能翻转已确认的交叉点');
      }
      crossing.members.forEach((mm) => { mm.over = !mm.over; });
      crossing.overRopeId = crossing.members.find((mm) => mm.over).ropeId;
      return m;
    }
    case 'deleteCrossing': {
      const idx = m.crossings.findIndex((c) => c.id === action.crossingId);
      const crossing = m.crossings[idx];
      if (!crossing) throw new Error('交叉点不存在');
      if (crossing.status === CONFIRMED && !crossing.dangling) {
        throw new Error('已确认交叉不能直接删除：请先拖动绳股使其消失，或在其悬空后移除');
      }
      m.crossings.splice(idx, 1);
      return m;
    }
    default:
      throw new Error(`未知动作类型：${action.type}`);
  }
  normalize(m);
  return m;
}
