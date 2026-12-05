// 轻量 Canvas 折线图：只负责绘制，所有数据来自 Simulator.history。
// 支持多序列、双 Y 轴量程、滚动时间窗、饱和区间底色与图例。

function drawRoundRect(ctx, x, y, w, h, r) {
  ctx.beginPath();
  ctx.moveTo(x + r, y);
  ctx.arcTo(x + w, y, x + w, y + h, r);
  ctx.arcTo(x + w, y + h, x, y + h, r);
  ctx.arcTo(x, y + h, x, y, r);
  ctx.arcTo(x, y, x + w, y, r);
  ctx.closePath();
}

export class TimeChart {
  // canvas, opts: { yLabel, yMin, yMax, windowS, formatY }
  constructor(canvas, opts = {}) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.opts = {
      yMin: 0, yMax: 100, windowS: 60,
      yLabel: '', formatY: (v) => v.toFixed(1),
      ...opts,
    };
    this.series = []; // { key, color, width, dashed, label }
  }

  configure(opts) {
    Object.assign(this.opts, opts);
  }

  setSeries(series) {
    this.series = series;
  }

  // histories: 与 series 对齐的历史数组（每个元素是 point 数组）
  // 共享同一时间轴；highlight: 可选 {t, label}[] 标注关键时刻
  draw(histories, endTime, highlight = []) {
    const { ctx, canvas } = this;
    const dpr = window.devicePixelRatio || 1;
    const cssW = canvas.clientWidth;
    const cssH = canvas.clientHeight;
    // 标签页隐藏时画布尺寸为 0，跳过本帧（恢复可见后下一帧自动重绘）
    if (cssW === 0 || cssH === 0) return;
    if (canvas.width !== Math.round(cssW * dpr) || canvas.height !== Math.round(cssH * dpr)) {
      canvas.width = Math.round(cssW * dpr);
      canvas.height = Math.round(cssH * dpr);
    }
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    const W = cssW;
    const H = cssH;
    const padL = 52;
    const padR = 12;
    const padT = 10;
    const padB = 24;
    const plotW = W - padL - padR;
    const plotH = H - padT - padB;
    const { yMin, yMax, windowS } = this.opts;
    const t0 = Math.max(0, endTime - windowS);
    const t1 = Math.max(endTime, t0 + 1e-6);
    const xOf = (t) => padL + ((t - t0) / (t1 - t0)) * plotW;
    const yOf = (v) => padT + (1 - (v - yMin) / (yMax - yMin)) * plotH;

    ctx.clearRect(0, 0, W, H);
    ctx.fillStyle = '#ffffff';
    drawRoundRect(ctx, 0.5, 0.5, W - 1, H - 1, 8);
    ctx.fill();
    ctx.strokeStyle = '#e3e6ec';
    ctx.stroke();

    // 网格与 Y 刻度
    ctx.font = '11px system-ui, sans-serif';
    ctx.textBaseline = 'middle';
    const ticks = 5;
    for (let i = 0; i <= ticks; i++) {
      const v = yMin + (yMax - yMin) * i / ticks;
      const y = yOf(v);
      ctx.strokeStyle = '#eef0f4';
      ctx.beginPath();
      ctx.moveTo(padL, y);
      ctx.lineTo(W - padR, y);
      ctx.stroke();
      ctx.fillStyle = '#8a909c';
      ctx.textAlign = 'right';
      ctx.fillText(this.opts.formatY(v), padL - 6, y);
    }

    // X 时间刻度（每 10 秒一格，跟随窗口）
    ctx.textAlign = 'center';
    ctx.textBaseline = 'top';
    const grid = 10;
    const firstTick = Math.ceil(t0 / grid) * grid;
    for (let t = firstTick; t <= t1; t += grid) {
      const x = xOf(t);
      ctx.strokeStyle = '#f3f4f7';
      ctx.beginPath();
      ctx.moveTo(x, padT);
      ctx.lineTo(x, padT + plotH);
      ctx.stroke();
      ctx.fillStyle = '#8a909c';
      ctx.fillText(t + 's', x, padT + plotH + 6);
    }

    // 饱和区间底色（取第一条历史的 saturated 标记）
    const base = histories[0];
    if (base) {
      let satStart = null;
      for (const p of base) {
        if (p.t < t0 || p.t > t1) continue;
        if (p.saturated && satStart == null) satStart = p.t;
        if (!p.saturated && satStart != null) {
          this._band(ctx, xOf(satStart), xOf(p.t), padT, plotH);
          satStart = null;
        }
      }
      if (satStart != null) this._band(ctx, xOf(satStart), xOf(t1), padT, plotH);
    }

    // 关键时刻竖线（如滞后响应起点）
    for (const h of highlight) {
      if (h.t < t0 || h.t > t1) continue;
      const x = xOf(h.t);
      ctx.save();
      ctx.setLineDash([4, 4]);
      ctx.strokeStyle = h.color || '#c0392b';
      ctx.beginPath();
      ctx.moveTo(x, padT);
      ctx.lineTo(x, padT + plotH);
      ctx.stroke();
      ctx.restore();
      if (h.label) {
        ctx.fillStyle = h.color || '#c0392b';
        ctx.textAlign = 'left';
        ctx.textBaseline = 'top';
        ctx.fillText(h.label, x + 4, padT + 2);
      }
    }

    // 数据线
    this.series.forEach((s, idx) => {
      const hist = histories[idx];
      if (!hist || hist.length < 1) return;
      ctx.save();
      ctx.strokeStyle = s.color;
      ctx.lineWidth = s.width || 1.8;
      if (s.dashed) ctx.setLineDash([5, 4]);
      ctx.beginPath();
      let started = false;
      let prevX = 0;
      let prevY = 0;
      for (const p of hist) {
        if (p.t < t0 - 0.001) continue;
        const x = xOf(p.t);
        const y = yOf(p[s.key]);
        if (!started) { ctx.moveTo(x, y); started = true; }
        else if (s.step) { ctx.lineTo(x, prevY); ctx.lineTo(x, y); } // 阶梯线（ZOH 信号）
        else ctx.lineTo(x, y);
        prevX = x;
        prevY = y;
      }
      ctx.stroke();
      ctx.restore();
    });

    // 图例
    ctx.textBaseline = 'middle';
    let lx = padL + 8;
    this.series.forEach((s) => {
      ctx.strokeStyle = s.color;
      ctx.lineWidth = s.width || 1.8;
      ctx.save();
      if (s.dashed) ctx.setLineDash([5, 4]);
      ctx.beginPath();
      ctx.moveTo(lx, padT + 8);
      ctx.lineTo(lx + 18, padT + 8);
      ctx.stroke();
      ctx.restore();
      ctx.fillStyle = '#3c4250';
      ctx.textAlign = 'left';
      ctx.fillText(s.label, lx + 23, padT + 8);
      lx += 23 + ctx.measureText(s.label).width + 18;
    });
  }

  _band(ctx, x1, x2, y, h) {
    if (x2 <= x1) return;
    ctx.fillStyle = 'rgba(231, 76, 60, 0.10)';
    ctx.fillRect(x1, y, x2 - x1, h);
  }
}
