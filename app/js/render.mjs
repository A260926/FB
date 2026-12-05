// render.mjs — 纯 SVG 渲染（无业务修改）。状态变化时整体重绘，规模小、逻辑简单。
// 视觉约定：
// - 已确认交叉：下穿绳股在交点处断开（底色粗线覆盖），上穿绳股连续。
// - 待确认点：橙色空心菱形；悬空确认点：红色警告三角，保留最后已知位置。
// - 开口绳两端画绳头方块；封闭绳环在阅读起点后的绳段上画方向箭头。
import { CONFIRMED, PENDING, getRope } from './model.mjs';

const SVG_NS = 'http://www.w3.org/2000/svg';
const ROPE_WIDTH = 11;
const GAP_HALF = 13; // 下穿断口的半长

export function el(name, attrs = {}, children = []) {
  const node = document.createElementNS(SVG_NS, name);
  for (const [k, v] of Object.entries(attrs)) {
    if (k === 'text') node.textContent = v;
    else node.setAttribute(k, v);
  }
  for (const child of children) node.appendChild(child);
  return node;
}

function pointById(rope, id) {
  return rope.points.find((p) => p.id === id);
}

function ropePathD(rope) {
  if (rope.points.length === 0) return '';
  const d = [`M ${rope.points[0].x} ${rope.points[0].y}`];
  for (let i = 1; i < rope.points.length; i += 1) {
    d.push(`L ${rope.points[i].x} ${rope.points[i].y}`);
  }
  if (rope.closed) d.push('Z');
  return d.join(' ');
}

function memberGeometry(model, member) {
  const rope = getRope(model, member.ropeId);
  const a = pointById(rope, member.beforePointId);
  const b = pointById(rope, member.afterPointId);
  const dx = b.x - a.x;
  const dy = b.y - a.y;
  const len = Math.hypot(dx, dy) || 1;
  return { rope, a, b, dir: { x: dx / len, y: dy / len } };
}

