// 练习板核心领域逻辑（纯函数、无 DOM 依赖，可直接在 Node 中测试）。
//
// 关键不变量：
// 1. 印面 -> 纸面只有一次 x 轴镜像（geometry.mirrorPointX / 栅格列翻转），
//    朱文/白文只切换取色区域，绝不叠加第二次翻转。
// 2. 刀路几何（起止点、宽度）在确认时冻结在印面坐标系中，字形移动不会带动它；
//    失配后只能由用户显式“重新定位”（平移同样的位移）或“放弃”（删除）。
// 3. 钤印图与连通块都由当前状态即时推导，撤刀即同步恢复，无需额外回滚。

import { GLYPHS, allPlacedStrokes } from './glyphs.js';
import {
  distancePointToSegment,
  capsuleIntersectsRect,
  pointInRect,
  mirrorPointX,
} from './geometry.js';

export const STATE_VERSION = 1;
export const MODES = { RED: 'red-letter', WHITE: 'white-letter' };
const POS_EPS = 1e-9;

export function createState(sealSize = 200) {
  return {
    version: STATE_VERSION,
    sealSize,
    mode: MODES.RED,
    instances: [],
    cuts: [],
    nextId: 1,
  };
}

function newId(state, prefix) {
  const id = prefix + ':' + state.nextId;
  state.nextId += 1;
  return id;
}

// ---------- 字形摆放与移动 ----------

export function addGlyph(state, glyphId, position) {
  if (!GLYPHS[glyphId]) throw new Error('unknown glyph: ' + glyphId);
  const instance = {
    id: newId(state, 'g'),
    glyphId,
    position: { x: position.x, y: position.y },
  };
  state.instances.push(instance);
  return instance;
}

export function moveGlyph(state, instanceId, position) {
  const inst = state.instances.find((g) => g.id === instanceId);
  if (!inst) throw new Error('unknown instance: ' + instanceId);
  inst.position = { x: position.x, y: position.y };
  return inst;
}

export function removeGlyph(state, instanceId) {
  state.instances = state.instances.filter((g) => g.id !== instanceId);
}

// ---------- 刀路 ----------
// cut: { id, from, to, width, ownerId, anchorPosition, riskStrokeKeys }

export function strokesOfInstance(state, instanceId) {
  const inst = state.instances.find((g) => g.id === instanceId);
  return inst ? allPlacedStrokes([inst]) : [];
}

// 找到包含某点（且不在孔内）的材料所属字形实例
export function ownerAtPoint(state, x, y) {
  for (const inst of state.instances) {
    for (const s of allPlacedStrokes([inst])) {
      if (pointInRect(x, y, s.rect) && !s.holes.some((h) => pointInRect(x, y, h))) {
        return inst.id;
      }
    }
  }
  return null;
}

// 断笔风险：刀路胶囊跨过任一细笔画（中心线穿过细笔画矩形且至少一端在矩形外）
export function evaluateCut(state, from, to, width) {
  const riskStrokeKeys = [];
  for (const s of allPlacedStrokes(state.instances)) {
    if (!s.thin) continue;
    const r = s.rect;
    const midlineHits = segmentHitsRect(from, to, r);
    const passesThrough = midlineHits &&
      (!pointInRect(from.x, from.y, r) || !pointInRect(to.x, to.y, r));
    if (passesThrough && capsuleIntersectsRect(from, to, width, r)) {
      riskStrokeKeys.push(s.key);
    }
  }
  const mid = { x: (from.x + to.x) / 2, y: (from.y + to.y) / 2 };
  return { riskStrokeKeys, ownerId: ownerAtPoint(state, mid.x, mid.y) };
}

function segmentHitsRect(a, b, r) {
  if (pointInRect(a.x, a.y, r) || pointInRect(b.x, b.y, r)) return true;
  const corners = [
    [r.x, r.y, r.x + r.w, r.y],
    [r.x + r.w, r.y, r.x + r.w, r.y + r.h],
    [r.x + r.w, r.y + r.h, r.x, r.y + r.h],
    [r.x, r.y + r.h, r.x, r.y],
  ];
  return corners.some(([x1, y1, x2, y2]) => segmentsIntersect(a.x, a.y, b.x, b.y, x1, y1, x2, y2));
}

