// SVG 渲染：收益矩阵（最佳回应/纯均衡高亮）、概率轴区间、
// 三策略单纯形（三角）区域、2×2 最佳回应对应图。所有坐标由精确 Rat 投影为数值。
import { Rat, R } from './rat.mjs';

export const NS = 'http://www.w3.org/2000/svg';
export const COLORS = {
  row: '#2563eb',
  rowSoft: 'rgba(37,99,235,0.10)',
  col: '#ea580c',
  colSoft: 'rgba(234,88,12,0.10)',
  ne: '#16a34a',
  neSoft: 'rgba(22,163,74,0.16)',
  ink: '#1f2937',
  muted: '#6b7280',
  grid: '#e5e7eb',
  axis: '#9ca3af',
  lock: '#dc2626',
};

export const SVG_TAGS = new Set([
  'svg', 'text', 'rect', 'line', 'circle', 'polygon', 'path', 'g', 'title', 'use', 'defs', 'marker', 'ellipse', 'polyline',
]);

/**
 * 创建节点：SVG 标签使用 SVG 命名空间，其余（div/input/button/table…）使用 HTML 文档命名空间。
 * 这样同一个 h() 既可画 SVG，也可构建交互表单控件。
 */
export function h(tag, attrs = {}, children = []) {
  const node = SVG_TAGS.has(tag)
    ? document.createElementNS(NS, tag)
    : document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (v === null || v === undefined || v === false) continue;
    node.setAttribute(k, v === true ? '' : String(v));
  }
  const list = Array.isArray(children) ? children : [children];
  for (const ch of list) {
    if (ch === null || ch === undefined || ch === false) continue;
    node.appendChild(typeof ch === 'string' ? document.createTextNode(ch) : ch);
  }
  return node;
}

export function clear(el) {
  while (el.firstChild) el.removeChild(el.firstChild);
}

function ratNum(r) {
  return r instanceof Rat ? r.toNumber() : Number(r);
}

function textNode(x, y, str, attrs = {}) {
  return h('text', { x, y, ...attrs }, [str]);
}

function fmt(r) {
  return r instanceof Rat ? r.toString() : String(r);
}

