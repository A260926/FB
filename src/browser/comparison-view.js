/*!
 * 原始输入 vs 最终动作 对比视图：
 * 上半部分滚动绘制原始轴 / 校准轴 / 死区输出曲线；
 * 下半部分是 8 个动作的持有时间条（最终动作）。
 * 另导出 drawTraceChart 供回放器绘制完整 trace 时间线与游标。
 */
(function () {
  'use strict';
  const TS = window.TS || (window.TS = {});
  const { setupCanvas, el } = TS.Dom;
  const { ACTION_DEFS } = TS.Actions;
  const { pickStick } = TS.GraphView;

  const MAX_SAMPLES = 480;

  class ComparisonView {
    constructor(canvas, diffEl) {
      this.canvas = canvas;
      this.diffEl = diffEl;
      this.history = [];
      this.surface = setupCanvas(canvas, 280);
      this._onResize = () => { this.surface = setupCanvas(this.canvas, 280); this.draw(); };
      window.addEventListener('resize', this._onResize);
    }

    push(frame, stick) {
      const s = stick || pickStick(frame, 0);
      const acts = {};
      for (const def of ACTION_DEFS) acts[def.id] = !!(frame.active && frame.active[def.id] && frame.active[def.id].length);
      this.history.push({
        t: frame.t,
        rx: s ? s.xRaw : 0, ry: s ? s.yRaw : 0,
        nx: s ? s.normX : 0, ny: s ? s.normY : 0,
        ox: s ? s.outX : 0, oy: s ? s.outY : 0,
        mag: s ? s.magnitude : 0,
        sector: s ? s.sector : 'C',
        acts
      });
      // 固定采样点滚动窗口（与帧时间单位无关：实时毫秒/回放秒都按点绘制）
      while (this.history.length > MAX_SAMPLES) this.history.shift();
    }

    updateDiff(station, frame, stick) {
      if (!this.diffEl) return;
      const s = stick || pickStick(frame, station.options.directionStick || 0);
      const activeActions = ACTION_DEFS.filter((d) => station.isActionHeld(d.id)).map((d) => d.short);
      const pills = [];
      if (s) {
        pills.push(`<span class="diff-pill">原始模长 r₀=<b>${Math.hypot(s.xRaw, s.yRaw).toFixed(2)}</b></span>`);
        pills.push(`<span class="diff-pill">校准后 r=<b>${s.radiusAfterNormalize.toFixed(2)}</b></span>`);
        pills.push(`<span class="diff-pill">死区输出 |v|=<b>${s.magnitude.toFixed(2)}</b></span>`);
        pills.push(`<span class="diff-pill">方位=<b>${TS.math.SECTOR_LABEL[s.sector] || s.sector}</b></span>`);
      }
      pills.push(`<span class="diff-pill">最终激活动作：<b>${activeActions.length ? activeActions.join(' / ') : '无'}</b></span>`);
      this.diffEl.innerHTML = pills.join('');
    }

    draw() {
      const { ctx, w, h } = this.surface;
      ctx.clearRect(0, 0, w, h);
      ctx.fillStyle = '#0a1120';
      ctx.fillRect(0, 0, w, h);

      const labelW = 44;
      const plot = { x0: labelW, x1: w - 8, y0: 16, y1: Math.round(h * 0.52) };
      const laneTop = plot.y1 + 14;
      const laneH = (h - laneTop - 8) / ACTION_DEFS.length;

      this._drawAxesPlot(ctx, plot);
      this._drawActionLanes(ctx, laneTop, laneH, labelW);

      if (!this.history.length) {
        ctx.fillStyle = 'rgba(148,163,184,0.7)';
        ctx.font = '13px system-ui';
        ctx.textAlign = 'center';
        ctx.fillText('等待输入：拖动摇杆 / 按住按钮，这里会显示原始与最终的差别', w / 2, h / 2);
      }
    }

    _xOfIndex(i, plot) {
      const n = Math.max(2, this.history.length);
      return plot.x0 + (i / (n - 1)) * (plot.x1 - plot.x0);
    }

    _yOf(v, plot) {
      const mid = (plot.y0 + plot.y1) / 2;
      const scale = (plot.y1 - plot.y0) / 2 / 1.15;
      return mid - v * scale;
    }

    _drawAxesPlot(ctx, plot) {
      // 网格与刻度
      ctx.font = '9px monospace';
      ctx.textAlign = 'right';
      for (const v of [-1, 0, 1]) {
        const y = this._yOf(v, plot);
        ctx.strokeStyle = v === 0 ? 'rgba(148,163,184,0.35)' : 'rgba(148,163,184,0.12)';
        ctx.lineWidth = 1;
        ctx.beginPath(); ctx.moveTo(plot.x0, y); ctx.lineTo(plot.x1, y); ctx.stroke();
        ctx.fillStyle = 'rgba(148,163,184,0.8)';
        ctx.fillText(String(v), plot.x0 - 5, y + 3);
      }
      ctx.fillStyle = 'rgba(148,163,184,0.65)';
      ctx.textAlign = 'left';
      ctx.fillText('轴曲线（8s 窗口）', plot.x0 + 4, plot.y0 - 4);

      const series = [
        { key: 'rx', color: '#94a3b8', width: 1, dash: [] },
        { key: 'ry', color: '#64748b', width: 1, dash: [3, 3] },
        { key: 'nx', color: '#22d3ee', width: 1.4, dash: [] },
        { key: 'ny', color: '#0e7490', width: 1.4, dash: [3, 3] },
        { key: 'ox', color: '#4ade80', width: 1.8, dash: [] },
        { key: 'oy', color: '#16a34a', width: 1.8, dash: [3, 3] }
      ];
      for (const sr of series) {
        if (this.history.length < 2) continue;
        ctx.strokeStyle = sr.color;
        ctx.lineWidth = sr.width;
        ctx.setLineDash(sr.dash);
        ctx.beginPath();
        this.history.forEach((row, i) => {
          const x = this._xOfIndex(i, plot);
          const y = this._yOf(row[sr.key], plot);
          if (i === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
        });
        ctx.stroke();
        ctx.setLineDash([]);
      }
    }

    _drawActionLanes(ctx, laneTop, laneH, labelW) {
      ACTION_DEFS.forEach((def, i) => {
        const y = laneTop + i * laneH;
        const hh = Math.max(8, laneH - 3);
        // 标签
        ctx.fillStyle = def.color;
        ctx.font = 'bold 10px system-ui';
        ctx.textAlign = 'right';
        ctx.fillText(def.short, labelW - 6, y + hh / 2 + 3.5);
        // 轨道
        ctx.fillStyle = 'rgba(148,163,184,0.08)';
        this._roundRect(ctx, labelW, y, this.surface.w - labelW - 8, hh, 4);
        ctx.fill();
        // 活跃段（逐采样点）
        if (this.history.length > 1) {
          ctx.fillStyle = def.color;
          this.history.forEach((row, i) => {
            if (!row.acts[def.id]) return;
            const x = this._xOfIndex(i, { x0: labelW, x1: this.surface.w - 8 });
            ctx.fillRect(x - 1, y + 1, 2.4, hh - 2);
          });
        }
      });
    }

    _roundRect(ctx, x, y, w, h, r) {
      const rr = Math.min(r, h / 2, w / 2);
      ctx.beginPath();
      ctx.moveTo(x + rr, y);
      ctx.arcTo(x + w, y, x + w, y + h, rr);
      ctx.arcTo(x + w, y + h, x, y + h, rr);
      ctx.arcTo(x, y + h, x, y, rr);
      ctx.arcTo(x, y, x + w, y, rr);
      ctx.closePath();
    }
  }

  /**
   * 回放器完整 trace 时间线图（带播放游标）。
   * @param {HTMLCanvasElement} canvas
   * @param {object} trace Recorder trace
   * @param {number} cursor 当前游标秒
   */
  function drawTraceChart(canvas, trace, cursor) {
    const surface = setupCanvas(canvas, 320);
    const { ctx, w, h } = surface;
    ctx.clearRect(0, 0, w, h);
    ctx.fillStyle = '#0a1120';
    ctx.fillRect(0, 0, w, h);
    if (!trace || !trace.frames || !trace.frames.length) {
      ctx.fillStyle = 'rgba(148,163,184,0.7)';
      ctx.font = '13px system-ui';
      ctx.textAlign = 'center';
      ctx.fillText('暂无记录：在回放器点“开始记录”，操作后停止即可回放', w / 2, h / 2);
      return;
    }

    const labelW = 44;
    const plot = { x0: labelW, x1: w - 8, y0: 14, y1: Math.round(h * 0.5) };
    const laneTop = plot.y1 + 12;
    const laneH = (h - laneTop - 6) / ACTION_DEFS.length;
    const dur = trace.duration || trace.frames[trace.frames.length - 1].t || 1;
    const xOf = (t) => plot.x0 + (t / dur) * (plot.x1 - plot.x0);
    const yOf = (v) => {
      const mid = (plot.y0 + plot.y1) / 2;
      const scale = (plot.y1 - plot.y0) / 2 / 1.15;
      return mid - v * scale;
    };

    // 轴曲线：取每帧第一个摇杆摘要
    ctx.font = '9px monospace';
    ctx.textAlign = 'right';
    for (const v of [-1, 0, 1]) {
      const y = yOf(v);
      ctx.strokeStyle = v === 0 ? 'rgba(148,163,184,0.3)' : 'rgba(148,163,184,0.1)';
      ctx.beginPath(); ctx.moveTo(plot.x0, y); ctx.lineTo(plot.x1, y); ctx.stroke();
      ctx.fillStyle = 'rgba(148,163,184,0.8)';
      ctx.fillText(String(v), plot.x0 - 5, y + 3);
    }
    const line = (key, color, width, dash) => {
      ctx.strokeStyle = color; ctx.lineWidth = width; ctx.setLineDash(dash || []);
      ctx.beginPath();
      let started = false;
      for (const f of trace.frames) {
        const s = (f.sticks || [])[0];
        if (!s || s[key] == null) continue;
        const x = xOf(f.t);
        const y = yOf(s[key]);
        if (!started) { ctx.moveTo(x, y); started = true; } else ctx.lineTo(x, y);
      }
      ctx.stroke(); ctx.setLineDash([]);
    };
    line('xRaw', '#94a3b8', 1, [3, 3]);
    line('yRaw', '#64748b', 1, [3, 3]);
    line('normX', '#22d3ee', 1.4);
    line('normY', '#0e7490', 1.4, [3, 3]);
    line('outX', '#4ade80', 1.8);
    line('outY', '#16a34a', 1.8, [3, 3]);

    // 动作 lanes
    ACTION_DEFS.forEach((def, i) => {
      const y = laneTop + i * laneH;
      const hh = Math.max(7, laneH - 3);
      ctx.fillStyle = def.color;
      ctx.font = 'bold 10px system-ui';
      ctx.textAlign = 'right';
      ctx.fillText(def.short, labelW - 6, y + hh / 2 + 3.5);
      ctx.fillStyle = 'rgba(148,163,184,0.08)';
      ctx.fillRect(labelW, y, w - labelW - 8, hh);
      ctx.fillStyle = def.color;
      for (const f of trace.frames) {
        const src = f.actions && f.actions[def.id];
        if (Array.isArray(src) && src.length) ctx.fillRect(xOf(f.t) - 0.5, y + 1, 1.6, hh - 2);
      }
    });

    // 游标
    const cx = xOf(Math.min(cursor, dur));
    ctx.strokeStyle = '#f8fafc';
    ctx.lineWidth = 1.5;
    ctx.beginPath(); ctx.moveTo(cx, 6); ctx.lineTo(cx, h - 4); ctx.stroke();
    ctx.fillStyle = '#f8fafc';
    ctx.beginPath(); ctx.moveTo(cx - 5, 6); ctx.lineTo(cx + 5, 6); ctx.lineTo(cx, 13); ctx.closePath(); ctx.fill();
  }

  TS.ComparisonView = { ComparisonView, drawTraceChart };
})();
