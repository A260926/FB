// 渲染层：SVG 刻石视图、Canvas 钤印图与连通块图。
// 只负责把 core 的纯数据画出来，所有领域判断仍在 core.js。

import { allPlacedStrokes } from './glyphs.js';
import { cutStatus, buildPrintGrid, connectedComponents } from './core.js';

const SVG_NS = 'http://www.w3.org/2000/svg';
const INK = [178, 34, 34];
const PAPER = [247, 241, 227];
const PALETTE = [
  '#e6194b', '#3cb44b', '#4363d8', '#f58231', '#911eb4',
  '#42d4f4', '#f032e6', '#bfef45', '#fabed4', '#469990',
  '#dcbeff', '#9a6324', '#800000', '#aaffc3', '#808000',
  '#000075', '#a9a9a9', '#ffd8b1',
];

function el(name, attrs = {}, children = []) {
  const node = document.createElementNS(SVG_NS, name);
  for (const [k, v] of Object.entries(attrs)) node.setAttribute(k, v);
  for (const c of children) node.appendChild(c);
  return node;
}

function clear(node) {
  while (node.firstChild) node.removeChild(node.firstChild);
}

function rectPath(r) {
  return `M${r.x} ${r.y}h${r.w}v${r.h}h${-r.w}Z`;
}

function strokePath(s) {
  // evenodd：外框与孔都作为子路径，孔洞自动留空
  return [s.rect, ...s.holes].map(rectPath).join('');
}

export function clientToSvg(svg, clientX, clientY) {
  const pt = svg.createSVGPoint();
  pt.x = clientX;
  pt.y = clientY;
  const p = pt.matrixTransform(svg.getScreenCTM().inverse());
  return { x: p.x, y: p.y };
}

// ui: { tool: 'move'|'carve', preview: {from,to,width,riskStrokeKeys}|null }
export function renderSeal(svg, state, ui) {
  clear(svg);
  const size = state.sealSize;
  svg.setAttribute('viewBox', `0 0 ${size} ${size}`);

  // 印面底（石材）
  svg.appendChild(el('rect', {
    x: 0, y: 0, width: size, height: size,
    fill: '#d9c9a8', stroke: '#6b5b3e', 'stroke-width': 2,
  }));

  const glyphLayer = el('g', { 'data-layer': 'glyphs' });
  for (const inst of state.instances) {
    const group = el('g', {
      'data-kind': 'glyph',
      'data-id': inst.id,
      style: 'cursor:' + (ui.tool === 'move' ? 'grab' : 'default'),
    });
    for (const s of allPlacedStrokes([inst])) {
      group.appendChild(el('path', {
        d: strokePath(s),
        'fill-rule': 'evenodd',
        fill: '#8d7651',
        stroke: '#5c4a2d',
        'stroke-width': 1,
        'data-stroke-key': s.key,
        'data-thin': s.thin ? '1' : '0',
      }));
    }
    glyphLayer.appendChild(group);
  }
  svg.appendChild(glyphLayer);

  // 已确认刀路（几何冻结在印面坐标，不随字形移动）
  const cutLayer = el('g', { 'data-layer': 'cuts' });
  for (const cut of state.cuts) {
    const status = cutStatus(state, cut);
    cutLayer.appendChild(renderCut(cut, status));
  }
  if (ui.preview) cutLayer.appendChild(renderPreview(ui.preview));
  svg.appendChild(cutLayer);
}

function renderCut(cut, status) {
  const group = el('g', { 'data-kind': 'cut', 'data-id': cut.id });
  const color = status === 'mismatch' ? '#d7263d'
    : status === 'orphan' ? '#8a8f98'
    : cut.riskStrokeKeys.length ? '#e08a1e' : '#2b2b2b';
  group.appendChild(el('line', {
    x1: cut.from.x, y1: cut.from.y, x2: cut.to.x, y2: cut.to.y,
    stroke: color,
    'stroke-width': cut.width,
    'stroke-linecap': 'round',
    'stroke-dasharray': status === 'anchored' ? '' : '7 5',
    opacity: status === 'orphan' ? 0.55 : 0.9,
  }));
  for (const p of [cut.from, cut.to]) {
    group.appendChild(el('circle', { cx: p.x, cy: p.y, r: 2.2, fill: color }));
  }
  if (cut.riskStrokeKeys.length && status === 'anchored') {
    group.appendChild(warningMarker((cut.from.x + cut.to.x) / 2, (cut.from.y + cut.to.y) / 2));
  }
  if (status === 'mismatch') {
    group.appendChild(warningMarker((cut.from.x + cut.to.x) / 2, (cut.from.y + cut.to.y) / 2 - 8, '#d7263d'));
  }
  return group;
}

function renderPreview(preview) {
  const group = el('g', { 'data-kind': 'preview-cut' });
  const risky = preview.riskStrokeKeys.length > 0;
  group.appendChild(el('line', {
    x1: preview.from.x, y1: preview.from.y, x2: preview.to.x, y2: preview.to.y,
    stroke: risky ? '#d7263d' : '#1d4ed8',
    'stroke-width': preview.width,
    'stroke-linecap': 'round',
    'stroke-dasharray': '4 4',
    opacity: 0.75,
  }));
  if (risky) {
    group.appendChild(warningMarker(preview.to.x, preview.to.y - 8, '#d7263d'));
  }
  return group;
}

function warningMarker(x, y, color = '#e08a1e') {
  const g = el('g', { transform: `translate(${x} ${y})` });
  g.appendChild(el('path', {
    d: 'M0 -7 L6.5 5 L-6.5 5 Z',
    fill: color, stroke: '#fff', 'stroke-width': 1,
  }));
  g.appendChild(el('text', {
    x: 0, y: 3.5, 'text-anchor': 'middle',
    'font-size': 8, 'font-weight': 'bold', fill: '#fff',
  }, [document.createTextNode('!')]));
  return g;
}

function paintGrid(canvas, grid, res, colorFor) {
  const ctx = canvas.getContext('2d');
  const img = ctx.createImageData(res, res);
  for (let i = 0; i < grid.length; i += 1) {
    const [r, g, b] = colorFor(grid[i], i);
    const o = i * 4;
    img.data[o] = r;
    img.data[o + 1] = g;
    img.data[o + 2] = b;
    img.data[o + 3] = 255;
  }
  ctx.putImageData(img, 0, 0);
}

// 钤印图：纸面视角，红色印泥落在着墨格上（镜像已在 buildPrintGrid 完成）
export function renderPrint(canvas, state, res = 120) {
  const print = buildPrintGrid(state, res);
  paintGrid(canvas, print, res, (v) => (v ? INK : PAPER));
}

export function renderComponents(canvas, state, res = 120) {
  const { count, labels } = connectedComponents(state, res);
  const colors = PALETTE.map((hex) => {
    const n = parseInt(hex.slice(1), 16);
    return [(n >> 16) & 255, (n >> 8) & 255, n & 255];
  });
  paintGrid(canvas, labels, res, (v) => (v < 0 ? [38, 34, 28] : colors[v % colors.length]));
  return count;
}