/** 收益矩阵 SVG：A/B 双收益 + 行/列最佳回应色条 + 纯均衡绿环。 */
export function renderMatrixSVG(el, game) {
  clear(el);
  const { m, n, A, B, brRowToCol, brColToRow, pureNE } = game;
  const cellW = n >= 3 ? 96 : 112;
  const cellH = 80;
  const labelW = 72;
  const labelH = 44;
  const W = labelW + n * cellW + 12;
  const H = labelH + m * cellH + 12;
  const svg = h('svg', { viewBox: `0 0 ${W} ${H}`, class: 'matrix-svg', role: 'img', 'aria-label': '收益矩阵与最佳回应' });

  svg.appendChild(h('rect', { x: 0, y: 0, width: W, height: H, fill: '#ffffff', rx: 14 }));

  // 表头
  for (let j = 0; j < n; j++) {
    const cx = labelW + j * cellW + cellW / 2;
    svg.appendChild(textNode(cx, 26, `列策略 ${j + 1}`, { 'text-anchor': 'middle', 'font-size': 14, 'font-weight': 700, fill: COLORS.col }));
  }
  for (let i = 0; i < m; i++) {
    const cy = labelH + i * cellH + cellH / 2;
    svg.appendChild(textNode(34, cy + 5, `行${i + 1}`, { 'text-anchor': 'middle', 'font-size': 14, 'font-weight': 700, fill: COLORS.row }));
  }

  const pureSet = new Set(pureNE.map((e) => `${e.i},${e.j}`));
  for (let i = 0; i < m; i++) {
    for (let j = 0; j < n; j++) {
      const x = labelW + j * cellW;
      const y = labelH + i * cellH;
      const rowBR = brRowToCol[j].includes(i);
      const colBR = brColToRow[i].includes(j);
      const isPure = pureSet.has(`${i},${j}`);

      const g = h('g');
      g.appendChild(h('title', {}, [`格子 (行${i + 1}, 列${j + 1})：行收益 ${fmt(A[i][j])}，列收益 ${fmt(B[i][j])}${rowBR ? '；行玩家对该列的最佳回应' : ''}${colBR ? '；列玩家对该行的最佳回应' : ''}${isPure ? '；纯策略纳什均衡' : ''}`]));
      g.appendChild(h('rect', { x, y, width: cellW, height: cellH, rx: 10, fill: '#fff', stroke: '#d8dde6', 'stroke-width': 1.4 }));

      if (rowBR) g.appendChild(h('rect', { x: x + 2, y: y + 2, width: cellW - 4, height: cellH - 4, rx: 9, fill: COLORS.rowSoft }));
      if (colBR) g.appendChild(h('rect', { x: x + 2, y: y + 2, width: cellW - 4, height: cellH - 4, rx: 9, fill: COLORS.colSoft, opacity: 0.55 }));

      if (isPure) {
        g.appendChild(h('rect', { x: x + 4, y: y + 4, width: cellW - 8, height: cellH - 8, rx: 8, fill: 'none', stroke: COLORS.ne, 'stroke-width': 3 }));
        g.appendChild(textNode(x + cellW - 12, y + 18, '★', { 'text-anchor': 'middle', 'font-size': 17, fill: COLORS.ne, 'font-weight': 900 }));
      }

      // 行 BR 左色条 / 列 BR 右色条
      if (rowBR) g.appendChild(h('line', { x1: x + 6, y1: y + 14, x2: x + 6, y2: y + cellH - 14, stroke: COLORS.row, 'stroke-width': 4, 'stroke-linecap': 'round' }));
      if (colBR) g.appendChild(h('line', { x1: x + cellW - 6, y1: y + 14, x2: x + cellW - 6, y2: y + cellH - 14, stroke: COLORS.col, 'stroke-width': 4, 'stroke-linecap': 'round' }));

      // 中线分隔两个收益
      g.appendChild(h('line', { x1: x + cellW / 2, y1: y + 16, x2: x + cellW / 2, y2: y + cellH - 16, stroke: '#eef1f5', 'stroke-width': 1.5 }));

      const aStr = fmt(A[i][j]);
      const bStr = fmt(B[i][j]);
      const fsA = aStr.length > 4 ? 15 : 20;
      const fsB = bStr.length > 4 ? 15 : 20;
      g.appendChild(textNode(x + cellW * 0.27, y + cellH / 2 + 7, aStr, { 'text-anchor': 'middle', 'font-size': fsA, 'font-weight': 800, fill: COLORS.row }));
      g.appendChild(textNode(x + cellW * 0.73, y + cellH / 2 + 7, bStr, { 'text-anchor': 'middle', 'font-size': fsB, 'font-weight': 800, fill: COLORS.col }));

      // 小标签 A / B
      g.appendChild(textNode(x + cellW * 0.27, y + 16, '行', { 'text-anchor': 'middle', 'font-size': 10, fill: COLORS.row, opacity: 0.75 }));
      g.appendChild(textNode(x + cellW * 0.73, y + 16, '列', { 'text-anchor': 'middle', 'font-size': 10, fill: COLORS.col, opacity: 0.75 }));
      svg.appendChild(g);
    }
  }
  el.appendChild(svg);
  return svg;
}

