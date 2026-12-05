// Canvas 版 Smith 图渲染：只负责绘制与坐标换算，不含业务状态。
// Γ 平面：u=ReΓ 向右，v=ImΓ 向上（绘制时翻转 canvas 的 y）。

import { c } from './complex.js';

const R_GRID = [0.2, 0.5, 1, 2, 5];
const X_GRID = [0.2, 0.5, 1, 2, 5];

export class SmithChart {
  constructor(canvas) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.center = { x: 0, y: 0 };
    this.radius = 0;
    this.dpr = 1;
  }

  // 按容器尺寸与设备像素比重设位图，返回是否发生了尺寸变化。
  resize() {
    const rect = this.canvas.getBoundingClientRect();
    const size = Math.max(200, Math.min(rect.width, rect.height));
    const dpr = (typeof globalThis !== 'undefined' && globalThis.window?.devicePixelRatio) || 1;
    const w = Math.round(rect.width * dpr);
    const h = Math.round(rect.height * dpr);
    const changed = this.canvas.width !== w || this.canvas.height !== h;
    if (changed) {
      this.canvas.width = w;
      this.canvas.height = h;
    }
    this.dpr = dpr;
    this.cssWidth = rect.width;
    this.cssHeight = rect.height;
    this.radius = (size / 2) * 0.84;
    this.center = { x: rect.width / 2, y: rect.height / 2 };
    return changed;
  }

  // Γ 坐标 -> CSS 像素
  toPixel(g) {
    return {
      x: this.center.x + g.re * this.radius,
      y: this.center.y - g.im * this.radius,
    };
  }

  // CSS 像素 -> Γ（圆外点会被截断到单位圆，供吸附使用）
  toGamma(px, py) {
    let re = (px - this.center.x) / this.radius;
    let im = -(py - this.center.y) / this.radius;
    const m = Math.hypot(re, im);
    if (m > 1) { re /= m; im /= m; }
    return c(re, im);
  }

  render(view) {
    const ctx = this.ctx;
    ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
    ctx.clearRect(0, 0, this.cssWidth, this.cssHeight);
    this.drawGrid(view?.showAdmittance !== false);
    this.drawAngleScale();
    if (view?.chains) {
      for (const chain of view.chains) this.drawChain(chain, view);
    }
  }

  drawGrid(showAdmittance) {
    const ctx = this.ctx;
    const { x: cx, y: cy } = this.center;
    const R = this.radius;

    // 外圆（r=0 / |Γ|=1）
    ctx.beginPath();
    ctx.arc(cx, cy, R, 0, Math.PI * 2);
    ctx.fillStyle = '#fbfcfd';
    ctx.fill();
    ctx.lineWidth = 1.4;
    ctx.strokeStyle = '#33415c';
    ctx.stroke();

    // 实轴
    ctx.beginPath();
    ctx.moveTo(cx - R, cy);
    ctx.lineTo(cx + R, cy);
    ctx.lineWidth = 1;
    ctx.strokeStyle = '#33415c';
    ctx.stroke();

    // —— 阻抗网格 ——
    ctx.strokeStyle = 'rgba(51, 65, 92, 0.55)';
    ctx.fillStyle = '#5a6b8c';
    ctx.lineWidth = 1;
    ctx.font = '10px system-ui, sans-serif';
    for (const r of R_GRID) {
      // 等 r 圆：圆心 (r/(r+1), 0)，半径 1/(r+1)
      const ccx = cx + (r / (r + 1)) * R;
      ctx.beginPath();
      ctx.arc(ccx, cy, R / (r + 1), 0, Math.PI * 2);
      ctx.stroke();
      ctx.fillText(String(r), ccx - 3, cy - 4);
    }
    for (const x of X_GRID) {
      // 等 x 弧：圆心 (1, 1/x)，半径 1/|x|
      this.drawReactanceArc(x, '#33415c', 0.55);
      this.drawReactanceArc(-x, '#33415c', 0.55);
    }

    // —— 导纳网格（并联元件沿它移动）——
    if (showAdmittance) {
      ctx.save();
      ctx.setLineDash([4, 4]);
      ctx.strokeStyle = 'rgba(47, 111, 237, 0.5)';
      ctx.fillStyle = 'rgba(47, 111, 237, 0.85)';
      for (const g of R_GRID) {
        const ccx = cx - (g / (g + 1)) * R;
        ctx.beginPath();
        ctx.arc(ccx, cy, R / (g + 1), 0, Math.PI * 2);
        ctx.stroke();
      }
      for (const b of X_GRID) {
        this.drawSusceptanceArc(b);
        this.drawSusceptanceArc(-b);
      }
      ctx.restore();
    }

    // 图心 Γ=0（匹配点）
    ctx.beginPath();
    ctx.arc(cx, cy, 2.5, 0, Math.PI * 2);
    ctx.fillStyle = '#1a7f37';
    ctx.fill();
  }

  // 等电抗弧（阻抗网格）。x>0 在上半平面。
  drawReactanceArc(x, color, alpha) {
    const ctx = this.ctx;
    const { x: cx, y: cy } = this.center;
    const R = this.radius;
    const ccx = cx + R;                 // Γ 平面 u=1
    const ccy = cy - (1 / x) * R;       // Γ 平面 v=1/x（注意 y 翻转）
    const rr = R / Math.abs(x);
    ctx.save();
    ctx.globalAlpha = alpha;
    ctx.strokeStyle = color;
    ctx.beginPath();
    if (x > 0) ctx.arc(ccx, ccy, rr, Math.PI, Math.PI * 1.5); // 上半
    else ctx.arc(ccx, ccy, rr, Math.PI * 1.5, Math.PI * 2);   // 下半
    ctx.stroke();
    ctx.restore();
  }

  // 等电纳弧（导纳网格，阻抗网格关于图心旋转 180°）。
  drawSusceptanceArc(b) {
    const ctx = this.ctx;
    const { x: cx, y: cy } = this.center;
    const R = this.radius;
    const ccx = cx - R;                 // u=-1
    const ccy = cy - (1 / b) * R;
    const rr = R / Math.abs(b);
    ctx.beginPath();
    if (b > 0) ctx.arc(ccx, ccy, rr, 0, Math.PI * 0.5);
    else ctx.arc(ccx, ccy, rr, Math.PI * 0.5, Math.PI);
    ctx.stroke();
  }

  // 外圈角度 / 向源波长刻度（传输线旋转读刻度用）。
  drawAngleScale() {
    const ctx = this.ctx;
    const { x: cx, y: cy } = this.center;
    const R = this.radius;
    ctx.font = '9px system-ui, sans-serif';
    ctx.fillStyle = '#7a8699';
    ctx.strokeStyle = '#7a8699';
    for (let deg = 0; deg < 360; deg += 15) {
      const a = (deg * Math.PI) / 180;
      const r1 = R + (deg % 45 === 0 ? 7 : 4);
      const r2 = R + 1;
      ctx.beginPath();
      ctx.moveTo(cx + r2 * Math.cos(a), cy - r2 * Math.sin(a));
      ctx.lineTo(cx + r1 * Math.cos(a), cy - r1 * Math.sin(a));
      ctx.lineWidth = deg % 45 === 0 ? 1 : 0.6;
      ctx.stroke();
      if (deg % 45 === 0 && deg !== 0) {
        ctx.fillText(`${deg}°`, cx + (R + 18) * Math.cos(a) - 8, cy - (R + 18) * Math.sin(a) + 3);
      }
    }
    ctx.fillText('向源波长刻度（角度=−2βl）', cx - 62, cy + R + 32);
  }

  drawChain(chain, view) {
    const ctx = this.ctx;
    const color = chain.color;
    const selected = view.selection
      && view.selection.networkId === chain.networkId
      ? view.selection.nodeIndex
      : -1;
    const revealUpTo = view.reveal?.[chain.networkId]; // 逐级查看：只画到该节点

    // 轨迹
    ctx.lineWidth = 2;
    ctx.strokeStyle = color;
    for (let i = 0; i < chain.nodes.length - 1; i++) {
      if (revealUpTo !== undefined && i + 1 > revealUpTo) break;
      const locus = chain.loci[i];
      ctx.beginPath();
      locus.forEach((g, k) => {
        const p = this.toPixel(g);
        if (k === 0) ctx.moveTo(p.x, p.y);
        else ctx.lineTo(p.x, p.y);
      });
      ctx.globalAlpha = 0.85;
      ctx.stroke();
      ctx.globalAlpha = 1;
    }

    // 节点
    chain.nodes.forEach((node, i) => {
      if (revealUpTo !== undefined && i > revealUpTo) return;
      const p = this.toPixel(node.gamma);
      const isSel = i === selected;
      const boundary = node.state.kind !== 'finite';

      ctx.beginPath();
      if (boundary) {
        // 开/短路用方块，区别于普通圆点
        const s = isSel ? 8 : 6;
        ctx.rect(p.x - s / 2, p.y - s / 2, s, s);
      } else {
        ctx.arc(p.x, p.y, isSel ? 6.5 : 4.5, 0, Math.PI * 2);
      }
      ctx.fillStyle = i === 0 ? '#ffffff' : color;
      ctx.fill();
      ctx.lineWidth = isSel ? 2.5 : 1.5;
      ctx.strokeStyle = isSel ? '#111827' : color;
      ctx.stroke();

      if (isSel) {
        ctx.beginPath();
        ctx.arc(p.x, p.y, 11, 0, Math.PI * 2);
        ctx.lineWidth = 1.5;
        ctx.strokeStyle = 'rgba(17,24,39,0.45)';
        ctx.stroke();
      }

      // 序号与边界文字
      ctx.font = 'bold 10px system-ui, sans-serif';
      ctx.fillStyle = '#111827';
      const label = boundary
        ? `${i} ${node.state.kind === 'open' ? '开路' : '短路'}`
        : String(i);
      ctx.fillText(label, p.x + 8, p.y - 7);
    });
  }

  // 命中测试：返回距离点击位置最近的节点（在容差内），否则 null。
  hitTest(chains, px, py, tol = 12) {
    let best = null;
    let bestD = tol;
    for (const chain of chains) {
      const revealUpTo = chain.reveal;
      chain.nodes.forEach((node, i) => {
        if (revealUpTo !== undefined && i > revealUpTo) return;
        const p = this.toPixel(node.gamma);
        const d = Math.hypot(p.x - px, p.y - py);
        if (d <= bestD) {
          bestD = d;
          best = { networkId: chain.networkId, nodeIndex: i };
        }
      });
    }
    return best;
  }
}