function segmentsIntersect(ax, ay, bx, by, cx, cy, dx, dy) {
  const r1 = cross(bx - ax, by - ay, cx - ax, cy - ay);
  const r2 = cross(bx - ax, by - ay, dx - ax, dy - ay);
  const r3 = cross(dx - cx, dy - cy, ax - cx, ay - cy);
  const r4 = cross(dx - cx, dy - cy, bx - cx, by - cy);
  return r1 * r2 <= 0 && r3 * r4 <= 0;
}

function cross(ux, uy, vx, vy) {
  return ux * vy - uy * vx;
}

export function addCut(state, { from, to, width }) {
  if (!(width > 0)) throw new Error('cut width must be positive');
  const evaluation = evaluateCut(state, from, to, width);
  const cut = {
    id: newId(state, 'c'),
    from: { ...from },
    to: { ...to },
    width,
    ownerId: evaluation.ownerId,
    anchorPosition: evaluation.ownerId
      ? { ...state.instances.find((g) => g.id === evaluation.ownerId).position }
      : null,
    riskStrokeKeys: evaluation.riskStrokeKeys,
  };
  state.cuts.push(cut);
  return cut;
}

// anchored：归属字形仍在且位置与确认时一致；
// mismatch：字形移动过，冻结的刀路没有跟随；
// orphan：归属字形已被删除，只能放弃。
export function cutStatus(state, cut) {
  if (!cut.ownerId || !cut.anchorPosition) return 'anchored';
  const inst = state.instances.find((g) => g.id === cut.ownerId);
  if (!inst) return 'orphan';
  const moved = Math.abs(inst.position.x - cut.anchorPosition.x) > POS_EPS ||
    Math.abs(inst.position.y - cut.anchorPosition.y) > POS_EPS;
  return moved ? 'mismatch' : 'anchored';
}

// 重新定位：把冻结刀路按字形位移整体平移一次，并锚定到新位置
export function relocateCut(state, cutId) {
  const cut = state.cuts.find((c) => c.id === cutId);
  if (!cut) throw new Error('unknown cut: ' + cutId);
  const inst = state.instances.find((g) => g.id === cut.ownerId);
  if (!inst) throw new Error('owner glyph missing, cut can only be abandoned');
  const dx = inst.position.x - cut.anchorPosition.x;
  const dy = inst.position.y - cut.anchorPosition.y;
  cut.from = { x: cut.from.x + dx, y: cut.from.y + dy };
  cut.to = { x: cut.to.x + dx, y: cut.to.y + dy };
  cut.anchorPosition = { ...inst.position };
  const re = evaluateCut(state, cut.from, cut.to, cut.width);
  cut.riskStrokeKeys = re.riskStrokeKeys;
  return cut;
}

export function abandonCut(state, cutId) {
  state.cuts = state.cuts.filter((c) => c.id !== cutId);
}

export function undoLastCut(state) {
  return state.cuts.pop() || null;
}

// ---------- 材料栅格、钤印图、连通块 ----------

// 返回 res*res 的 Uint8Array，1 = 该格中心仍有材料（孔洞与刀路已扣除）
export function buildMaterialGrid(state, res = 120) {
  const size = state.sealSize;
  const cell = size / res;
  const strokes = allPlacedStrokes(state.instances);
  const grid = new Uint8Array(res * res);
  for (let gy = 0; gy < res; gy += 1) {
    for (let gx = 0; gx < res; gx += 1) {
      const x = (gx + 0.5) * cell;
      const y = (gy + 0.5) * cell;
      let material = false;
      for (const s of strokes) {
        if (pointInRect(x, y, s.rect) && !s.holes.some((h) => pointInRect(x, y, h))) {
          material = true;
          break;
        }
      }
      if (material) {
        for (const cut of state.cuts) {
          if (distancePointToSegment(x, y, cut.from.x, cut.from.y, cut.to.x, cut.to.y) <= cut.width / 2) {
            material = false;
            break;
          }
        }
      }
      grid[gy * res + gx] = material ? 1 : 0;
    }
  }
  return grid;
}