/** 一维概率轴：画出某坐标的可行区间/点与锁定标记，支持点击/拖动取精确百分值。 */
export function renderProbabilityAxis(el, opts) {
  const {
    label = '',
    range = null, // {min:Rat,max:Rat} 该坐标在可行域中的范围
    points = [], // Rat[] 额外顶点刻度
    lock = null, // {index, value:Rat}
    onPick = null,
    height = 96,
  } = opts;
  clear(el);
  const W = 420;
  const H = height;
  const L = 46;
  const RM = 22;
  const axisY = H - 34;
  const pw = W - L - RM;
  const X = (v) => L + ratNum(v) * pw;

  const svg = h('svg', { viewBox: `0 0 ${W} ${H}`, class: 'axis-svg', role: 'img' });
  svg.appendChild(h('rect', { x: 0, y: 0, width: W, height: H, fill: '#fbfcfe', rx: 10 }));
  if (label) svg.appendChild(textNode(10, 20, label, { 'font-size': 13, 'font-weight': 700, fill: COLORS.ink }));

  // 轴与刻度
  svg.appendChild(h('line', { x1: L, y1: axisY, x2: W - RM, y2: axisY, stroke: COLORS.axis, 'stroke-width': 1.6 }));
  for (const t of [0, 0.25, 0.5, 0.75, 1]) {
    const x = X(t);
    svg.appendChild(h('line', { x1: x, y1: axisY - 5, x2: x, y2: axisY + 5, stroke: COLORS.axis, 'stroke-width': 1.4 }));
    svg.appendChild(textNode(x, axisY + 18, String(t), { 'text-anchor': 'middle', 'font-size': 11, fill: COLORS.muted }));
  }

  // 可行区间条
  if (range) {
    const x0 = X(range.min);
    const x1 = X(range.max);
    const isPoint = range.min.eq(range.max);
    if (isPoint) {
      svg.appendChild(h('circle', { cx: x0, cy: axisY, r: 8, fill: COLORS.ne, stroke: '#fff', 'stroke-width': 2 }));
      svg.appendChild(textNode(x0, axisY - 14, fmt(range.min), { 'text-anchor': 'middle', 'font-size': 13, 'font-weight': 800, fill: COLORS.ne }));
    } else {
      svg.appendChild(h('rect', { x: Math.min(x0, x1), y: axisY - 9, width: Math.max(3, Math.abs(x1 - x0)), height: 18, rx: 9, fill: COLORS.neSoft, stroke: COLORS.ne, 'stroke-width': 2 }));
      svg.appendChild(h('circle', { cx: x0, cy: axisY, r: 5.5, fill: COLORS.ne }));
      svg.appendChild(h('circle', { cx: x1, cy: axisY, r: 5.5, fill: COLORS.ne }));
      svg.appendChild(textNode(x0, axisY - 16, fmt(range.min), { 'text-anchor': 'middle', 'font-size': 12.5, 'font-weight': 800, fill: COLORS.ne }));
      svg.appendChild(textNode(x1, axisY - 16, fmt(range.max), { 'text-anchor': 'middle', 'font-size': 12.5, 'font-weight': 800, fill: COLORS.ne }));
      svg.appendChild(textNode((x0 + x1) / 2, axisY + 34 > H ? axisY - 26 : axisY + 34, `区间 ${fmt(range.min)}…${fmt(range.max)}`, { 'text-anchor': 'middle', 'font-size': 11.5, fill: COLORS.ne, 'font-weight': 700 }));
    }
  }
  for (const p of points) {
    svg.appendChild(h('circle', { cx: X(p), cy: axisY, r: 3.5, fill: '#fff', stroke: COLORS.ne, 'stroke-width': 1.6 }));
  }

  // 锁定标记
  if (lock && lock.value) {
    const lx = X(lock.value);
    svg.appendChild(h('line', { x1: lx, y1: 26, x2: lx, y2: axisY + 8, stroke: COLORS.lock, 'stroke-width': 2, 'stroke-dasharray': '5 4' }));
    svg.appendChild(h('path', { d: `M ${lx} ${axisY - 12} L ${lx + 8} ${axisY - 4} L ${lx} ${axisY + 4} L ${lx - 8} ${axisY - 4} Z`, fill: COLORS.lock }));
    svg.appendChild(textNode(lx, 18, `锁定 ${fmt(lock.value)}`, { 'text-anchor': 'middle', 'font-size': 12, 'font-weight': 800, fill: COLORS.lock }));
  }

  if (onPick) {
    const hit = h('rect', { x: L, y: 24, width: pw, height: axisY + 10 - 24, fill: 'transparent', style: 'cursor:crosshair' });
    const pick = (ev) => {
      const ctm = svg.getScreenCTM();
      if (!ctm) return;
      const pt = svg.createSVGPoint();
      pt.x = ev.clientX;
      pt.y = ev.clientY;
      const loc = pt.matrixTransform(ctm.inverse());
      let v = (loc.x - L) / pw;
      v = Math.max(0, Math.min(1, v));
      const hundredths = Math.round(v * 100) / 100;
      onPick(Rat.parse(hundredths.toFixed(2)));
    };
    hit.addEventListener('pointerdown', (ev) => {
      hit.setPointerCapture(ev.pointerId);
      pick(ev);
    });
    hit.addEventListener('pointermove', (ev) => {
      if (ev.buttons === 1) pick(ev);
    });
    svg.appendChild(hit);
  }

  el.appendChild(svg);
  return svg;
}