// 渲染入口。view = { selectedCrossingId, highlightCrossingId, tempPos: {ropeId, pointId, x, y}|null }
export function render(svg, model, view = {}) {
  svg.replaceChildren();
  const defs = el('defs');
  for (const rope of model.ropes) {
    const marker = el('marker', {
      id: `arrow-${rope.id}`, viewBox: '0 0 10 10', refX: '8', refY: '5',
      markerWidth: '7', markerHeight: '7', orient: 'auto-start-reverse',
    }, [el('path', { d: 'M 0 0 L 10 5 L 0 10 z', fill: rope.color })]);
    defs.appendChild(marker);
  }
  svg.appendChild(defs);

  const gRopes = el('g', { class: 'ropes' });
  for (const rope of model.ropes) {
    const pts = rope.points.map((p) => {
      if (view.tempPos && view.tempPos.pointId === p.id && view.tempPos.ropeId === rope.id) {
        return { ...p, x: view.tempPos.x, y: view.tempPos.y };
      }
      return p;
    });
    const shown = { ...rope, points: pts };
    const path = el('path', {
      d: ropePathD(shown),
      class: 'rope',
      stroke: rope.color,
      'stroke-width': ROPE_WIDTH,
    });
    if (!rope.closed) path.setAttribute('marker-end', `url(#arrow-${rope.id})`);
    gRopes.appendChild(path);
  }
  svg.appendChild(gRopes);

  // 下穿断口：用画布底色粗线盖住下穿绳股
  const gGaps = el('g', { class: 'gaps' });
  for (const crossing of model.crossings) {
    if (crossing.status !== CONFIRMED || crossing.dangling) continue;
    const under = crossing.members.find((m) => !m.over);
    const geo = memberGeometry(model, under);
    const cx = crossing.x;
    const cy = crossing.y;
    gGaps.appendChild(el('line', {
      x1: cx - geo.dir.x * GAP_HALF, y1: cy - geo.dir.y * GAP_HALF,
      x2: cx + geo.dir.x * GAP_HALF, y2: cy + geo.dir.y * GAP_HALF,
      class: 'gap', 'stroke-width': ROPE_WIDTH + 5,
    }));
  }
  svg.appendChild(gGaps);

  // 封闭绳环的方向箭头（画在阅读起点之后那条边上）
  const gArrows = el('g', { class: 'loop-arrows' });
  for (const rope of model.ropes) {
    if (!rope.closed || rope.points.length < 2) continue;
    const originIdx = Math.max(0, rope.points.findIndex((p) => p.id === rope.originPointId));
    const a = rope.points[originIdx];
    const b = rope.points[(originIdx + 1) % rope.points.length];
    const mx = a.x * 0.65 + b.x * 0.35;
    const my = a.y * 0.65 + b.y * 0.35;
    const angle = (Math.atan2(b.y - a.y, b.x - a.x) * 180) / Math.PI;
    gArrows.appendChild(el('g', {
      class: 'loop-arrow', transform: `translate(${mx} ${my}) rotate(${angle})`,
    }, [el('path', { d: 'M -7 -6 L 8 0 L -7 6 Z', fill: rope.color })]));
  }
  svg.appendChild(gArrows);

  // 端点（开口绳的真实绳头）与阅读起点
  const gMarks = el('g', { class: 'marks' });
  for (const rope of model.ropes) {
    if (!rope.closed) {
      for (const p of [rope.points[0], rope.points[rope.points.length - 1]]) {
        gMarks.appendChild(el('rect', {
          x: p.x - 6, y: p.y - 6, width: 12, height: 12, rx: 2,
          class: 'endpoint', fill: '#fff', stroke: rope.color, 'stroke-width': 3,
        }));
      }
    } else {
      const origin = pointById(rope, rope.originPointId);
      if (origin) {
        gMarks.appendChild(el('circle', {
          cx: origin.x, cy: origin.y, r: 11, class: 'origin-mark',
          fill: 'none', stroke: '#0f9d58', 'stroke-width': 3, 'stroke-dasharray': '4 3',
        }));
      }
    }
  }
  svg.appendChild(gMarks);

  // 交叉点标记与命中区
  const gCross = el('g', { class: 'crossings' });
  for (const crossing of model.crossings) {
    const selected = crossing.id === view.selectedCrossingId;
    const highlighted = crossing.id === view.highlightCrossingId;
    const group = el('g', { class: 'crossing-group', 'data-crossing-id': crossing.id });

    group.appendChild(el('circle', { cx: crossing.x, cy: crossing.y, r: 18, class: 'hit' }));

    if (crossing.dangling) {
      group.appendChild(el('path', {
        d: `M ${crossing.x} ${crossing.y - 11} L ${crossing.x + 11} ${crossing.y + 9} L ${crossing.x - 11} ${crossing.y + 9} Z`,
        class: 'dangling-mark',
      }));
      group.appendChild(el('text', { x: crossing.x, y: crossing.y + 5, class: 'dangling-text', text: '!' }));
    } else if (crossing.status === PENDING) {
      group.appendChild(el('rect', {
        x: crossing.x - 9, y: crossing.y - 9, width: 18, height: 18,
        rx: 3, transform: `rotate(45 ${crossing.x} ${crossing.y})`, class: 'pending-mark',
      }));
      group.appendChild(el('text', { x: crossing.x, y: crossing.y + 4, class: 'pending-text', text: '?' }));
    } else if (selected || highlighted) {
      group.appendChild(el('circle', {
        cx: crossing.x, cy: crossing.y, r: 15, class: highlighted ? 'highlight-ring' : 'select-ring',
      }));
    }

    if (selected) {
      group.appendChild(el('text', {
        x: crossing.x + 16, y: crossing.y - 12, class: 'crossing-label',
        text: labelOf(model, crossing),
      }));
    }
    gCross.appendChild(group);
  }
  svg.appendChild(gCross);

  // 可拖动节点（最上层）
  const gPoints = el('g', { class: 'points' });
  for (const rope of model.ropes) {
    for (const p of rope.points) {
      const temp = view.tempPos && view.tempPos.pointId === p.id;
      const g = el('g', { class: 'point-group', 'data-rope-id': rope.id, 'data-point-id': p.id });
      g.appendChild(el('circle', {
        cx: temp ? view.tempPos.x : p.x, cy: temp ? view.tempPos.y : p.y,
        r: 7, class: 'point', fill: '#ffffff', stroke: rope.color, 'stroke-width': 3,
      }));
      gPoints.appendChild(g);
    }
  }
  svg.appendChild(gPoints);
}

export function labelOf(model, crossing) {
  if (crossing.dangling) return `${crossing.id} 悬空`;
  if (crossing.status === PENDING) return `${crossing.id} 待确认`;
  const over = crossing.members.find((m) => m.over);
  const rope = getRope(model, over.ropeId);
  return `${crossing.id} ${rope ? rope.name : over.ropeId}上穿`;
}

export { memberGeometry, PENDING };