// 纸面着墨栅格：只做一次列镜像。朱文印保留材料着墨，白文印取材料反相着墨。
export function buildPrintGrid(state, res = 120) {
  const material = buildMaterialGrid(state, res);
  const print = new Uint8Array(res * res);
  for (let y = 0; y < res; y += 1) {
    for (let x = 0; x < res; x += 1) {
      const m = material[y * res + x];
      const ink = state.mode === MODES.RED ? m : 1 - m;
      // 一次镜像：纸面列 px 对应印面列 res-1-px
      print[y * res + (res - 1 - x)] = ink;
    }
  }
  return print;
}

// 剩余材料的四邻接连通块（撤刀后由栅格重算自动恢复）
export function connectedComponents(state, res = 120) {
  const grid = buildMaterialGrid(state, res);
  const labels = new Int32Array(res * res).fill(-1);
  let count = 0;
  const stack = [];
  for (let i = 0; i < grid.length; i += 1) {
    if (grid[i] !== 1 || labels[i] !== -1) continue;
    const label = count;
    count += 1;
    labels[i] = label;
    stack.push(i);
    while (stack.length) {
      const idx = stack.pop();
      const x = idx % res;
      const y = (idx - x) / res;
      const neighbors = [];
      if (x > 0) neighbors.push(idx - 1);
      if (x < res - 1) neighbors.push(idx + 1);
      if (y > 0) neighbors.push(idx - res);
      if (y < res - 1) neighbors.push(idx + res);
      for (const n of neighbors) {
        if (grid[n] === 1 && labels[n] === -1) {
          labels[n] = label;
          stack.push(n);
        }
      }
    }
  }
  return { count, labels, grid };
}

// 单点层面的镜像约定（与 fixtures/sample.json 的参考值一致）
export function printPoint(point, sealWidth) {
  return mirrorPointX(point[0], point[1], sealWidth);
}

// ---------- 导入 / 导出 ----------

export function exportState(state) {
  return JSON.stringify({ ...state, version: STATE_VERSION }, null, 2);
}

export function importState(text) {
  let data;
  try {
    data = JSON.parse(text);
  } catch {
    throw new Error('文件不是有效的 JSON');
  }
  validateState(data);
  return data;
}

function isPoint(v) {
  return v && typeof v.x === 'number' && typeof v.y === 'number' && Number.isFinite(v.x) && Number.isFinite(v.y);
}

function isRect(v) {
  return v && ['x', 'y', 'w', 'h'].every((k) => typeof v[k] === 'number' && Number.isFinite(v[k]));
}

function validateState(d) {
  if (!d || typeof d !== 'object') throw new Error('练习数据结构无效');
  if (d.version !== STATE_VERSION) throw new Error('不支持的练习数据版本: ' + d.version);
  if (typeof d.sealSize !== 'number' || d.sealSize <= 0) throw new Error('sealSize 无效');
  if (!Object.values(MODES).includes(d.mode)) throw new Error('mode 无效');
  if (!Array.isArray(d.instances) || !Array.isArray(d.cuts)) throw new Error('instances/cuts 必须是数组');
  for (const inst of d.instances) {
    if (!GLYPHS[inst.glyphId]) throw new Error('未知字形: ' + inst.glyphId);
    if (!inst.id || !isPoint(inst.position)) throw new Error('字形实例无效');
  }
  const instanceIds = new Set(d.instances.map((i) => i.id));
  for (const cut of d.cuts) {
    if (!cut.id || !isPoint(cut.from) || !isPoint(cut.to)) throw new Error('刀路起止点无效');
    if (typeof cut.width !== 'number' || cut.width <= 0) throw new Error('刀路宽度无效');
    if (cut.ownerId && !instanceIds.has(cut.ownerId)) throw new Error('刀路归属了不存在的字形');
    if (cut.ownerId && !isPoint(cut.anchorPosition)) throw new Error('刀路锚点无效');
    if (!Array.isArray(cut.riskStrokeKeys)) throw new Error('风险标记无效');
  }
  if (typeof d.nextId !== 'number' || d.nextId < 1) throw new Error('nextId 无效');
}

// 供 UI 估算默认摆放位置：2×2 紧凑布局，保证 100 单位的字形完全落在印面内
export function defaultGlyphPosition(index) {
  const col = index % 2;
  const row = Math.floor(index / 2);
  return { x: 8 + col * 84, y: 8 + row * 84 };
}