/** 三策略单纯形（等边三角形）区域图。vectors 为长度 3 的完整概率向量（Rat）。 */
export function renderTernary(el, opts) {
  const { labels = ['策略1', '策略2', '策略3'], region = null, lock = null } = opts;
  clear(el);
  const W = 340;
  const H = 300;
  const V = [
    { x: W / 2, y: 34 }, // 策略0 顶点
    { x: 34, y: H - 40 }, // 策略1
    { x: W - 34, y: H - 40 }, // 策略2
  ];
  const hgt = V[1].y - V[0].y;
  const map = (v) => ({
    x: ratNum(v[0]) * V[0].x + ratNum(v[1]) * V[1].x + ratNum(v[2]) * V[2].x,
    y: ratNum(v[0]) * V[0].y + ratNum(v[1]) * V[1].y + ratNum(v[2]) * V[2].y,
  });

  const svg = h('svg', { viewBox: `0 0 ${W} ${H}`, class: 'ternary-svg', role: 'img' });
  svg.appendChild(h('rect', { x: 0, y: 0, width: W, height: H, fill: '#fbfcfe', rx: 10 }));

  // 1/3、2/3 网格
  for (const t of [1 / 3, 2 / 3]) {
    for (let a = 0; a < 3; a++) {
      const b = (a + 1) % 3;
      const c = (a + 2) % 3;
      const p1 = [R0(), R0(), R0()];
      p1[a] = t;
      p1[b] = 1 - t;
      const p2 = [R0(), R0(), R0()];
      p2[a] = t;
      p2[c] = 1 - t;
      const q1 = map(p1);
      const q2 = map(p2);
      svg.appendChild(h('line', { x1: q1.x, y1: q1.y, x2: q2.x, y2: q2.y, stroke: COLORS.grid, 'stroke-width': 1 }));
    }
  }
  // 三角形边框
  svg.appendChild(h('polygon', { points: V.map((p) => `${p.x},${p.y}`).join(' '), fill: 'none', stroke: COLORS.axis, 'stroke-width': 1.8 }));
  V.forEach((p, i) => {
    const anchor = i === 0 ? 'middle' : i === 1 ? 'end' : 'start';
    const dx = i === 0 ? 0 : i === 1 ? -8 : 8;
    svg.appendChild(textNode(p.x + dx, p.y + (i === 0 ? -12 : 18), labels[i], { 'text-anchor': anchor, 'font-size': 13, 'font-weight': 700, fill: COLORS.ink }));
  });

  // 锁定坐标等值线 x_index = r
  if (lock && lock.value) {
    const idx = lock.index;
    const r = ratNum(lock.value);
    const pts = [];
    for (const other of [0, 1, 2].filter((k) => k !== idx)) {
      const v = [R0(), R0(), R0()];
      v[idx] = lock.value;
      v[other] = Rat.of(1).sub(lock.value);
      pts.push(map(v));
    }
    if (pts.length === 2) {
      svg.appendChild(h('line', { x1: pts[0].x, y1: pts[0].y, x2: pts[1].x, y2: pts[1].y, stroke: COLORS.lock, 'stroke-width': 2, 'stroke-dasharray': '6 4' }));
      svg.appendChild(textNode((pts[0].x + pts[1].x) / 2, (pts[0].y + pts[1].y) / 2 - 6, `锁定 ${labels[idx]}=${fmt(lock.value)}`, { 'text-anchor': 'middle', 'font-size': 11.5, 'font-weight': 800, fill: COLORS.lock }));
    }
  }

  // 可行区域
  if (region && region.type !== 'empty' && region.verticesFull) {
    const pts = region.verticesFull.map(map);
    if (region.type === 'polygon' && pts.length >= 3) {
      svg.appendChild(h('polygon', { points: pts.map((p) => `${p.x},${p.y}`).join(' '), fill: COLORS.neSoft, stroke: COLORS.ne, 'stroke-width': 2.2, 'stroke-linejoin': 'round' }));
    } else if (region.type === 'segment' && pts.length >= 2) {
      svg.appendChild(h('line', { x1: pts[0].x, y1: pts[0].y, x2: pts[1].x, y2: pts[1].y, stroke: COLORS.ne, 'stroke-width': 7, 'stroke-linecap': 'round', opacity: 0.55 }));
      svg.appendChild(h('line', { x1: pts[0].x, y1: pts[0].y, x2: pts[1].x, y2: pts[1].y, stroke: COLORS.ne, 'stroke-width': 2.5, 'stroke-linecap': 'round' }));
    }
    pts.forEach((p, i) => {
      svg.appendChild(h('circle', { cx: p.x, cy: p.y, r: 5, fill: COLORS.ne, stroke: '#fff', 'stroke-width': 1.8 }));
      const v = region.verticesFull[i];
      const label = '(' + v.map((x) => fmt(x)).join(', ') + ')';
      svg.appendChild(textNode(p.x, p.y - 10, label, { 'text-anchor': 'middle', 'font-size': 10.5, 'font-weight': 700, fill: COLORS.ne }));
    });
  }
  el.appendChild(svg);
  return svg;
}

