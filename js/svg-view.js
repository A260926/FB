/*!
 * SVG 结构编辑视图：负责把四个取代基分子图布局为二维结构图并处理点选。
 * 布局是“示意性树布局”（中心碳四槽位沿上/右/下/左展开），与 WebGL 的四面体
 * 立体坐标相互独立；两者共享同一份 state 与 selection，通过 app 控制器联动。
 */
(function (root) {
  'use strict';
  const C = root.StereoCore;
  const SVG_NS = 'http://www.w3.org/2000/svg';

  function el(name, attrs, parent) {
    const node = document.createElementNS(SVG_NS, name);
    if (attrs) for (const k of Object.keys(attrs)) {
      if (k === 'text') node.textContent = attrs[k];
      else node.setAttribute(k, attrs[k]);
    }
    if (parent) parent.appendChild(node);
    return node;
  }

  // 四个槽位在 SVG 示意图中的展开方向（屏幕坐标，y 向下）
  const SLOT_DIRS = [[0, -1], [1, 0], [0, 1], [-1, 0]];
  const ROOT_R0 = 118;   // 中心到根的距离
  const DEPTH_DX = 88;   // 沿生长方向每层间距
  const LEAF_DY = 31;    // 叶节点沿垂直方向的间距

  function computeLayout(state) {
    const positions = new Map(); // "slot:atomId" -> {x,y}
    const rootPos = [];
    const center = { x: 0, y: 0 };

    state.slots.forEach((slot, i) => {
      const graph = slot.graph;
      const dir = SLOT_DIRS[i] || [1, 0];
      const anchor = { x: dir[0] * ROOT_R0, y: dir[1] * ROOT_R0 };
      rootPos[i] = anchor;
      if (!graph.rootId) return;

      const tree = C.rootedTree(graph);
      const local = new Map();
      let leaf = 0;
      (function assign(id, depth) {
        const kids = tree.children.get(id) || [];
        if (kids.length === 0) {
          local.set(id, { x: depth * DEPTH_DX, y: leaf * LEAF_DY });
          leaf += 1;
        } else {
          kids.forEach((k) => assign(k.id, depth + 1));
          const ys = kids.map((k) => local.get(k.id).y);
          local.set(id, { x: depth * DEPTH_DX, y: ys.reduce((a, b) => a + b, 0) / ys.length });
        }
      })(graph.rootId, 0);

      // 以根为原点居中，再把局部 +x（生长方向）旋转到槽位方向
      const rootLocal = local.get(graph.rootId);
      const theta = Math.atan2(dir[1], dir[0]);
      const cos = Math.cos(theta), sin = Math.sin(theta);
      for (const [id, l] of local) {
        const lx = l.x - rootLocal.x;
        const ly = l.y - rootLocal.y;
        positions.set(i + ':' + id, {
          x: anchor.x + lx * cos - ly * sin,
          y: anchor.y + lx * sin + ly * cos
        });
      }
    });

    // 计算包围盒（含原子半径与 ID 标签留白）
    let minX = -30, minY = -30, maxX = 30, maxY = 30;
    function expand(x, y, r) {
      minX = Math.min(minX, x - r); maxX = Math.max(maxX, x + r);
      minY = Math.min(minY, y - r - 14); maxY = Math.max(maxY, y + r + 6);
    }
    expand(0, 0, 24);
    state.slots.forEach((slot, i) => {
      const rp = rootPos[i];
      if (rp) expand(rp.x, rp.y, 22);
      for (const a of slot.graph.atoms) {
        const p = positions.get(i + ':' + a.id);
        if (p) expand(p.x, p.y, C.ELEMENTS[a.element].radius2d + 2);
      }
    });
    const pad = 42;
    const vb = { x: minX - pad, y: minY - pad, w: maxX - minX + pad * 2, h: maxY - minY + pad * 2 };
    return { positions, rootPos, center, vb };
  }

  class SvgView {
    constructor(svg, callbacks) {
      this.svg = svg;
      this.cb = callbacks || {};
      this._onClick = this._onClick.bind(this);
      svg.addEventListener('click', this._onClick);
    }

    _onClick(e) {
      const atomGroup = e.target.closest ? e.target.closest('[data-atom-id]') : null;
      if (atomGroup) {
        const slot = Number(atomGroup.getAttribute('data-slot'));
        const id = atomGroup.getAttribute('data-atom-id');
        if (this.cb.onSelect) this.cb.onSelect(slot, id);
        return;
      }
      const center = e.target.closest ? e.target.closest('[data-center="1"]') : null;
      if (center && this.cb.onSelectCenter) this.cb.onSelectCenter();
    }

    update(state, analysis, selection, opts) {
      this.state = state;
      this.analysis = analysis;
      this.selection = selection || { slot: null, atomId: null };
      this.opts = opts || {};
      const svg = this.svg;
      while (svg.firstChild) svg.removeChild(svg.firstChild);

      const layout = computeLayout(state);
      svg.setAttribute('viewBox', layout.vb.x.toFixed(1) + ' ' + layout.vb.y.toFixed(1) + ' ' +
        layout.vb.w.toFixed(1) + ' ' + layout.vb.h.toFixed(1));
      svg.setAttribute('preserveAspectRatio', 'xMidYMid meet');

      const gBonds = el('g', { class: 'svg-layer svg-bonds' }, svg);
      const gBadges = el('g', { class: 'svg-layer svg-badges' }, svg);
      const gAtoms = el('g', { class: 'svg-layer svg-atoms' }, svg);

      const posOf = (slot, id) => layout.positions.get(slot + ':' + id);

      /* ---- 中心 → 四个根的单键 ---- */
      state.slots.forEach((slot, i) => {
        const rp = layout.rootPos[i];
        if (!rp || !slot.graph.rootId) return;
        const line = el('line', {
          x1: 0, y1: 0, x2: rp.x, y2: rp.y,
          class: 'bond center-bond', 'stroke-linecap': 'round'
        }, gBonds);
        el('title', {}, line).textContent = '中心碳—槽' + (i + 1) + ' 取代基根（单键）';

        // 优先级名次徽章（画在键中点）
        const rank = analysis ? analysis.ranks[i] : i + 1;
        const mx = rp.x / 2, my = rp.y / 2;
        const color = C.RANK_COLORS[(rank - 1) % 4];
        el('circle', { cx: mx, cy: my, r: 13.5, fill: '#ffffff', stroke: color, 'stroke-width': 2.5 }, gBadges);
        const t = el('text', {
          x: mx, y: my + 0.5, class: 'rank-badge-text', fill: color,
          'text-anchor': 'middle', 'dominant-baseline': 'central'
        }, gBadges);
        t.textContent = String(rank);
      });

      /* ---- 槽位内部键（含双键/三键的并行线） ---- */
      state.slots.forEach((slot, i) => {
        const graph = slot.graph;
        for (const b of graph.bonds) {
          const pA = posOf(i, b.a), pB = posOf(i, b.b);
          if (!pA || !pB) continue;
          const dx = pB.x - pA.x, dy = pB.y - pA.y;
          const len = Math.hypot(dx, dy) || 1;
          const ux = dx / len, uy = dy / len;       // 键方向
          const px = -uy, py = ux;                  // 垂直方向
          const drawLine = (off, width, cls) => {
            const line = el('line', {
              x1: pA.x + px * off, y1: pA.y + py * off,
              x2: pB.x + px * off, y2: pB.y + py * off,
              class: 'bond ' + cls, 'stroke-linecap': 'round'
            }, gBonds);
            const orderName = b.order === 1 ? '单键' : b.order === 2 ? '双键' : '三键';
            el('title', {}, line).textContent = orderName + ' ' + b.a + '—' + b.b +
              '（' + (C.findAtom(graph, b.a)?.element || '?') + '–' + (C.findAtom(graph, b.b)?.element || '?') + '）';
          };
          if (b.order === 1) drawLine(0, 4.6, 'bond-single');
          else if (b.order === 2) { drawLine(-4.6, 2.7, 'bond-double'); drawLine(4.6, 2.7, 'bond-double'); }
          else { drawLine(-5.6, 2.2, 'bond-triple'); drawLine(0, 2.2, 'bond-triple'); drawLine(5.6, 2.2, 'bond-triple'); }
        }
      });

      /* ---- 中心碳 ---- */
      const cg = el('g', { class: 'atom-group center-atom', 'data-center': '1' }, gAtoms);
      el('title', {}, cg).textContent = '中心碳：四个取代基的手性中心';
      el('circle', { cx: 0, cy: 0, r: 24, class: 'atom-hit' }, cg);
      el('circle', { cx: 0, cy: 0, r: 20, class: 'atom-core center-core' }, cg);
      const ct = el('text', { x: 0, y: 1, class: 'atom-symbol center-symbol', 'text-anchor': 'middle', 'dominant-baseline': 'central' }, cg);
      ct.textContent = 'C';

      /* ---- 原子 ---- */
      state.slots.forEach((slot, i) => {
        const graph = slot.graph;
        for (const a of graph.atoms) {
          const p = posOf(i, a.id);
          if (!p) continue;
          const meta = C.ELEMENTS[a.element];
          const r = meta.radius2d;
          const isSel = this.selection && this.selection.slot === i && this.selection.atomId === a.id;
          const g = el('g', {
            class: 'atom-group' + (isSel ? ' selected' : ''),
            'data-slot': String(i), 'data-atom-id': a.id
          }, gAtoms);
          el('title', {}, g).textContent = '槽' + (i + 1) + ' · ' + meta.name + ' ' + a.element +
            '（身份 ' + a.id + '）' + (a.id === graph.rootId ? ' · 取代基根原子' : '');
          // 扩大点击热区
          el('circle', { cx: p.x, cy: p.y, r: r + 7, class: 'atom-hit' }, g);
          if (isSel) {
            el('circle', { cx: p.x, cy: p.y, r: r + 8, class: 'selection-halo' }, g);
            el('circle', { cx: p.x, cy: p.y, r: r + 4.5, class: 'selection-ring' }, g);
          }
          el('circle', { cx: p.x, cy: p.y, r: r, class: 'atom-core', fill: meta.color, stroke: 'rgba(18,22,33,0.55)', 'stroke-width': 1.6 }, g);
          const sym = el('text', {
            x: p.x, y: p.y + 0.5, class: 'atom-symbol', fill: meta.text,
            'font-size': a.element.length > 1 ? 12.5 : 15.5,
            'text-anchor': 'middle', 'dominant-baseline': 'central'
          }, g);
          sym.textContent = a.element;
          if (this.opts.showIds) {
            const idt = el('text', { x: p.x, y: p.y + r + 12, class: 'atom-id-label', 'text-anchor': 'middle' }, g);
            idt.textContent = a.id;
          }
          // 槽位序号角标（标在根原子上）
          if (a.id === graph.rootId) {
            const bx = p.x + r * 0.78, by = p.y - r * 0.78;
            el('circle', { cx: bx, cy: by, r: 9.5, class: 'slot-chip' }, g);
            const st = el('text', {
              x: bx, y: by + 0.4, class: 'slot-chip-text',
              'text-anchor': 'middle', 'dominant-baseline': 'central'
            }, g);
            st.textContent = String(i + 1);
          }
        }
      });
    }
  }

  root.SvgView = SvgView;
  root.SvgLayout = { computeLayout, SLOT_DIRS };
})(typeof self !== 'undefined' ? self : globalThis);
