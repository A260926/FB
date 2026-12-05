// 二维纸样 Canvas 视图。
// 显式区分两类“负面积”：
//  - 材料翻面（turnedOver）：整片镜像，所有三角形带符号面积为负，画反面斜纹并标注“反面”；
//  - 内在翻转（triReport.flip）：材料正面朝上仍出现负面积，红色填充 + ⚠ 标记，绝不取绝对值隐藏。
// 接缝对位连线按弧长配对（数据来自 panel.js 的 seamGap2D），不按顶点序号。

export class View2D {
  constructor(canvas, onAnchorMove) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.onAnchorMove = onAnchorMove;
    this.panels = [];
    this.seamLayer = null;
    this.activePanelId = null;
    this.showStretch = false;
    this.scale = 3;
    this.offset = [40, 40];
    this.drag = null;
    this.fitted = false;
    this._bindControls();
  }

  // panels: [{id,name,positions(Map),triIndices,triReport,colors,turnedOver,anchors:[ids],visible}]
  setPanels(panels) {
    this.panels = panels;
    if (!this.fitted) {
      this.fitToContent();
      this.fitted = true;
    }
    this.render();
  }

  setSeamLayer(layer) {
    this.seamLayer = layer; // {gaps:[{point2A,point2B,gap,t}], pathA2, pathB2}
    this.render();
  }

  setActive(id) {
    this.activePanelId = id;
    this.render();
  }

  setShowStretch(v) {
    this.showStretch = v;
    this.render();
  }

  fitToContent() {
    let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
    for (const p of this.panels) {
      if (!p.visible) continue;
      for (const [, q] of p.positions) {
        minX = Math.min(minX, q[0]); maxX = Math.max(maxX, q[0]);
        minY = Math.min(minY, q[1]); maxY = Math.max(maxY, q[1]);
      }
    }
    if (!Number.isFinite(minX)) return;
    const cw = this.canvas.clientWidth || 700;
    const ch = this.canvas.clientHeight || 560;
    const sx = (cw - 80) / Math.max(1, maxX - minX);
    const sy = (ch - 80) / Math.max(1, maxY - minY);
    this.scale = Math.min(sx, sy, 6);
    this.offset = [40 - minX * this.scale, 40 - minY * this.scale];
  }

  toScreen(p) {
    return [p[0] * this.scale + this.offset[0], p[1] * this.scale + this.offset[1]];
  }

  toWorld(sx, sy) {
    return [(sx - this.offset[0]) / this.scale, (sy - this.offset[1]) / this.scale];
  }

  _bindControls() {
    const c = this.canvas;
    c.addEventListener('pointerdown', (e) => {
      c.setPointerCapture(e.pointerId);
      const rect = c.getBoundingClientRect();
      const sx = e.clientX - rect.left;
      const sy = e.clientY - rect.top;
      const hit = this._hitAnchor(sx, sy);
      if (hit) {
        this.drag = { kind: 'anchor', panelId: hit.panelId, anchor: hit.anchor, last: [sx, sy] };
      } else {
        this.drag = { kind: 'pan', last: [sx, sy] };
      }
    });
    c.addEventListener('pointermove', (e) => {
      if (!this.drag) return;
      const rect = c.getBoundingClientRect();
      const sx = e.clientX - rect.left;
      const sy = e.clientY - rect.top;
      if (this.drag.kind === 'pan') {
        this.offset[0] += sx - this.drag.last[0];
        this.offset[1] += sy - this.drag.last[1];
        this.drag.last = [sx, sy];
        this.render();
      } else {
        const world = this.toWorld(sx, sy);
        this.onAnchorMove(this.drag.panelId, this.drag.anchor, world, e.shiftKey);
      }
    });
    const end = () => (this.drag = null);
    c.addEventListener('pointerup', end);
    c.addEventListener('pointercancel', end);
    c.addEventListener('wheel', (e) => {
      e.preventDefault();
      const rect = c.getBoundingClientRect();
      const mx = e.clientX - rect.left;
      const my = e.clientY - rect.top;
      const before = this.toWorld(mx, my);
      const factor = 1 - Math.sign(e.deltaY) * 0.1;
      this.scale = Math.max(0.2, Math.min(20, this.scale * factor));
      const after = this.toWorld(mx, my);
      this.offset[0] += (after[0] - before[0]) * this.scale;
      this.offset[1] += (after[1] - before[1]) * this.scale;
      this.render();
    }, { passive: false });
  }

  _hitAnchor(sx, sy) {
    for (const p of this.panels) {
      if (!p.visible || p.id !== this.activePanelId) continue;
      for (let k = 0; k < 2; k++) {
        const q = this.toScreen(p.positions.get(p.anchors[k]));
        if (Math.hypot(q[0] - sx, q[1] - sy) <= 9) return { panelId: p.id, anchor: k };
      }
    }
    return null;
  }

  render() {
    const ctx = this.ctx;
    const dpr = Math.min(2, window.devicePixelRatio || 1);
    const w = Math.floor(this.canvas.clientWidth * dpr);
    const h = Math.floor(this.canvas.clientHeight * dpr);
    if (this.canvas.width !== w || this.canvas.height !== h) {
      this.canvas.width = w;
      this.canvas.height = h;
    }
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, this.canvas.clientWidth, this.canvas.clientHeight);
    ctx.fillStyle = '#fbfcfe';
    ctx.fillRect(0, 0, this.canvas.clientWidth, this.canvas.clientHeight);
    this._drawGrid(ctx);

    for (const p of this.panels) {
      if (p.visible) this._drawPanel(ctx, p);
    }
    if (this.seamLayer) this._drawSeam(ctx);
    for (const p of this.panels) {
      if (p.visible) this._drawAnchors(ctx, p);
    }
  }

  _drawGrid(ctx) {
    ctx.strokeStyle = '#eef1f5';
    ctx.lineWidth = 1;
    const step = 50 * this.scale;
    if (step < 8) return;
    ctx.beginPath();
    for (let x = this.offset[0] % step; x < this.canvas.clientWidth; x += step) {
      ctx.moveTo(x, 0); ctx.lineTo(x, this.canvas.clientHeight);
    }
    for (let y = this.offset[1] % step; y < this.canvas.clientHeight; y += step) {
      ctx.moveTo(0, y); ctx.lineTo(this.canvas.clientWidth, y);
    }
    ctx.stroke();
  }

  _drawPanel(ctx, p) {
    // 权威翻转状态与带符号面积来自内在展开（triReport），
    // 不随翻片镜像改变——负号永远可见，绝不取绝对值。
    const reportByTri = new Map(p.triReport.map((r) => [r.triIndex, r]));
    for (const t of p.triIndices) {
      const tri = p.meshTriangles[t];
      const q = tri.map((v) => this.toScreen(p.positions.get(v)));
      const report = reportByTri.get(t);
      const isIntrinsicFlip = report.flip;
      ctx.beginPath();
      ctx.moveTo(q[0][0], q[0][1]);
      ctx.lineTo(q[1][0], q[1][1]);
      ctx.lineTo(q[2][0], q[2][1]);
      ctx.closePath();
      if (isIntrinsicFlip) {
        // 内在翻转：红色警告填充，符号保留在数据与侧栏中。
        ctx.fillStyle = 'rgba(214, 45, 32, 0.42)';
        ctx.fill();
        ctx.strokeStyle = '#c12718';
        ctx.lineWidth = 2;
        ctx.stroke();
        const cx = (q[0][0] + q[1][0] + q[2][0]) / 3;
        const cy = (q[0][1] + q[1][1] + q[2][1]) / 3;
        ctx.fillStyle = '#8c1d12';
        ctx.font = 'bold 13px system-ui';
        ctx.textAlign = 'center';
        ctx.fillText('⚠ 翻转', cx, cy);
        // 显示内在带符号面积（含负号），不随翻片镜像变号。
        ctx.font = '11px system-ui';
        ctx.fillText('内在面积 ' + report.signedArea2.toFixed(1), cx, cy + 14);
      } else {
        ctx.fillStyle = p.turnedOver ? p.colors.back : p.colors.front;
        ctx.fill();
        if (p.turnedOver) this._hatch(ctx, q, 'rgba(60,60,70,0.28)');
        ctx.strokeStyle = p.id === this.activePanelId ? '#1d3a8a' : '#5a6472';
        ctx.lineWidth = p.id === this.activePanelId ? 1.6 : 0.8;
        ctx.stroke();
      }
    }
    // 裁片名称与材料面标记。
    const anyV = [...p.positions.values()].map((q) => this.toScreen(q));
    const minX = Math.min(...anyV.map((q) => q[0]));
    const minY = Math.min(...anyV.map((q) => q[1]));
    ctx.font = 'bold 13px system-ui';
    ctx.textAlign = 'left';
    ctx.fillStyle = '#1f2733';
    ctx.fillText(p.name, minX, minY - 8);
    ctx.font = '12px system-ui';
    ctx.fillStyle = p.turnedOver ? '#8a5a00' : '#17603a';
    ctx.fillText(p.turnedOver ? '材料面：反面（已翻片）' : '材料面：正面', minX, minY + 14);
  }

  _hatch(ctx, q, color) {
    ctx.save();
    ctx.beginPath();
    ctx.moveTo(q[0][0], q[0][1]);
    ctx.lineTo(q[1][0], q[1][1]);
    ctx.lineTo(q[2][0], q[2][1]);
    ctx.closePath();
    ctx.clip();
    ctx.strokeStyle = color;
    ctx.lineWidth = 1;
    const minX = Math.min(q[0][0], q[1][0], q[2][0]);
    const maxX = Math.max(q[0][0], q[1][0], q[2][0]);
    const minY = Math.min(q[0][1], q[1][1], q[2][1]);
    const maxY = Math.max(q[0][1], q[1][1], q[2][1]);
    ctx.beginPath();
    for (let x = minX - 20; x < maxX + 20; x += 7) {
      ctx.moveTo(x, maxY + 4);
      ctx.lineTo(x + (maxY - minY) + 8, minY - 4);
    }
    ctx.stroke();
    ctx.restore();
  }

  _drawSeam(ctx) {
    const layer = this.seamLayer;
    // 两侧接缝折线。
    for (const key of ['pathA2', 'pathB2']) {
      const path = layer[key];
      if (!path) continue;
      ctx.beginPath();
      path.forEach((q, i) => {
        const s = this.toScreen(q);
        if (i === 0) ctx.moveTo(s[0], s[1]); else ctx.lineTo(s[0], s[1]);
      });
      ctx.strokeStyle = key === 'pathA2' ? '#d97706' : '#7c3aed';
      ctx.lineWidth = 2.2;
      ctx.stroke();
    }
    // 弧长配对差异连线：绿=重合，红=偏差大。
    let maxGap = 1;
    for (const g of layer.gaps) maxGap = Math.max(maxGap, g.gap);
    for (const g of layer.gaps) {
      const a = this.toScreen(g.point2A);
      const b = this.toScreen(g.point2B);
      const u = Math.min(1, g.gap / maxGap);
      ctx.beginPath();
      ctx.moveTo(a[0], a[1]);
      ctx.lineTo(b[0], b[1]);
      ctx.strokeStyle = `rgba(${Math.round(40 + 200 * u)}, ${Math.round(170 - 140 * u)}, 60, 0.85)`;
      ctx.lineWidth = 1.4;
      ctx.stroke();
    }
  }

  _drawAnchors(ctx, p) {
    if (p.id !== this.activePanelId) return;
    for (let k = 0; k < 2; k++) {
      const s = this.toScreen(p.positions.get(p.anchors[k]));
      ctx.beginPath();
      ctx.arc(s[0], s[1], 7, 0, Math.PI * 2);
      ctx.fillStyle = k === 0 ? '#1d4ed8' : '#dc2626';
      ctx.fill();
      ctx.strokeStyle = '#fff';
      ctx.lineWidth = 2;
      ctx.stroke();
      ctx.fillStyle = '#111827';
      ctx.font = 'bold 11px system-ui';
      ctx.textAlign = 'center';
      ctx.fillText(k === 0 ? '锚1' : '锚2', s[0], s[1] - 11);
    }
  }
}