function R0() {
  return Rat.zero();
}

/** 因子图分派：1/2 个自身策略用概率轴，3 个用单纯形。 */
export function renderFactorPlot(el, factor, opts = {}) {
  const k = factor.spec.ownSupport.length;
  const lock = opts.lock || null;
  const axisIndex = opts.axisIndex ?? (lock ? lock.index : factor.spec.ownSupport[0]);
  if (k === 3) {
    return renderTernary(el, {
      labels: factor.spec.ownSupport.map((g) => `${factor.side === 'row' ? '行' : '列'}${g + 1}`),
      region: factor.region,
      lock: lock && lock.index >= 0 ? lock : null,
    });
  }
  // k === 1 或 2：用轴表示选定全局坐标。
  const rangeEntry = factor.coordRanges.find((c) => c.global === axisIndex);
  const range = rangeEntry ? { min: rangeEntry.min, max: rangeEntry.max } : null;
  const label =
    `${factor.side === 'row' ? '行玩家' : '列玩家'}概率坐标 ${factor.varLabels[Math.max(0, factor.spec.ownSupport.indexOf(axisIndex))] ?? ''}`.trim();
  return renderProbabilityAxis(el, {
    label,
    range,
    lock: lock && lock.index === axisIndex ? lock : null,
    onPick: opts.onPick || null,
  });
}

