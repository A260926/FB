// SVG 渲染层：把草稿与当前姿态画到画布上。只负责绘制，不含求解逻辑。
const SVG_NS = 'http://www.w3.org/2000/svg';

function el(tag, attrs = {}, children = []) {
  const node = document.createElementNS(SVG_NS, tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (k === 'text') node.textContent = v;
    else node.setAttribute(k, v);
  }
  for (const c of children) node.appendChild(c);
  return node;
}

export class Renderer {
  constructor(svg) {
    this.svg = svg;
    this.root = el('g', { class: 'world' });
    this.railLayer = el('g', { class: 'rails' });
    this.barLayer = el('g', { class: 'bars' });
    this.groundLayer = el('g', { class: 'grounds' });
    this.jointLayer = el('g', { class: 'joints' });
    this.overlayLayer = el('g', { class: 'overlays' });
    this.root.append(this.railLayer, this.groundLayer, this.barLayer, this.jointLayer, this.overlayLayer);
    this.svg.appendChild(this.root);
    this.scale = 1;
    this.offset = { x: 0, y: 0 };
  }

  // 依据所有铰的位置计算适配变换
  fit(draft, pose, pad = 70) {
    const pts = [...draft.joints.values()].map((j) => (pose && pose.has(j.id) ? pose.get(j.id) : j));
    if (!pts.length) { this.scale = 1; this.offset = { x: 80, y: 120 }; this.apply(); return; }
    const xs = pts.map((p) => p.x); const ys = pts.map((p) => p.y);
    const minX = Math.min(...xs) - pad; const maxX = Math.max(...xs) + pad;
    const minY = Math.min(...ys) - pad; const maxY = Math.max(...ys) + pad;
    const rect = this.svg.getBoundingClientRect();
    const w = rect.width || 800; const h = rect.height || 620;
    const sx = w / (maxX - minX);
    const sy = h / (maxY - minY);
    this.scale = Math.min(sx, sy, 1.6);
    this.offset = {
      x: (w - this.scale * (minX + maxX)) / 2,
      y: (h - this.scale * (minY + maxY)) / 2,
    };
    this.apply();
  }

  apply() {
    this.root.setAttribute('transform', `translate(${this.offset.x},${this.offset.y}) scale(${this.scale})`);
  }

  toWorld(clientX, clientY) {
    const rect = this.svg.getBoundingClientRect();
    const x = (clientX - rect.left - this.offset.x) / this.scale;
    const y = (clientY - rect.top - this.offset.y) / this.scale;
    return { x, y };
  }

  clear(layer) { while (layer.firstChild) layer.removeChild(layer.firstChild); }

  render(state) {
    const { draft, pose, conflict, redundant, inputId, pinned, pendingJoint, replayPose } = state;
    const shown = replayPose || pose;
    for (const layer of [this.railLayer, this.groundLayer, this.barLayer, this.jointLayer, this.overlayLayer]) {
      this.clear(layer);
    }
    const posOf = (id) => (shown && shown.has(id) ? shown.get(id) : draft.joints.get(id));

    // 滑轨
    for (const j of draft.joints.values()) {
      if (!j.rail) continue;
      const origin = j.rail.through && shown && shown.has(j.rail.through)
        ? shown.get(j.rail.through)
        : posOf(j.id);
      const len = 130;
      const c = Math.cos(j.rail.angle); const s = Math.sin(j.rail.angle);
      this.railLayer.appendChild(el('line', {
        class: 'rail-line',
        x1: origin.x - len * c, y1: origin.y - len * s,
        x2: origin.x + len * c, y2: origin.y + len * s,
        'data-rail': j.id,
      }));
      // 原点处垂直小刻线
      const nx = -s * 9; const ny = c * 9;
      this.railLayer.appendChild(el('line', {
        class: 'rail-tick',
        x1: origin.x - nx, y1: origin.y - ny, x2: origin.x + nx, y2: origin.y + ny,
      }));
    }

    // 固定铰支座（三角形 + 阴影线）
    for (const j of draft.joints.values()) {
      if (!j.fixed) continue;
      const p = posOf(j.id);
      const g = el('g', { class: 'ground' });
      g.appendChild(el('path', {
        class: 'ground-hatch',
        d: `M ${p.x - 13} ${p.y + 11} L ${p.x + 13} ${p.y + 11} L ${p.x} ${p.y} Z`,
        fill: '#eef1f6',
      }));
      for (let i = -2; i <= 2; i++) {
        g.appendChild(el('line', {
          class: 'ground-hatch',
          x1: p.x + i * 6 - 4, y1: p.y + 19,
          x2: p.x + i * 6 + 2, y2: p.y + 12,
        }));
      }
      this.groundLayer.appendChild(g);
    }

    // 杆
    for (const bar of draft.bars.values()) {
      const pa = posOf(bar.a); const pb = posOf(bar.b);
      if (!pa || !pb) continue;
      const cls = ['bar-line'];
      if (conflict?.bars?.has(bar.id)) cls.push('conflict');
      else if (redundant?.has(bar.id)) cls.push('redundant');
      const line = el('line', {
        class: cls.join(' '), x1: pa.x, y1: pa.y, x2: pb.x, y2: pb.y,
        'data-bar': bar.id,
      });
      const L = document.createElementNS(SVG_NS, 'title');
      L.textContent = `杆 ${bar.a}–${bar.b}，长度 ${bar.length}（求解中保持不变）`;
      line.appendChild(L);
      this.barLayer.appendChild(line);
      // 长度标签
      const mx = (pa.x + pb.x) / 2; const my = (pa.y + pb.y) / 2;
      this.barLayer.appendChild(el('text', {
        class: 'joint-label', x: mx, y: my - 8, text: String(bar.length),
      }));
    }

    // 铰
    for (const j of draft.joints.values()) {
      const p = posOf(j.id);
      if (!p) continue;
      const cls = ['joint-circle'];
      if (j.fixed) cls.push('fixed');
      if (j.id === inputId) cls.push('input');
      if (pinned?.has(j.id)) cls.push('pinned');
      if (conflict?.joints?.has(j.id)) cls.push('conflict');
      if (j.id === pendingJoint) cls.push('input');
      this.jointLayer.appendChild(el('circle', {
        class: cls.join(' '), cx: p.x, cy: p.y, r: 8,
        'data-joint': j.id,
      }));
      this.jointLayer.appendChild(el('text', {
        class: 'joint-label', x: p.x, y: p.y - 14, text: j.id,
      }));
      if (pinned?.has(j.id) && !j.fixed) {
        this.overlayLayer.appendChild(el('circle', {
          class: 'pin-marker', cx: p.x, cy: p.y, r: 3.2,
        }));
      }
    }

    // 冲突脉冲环
    if (conflict?.joints) {
      for (const id of conflict.joints) {
        const p = posOf(id);
        if (p) this.overlayLayer.appendChild(el('circle', { class: 'conflict-ring', cx: p.x, cy: p.y, r: 13 }));
      }
    }
  }
}