/** 2×2 最佳回应对应图：x=p₁（行策略1概率），y=q₁（列策略1概率）。 */
export function renderBRGraph(el, graph, game) {
  clear(el);
  const W = 480;
  const H = 440;
  const L = 60;
  const T = 26;
  const RM = 26;
  const B = 56;
  const pw = W - L - RM;
  const ph = H - T - B;
  const X = (v) => L + ratNum(v) * pw;
  const Y = (v) => T + (1 - ratNum(v)) * ph;

  const svg = h('svg', { viewBox: `0 0 ${W} ${H}`, class: 'br-svg', role: 'img', 'aria-label': '最佳回应对应与均衡集合图' });
  svg.appendChild(h('rect', { x: 0, y: 0, width: W, height: H, fill: '#ffffff', rx: 14 }));

  // 绘图区背景与网格
  svg.appendChild(h('rect', { x: L, y: T, width: pw, height: ph, fill: '#fbfcfe', stroke: COLORS.grid, 'stroke-width': 1 }));
  for (const t of [0.25, 0.5, 0.75]) {
    svg.appendChild(h('line', { x1: X(t), y1: T, x2: X(t), y2: T + ph, stroke: COLORS.grid, 'stroke-width': 1, 'stroke-dasharray': '3 4' }));
    svg.appendChild(h('line', { x1: L, y1: Y(t), x2: L + pw, y2: Y(t), stroke: COLORS.grid, 'stroke-width': 1, 'stroke-dasharray': '3 4' }));
  }
  // 轴
  svg.appendChild(h('line', { x1: L, y1: Y(0), x2: L + pw, y2: Y(0), stroke: COLORS.axis, 'stroke-width': 1.8 }));
  svg.appendChild(h('line', { x1: X(0), y1: T, x2: X(0), y2: T + ph, stroke: COLORS.axis, 'stroke-width': 1.8 }));
  for (const t of [0, 0.5, 1]) {
    svg.appendChild(textNode(X(t), Y(0) + 20, fmt(Rat.of(t)), { 'text-anchor': 'middle', 'font-size': 12, fill: COLORS.muted }));
    svg.appendChild(textNode(L - 10, Y(t) + 4, fmt(Rat.of(t)), { 'text-anchor': 'end', 'font-size': 12, fill: COLORS.muted }));
  }
  svg.appendChild(textNode(L + pw / 2, H - 12, 'p₁ = Pr(行策略 1)', { 'text-anchor': 'middle', 'font-size': 13.5, 'font-weight': 700, fill: COLORS.ink }));
  svg.appendChild(textNode(16, T + ph / 2, 'q₁ = Pr(列策略 1)', { 'text-anchor': 'middle', 'font-size': 13.5, 'font-weight': 700, fill: COLORS.ink, transform: `rotate(-90 16 ${T + ph / 2})` }));

  // 行玩家处处无差异：整片浅蓝底
  if (graph.row.identity) {
    svg.appendChild(h('rect', { x: L, y: T, width: pw, height: ph, fill: COLORS.rowSoft }));
    svg.appendChild(textNode(L + pw / 2, T + 22, '行玩家对所有 q 无差异（两行收益相同）', { 'text-anchor': 'middle', 'font-size': 12, 'font-weight': 700, fill: COLORS.row }));
  }

  // 均衡集合（绿色）先画在底层
  for (const s of graph.eqShapes) {
    const x0 = X(s.xLo);
    const x1 = X(s.xHi);
    const y0 = Y(s.yHi);
    const y1 = Y(s.yLo);
    const g = h('g', {});
    g.appendChild(h('title', {}, [`均衡集合 ${s.candId}（${s.kind}）：p₁∈[${fmt(s.xLo)},${fmt(s.xHi)}]，q₁∈[${fmt(s.yLo)},${fmt(s.yHi)}]`]));
    if (s.xLo.eq(s.xHi) && s.yLo.eq(s.yHi)) {
      g.appendChild(h('circle', { cx: x0, cy: Y(s.yLo), r: 8, fill: COLORS.ne, stroke: '#fff', 'stroke-width': 2.5 }));
    } else if (s.xLo.eq(s.xHi)) {
      g.appendChild(h('line', { x1: x0, y1: y0, x2: x1, y2: y1, stroke: COLORS.ne, 'stroke-width': 8, 'stroke-linecap': 'round', opacity: 0.5 }));
      g.appendChild(h('line', { x1: x0, y1: y0, x2: x1, y2: y1, stroke: COLORS.ne, 'stroke-width': 2.5 }));
    } else if (s.yLo.eq(s.yHi)) {
      g.appendChild(h('line', { x1: x0, y1: y0, x2: x1, y2: y1, stroke: COLORS.ne, 'stroke-width': 8, 'stroke-linecap': 'round', opacity: 0.5 }));
      g.appendChild(h('line', { x1: x0, y1: y0, x2: x1, y2: y1, stroke: COLORS.ne, 'stroke-width': 2.5 }));
    } else {
      g.appendChild(h('rect', { x: Math.min(x0, x1), y: Math.min(y0, y1), width: Math.abs(x1 - x0), height: Math.abs(y1 - y0), fill: COLORS.neSoft, stroke: COLORS.ne, 'stroke-width': 2 }));
    }
    svg.appendChild(g);
  }

  // 最佳回应对应段
  const drawPieces = (corr, color, dash) => {
    for (const p of corr.pieces) {
      let line;
      if (p.fixed === 'x') {
        const x = X(p.value);
        line = h('line', { x1: x, y1: Y(p.y0), x2: x, y2: Y(p.y1), stroke: color, 'stroke-width': p.kind === 'indiff' ? 3 : 4.5, 'stroke-linecap': 'round', ...(dash ? { 'stroke-dasharray': '7 5' } : {}) });
      } else {
        const y = Y(p.value);
        line = h('line', { x1: X(p.x0), y1: y, x2: X(p.x1), y2: y, stroke: color, 'stroke-width': p.kind === 'indiff' ? 3 : 4.5, 'stroke-linecap': 'round', ...(dash ? { 'stroke-dasharray': '7 5' } : {}) });
      }
      svg.appendChild(line);
    }
  };
  drawPieces(graph.row, COLORS.row, false);
  drawPieces(graph.col, COLORS.col, false);

  // 阈值标注
  if (graph.row.root) {
    const y = Y(graph.row.root);
    svg.appendChild(textNode(L - 8, y - 6, `q*=${fmt(graph.row.root)}`, { 'text-anchor': 'end', 'font-size': 11.5, 'font-weight': 800, fill: COLORS.row }));
  }
  if (graph.col.root) {
    const x = X(graph.col.root);
    svg.appendChild(textNode(x, Y(0) + 38, `p*=${fmt(graph.col.root)}`, { 'text-anchor': 'middle', 'font-size': 11.5, 'font-weight': 800, fill: COLORS.col }));
  }

  // 纯均衡星标
  for (const e of game.pureNE) {
    const px = X(e.i === 0 ? R(1) : R(0));
    const py = Y(e.j === 0 ? R(1) : R(0));
    svg.appendChild(textNode(px, py + 6, '★', { 'text-anchor': 'middle', 'font-size': 20, fill: '#ffffff', stroke: COLORS.ne, 'stroke-width': 1.2, 'paint-order': 'stroke', 'font-weight': 900 }));
  }

  el.appendChild(svg);
  return svg;
}
