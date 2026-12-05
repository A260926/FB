// 原生 JavaScript Canvas 时间图：每条电源轨一条泳道，
// 绘制状态色带、合格带、欠压线、合成电压曲线和事件标记。
// 不依赖任何第三方库。

const STATE_META = {
  off:       { text: '关闭',   color: '#6b7689' },
  ramping:   { text: '爬升中', color: '#4f8cff' },
  observing: { text: '观察中', color: '#f0a73a' },
  ready:     { text: '就绪',   color: '#37c26b' },
  failed:    { text: '失败',   color: '#ef5b6b' },
  blocked:   { text: '阻塞',   color: '#a471e8' },
};

const EVENT_META = {
  session_init:      { text: '会话',     color: '#93a0b8' },
  run_start:         { text: '启动',     color: '#4f8cff' },
  ramp_pending:      { text: '等待上游', color: '#8aa4d8' },
  ramp_begin:        { text: '爬升开始', color: '#4f8cff' },
  ramp_done_wait:    { text: '爬升等待', color: '#8aa4d8' },
  observe_begin:     { text: '进入观察', color: '#f0a73a' },
  stable_begin:      { text: '计时开始', color: '#f5cf85' },
  stable_restart:    { text: '重新计时', color: '#f0a73a' },
  stable_reset:      { text: '计时清零', color: '#ef5b6b' },
  stable_ready:      { text: '就绪',     color: '#37c26b' },
  ready_revoked:     { text: '撤回就绪', color: '#ef5b6b' },
  downstream_off:    { text: '逆序关断', color: '#e07080' },
  dependent_blocked: { text: '下游阻塞', color: '#a471e8' },
  glitch_begin:      { text: '扰动开始', color: '#ff8f5f' },
  glitch_end:        { text: '扰动结束', color: '#c9a06a' },
  fault_retry:       { text: '故障重试', color: '#ef5b6b' },
  fault_shutdown:    { text: '故障关断', color: '#ef5b6b' },
};

class TimelineChart {
  constructor(canvas, tooltipEl) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.tooltip = tooltipEl;
    this.hitAreas = [];
    canvas.addEventListener('mousemove', (e) => this.onMove(e));
    canvas.addEventListener('mouseleave', () => this.hideTooltip());
  }

  render(snapshot, history) {
    const dpr = window.devicePixelRatio || 1;
    const cssW = this.canvas.clientWidth;
    const cssH = 420;
    this.canvas.width = cssW * dpr;
    this.canvas.height = cssH * dpr;
    this.canvas.style.height = cssH + 'px';
    const ctx = this.ctx;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, cssW, cssH);
    this.hitAreas = [];

    const rails = snapshot.rails;
    if (!rails.length) return;

    const padL = 120, padR = 24, padT = 28, padB = 34;
    const plotW = cssW - padL - padR;
    const laneH = (cssH - padT - padB) / rails.length;
    const tMax = Math.max(snapshot.atMs, 200);
    const xOf = (t) => padL + (Math.min(t, tMax) / tMax) * plotW;

    // 时间网格
    ctx.font = '11px system-ui';
    ctx.textBaseline = 'middle';
    const gridStep = this.niceStep(tMax);
    for (let t = 0; t <= tMax; t += gridStep) {
      const x = xOf(t);
      ctx.strokeStyle = 'rgba(255,255,255,.06)';
      ctx.beginPath(); ctx.moveTo(x, padT - 8); ctx.lineTo(x, cssH - padB + 8); ctx.stroke();
      ctx.fillStyle = '#93a0b8';
      ctx.textAlign = 'center';
      ctx.fillText(t + 'ms', x, cssH - padB + 18);
    }

    rails.forEach((rail, idx) => {
      const top = padT + idx * laneH;
      const vMax = rail.goodHigh * 1.2;
      const yOf = (v) => top + laneH - 14 - (Math.max(0, Math.min(v, vMax)) / vMax) * (laneH - 28);

      // 状态色带（按前端记录的历史分段）
      const series = history.filter((h) => h.rails[rail.id]).map((h) => ({
        t: h.t, state: h.rails[rail.id].state, v: h.rails[rail.id].voltage,
      }));
      if (series.length) {
        for (let i = 0; i < series.length; i++) {
          const x0 = xOf(series[i].t);
          const x1 = i + 1 < series.length ? xOf(series[i + 1].t) : xOf(snapshot.atMs);
          ctx.fillStyle = (STATE_META[series[i].state] || STATE_META.off).color + '22';
          ctx.fillRect(x0, top + 6, Math.max(1, x1 - x0), laneH - 16);
        }
      }

      // 合格带
      ctx.fillStyle = 'rgba(55,194,107,.13)';
      ctx.fillRect(padL, yOf(rail.goodHigh), plotW, yOf(rail.goodLow) - yOf(rail.goodHigh));
      // 欠压线
      ctx.strokeStyle = 'rgba(239,91,107,.8)';
      ctx.setLineDash([5, 4]);
      ctx.beginPath(); ctx.moveTo(padL, yOf(rail.undervoltage)); ctx.lineTo(padL + plotW, yOf(rail.undervoltage)); ctx.stroke();
      ctx.setLineDash([]);

      // 电压曲线
      if (series.length > 1) {
        ctx.strokeStyle = '#dce6ff';
        ctx.lineWidth = 1.6;
        ctx.beginPath();
        series.forEach((p, i) => {
          const x = xOf(p.t), y = yOf(p.v);
          i ? ctx.lineTo(x, y) : ctx.moveTo(x, y);
        });
        ctx.stroke();
        ctx.lineWidth = 1;
      }

      // 泳道标签
      ctx.fillStyle = '#e6ebf5';
      ctx.textAlign = 'left';
      ctx.font = '12px system-ui';
      ctx.fillText(rail.name, 10, top + laneH / 2 - 7);
      ctx.fillStyle = (STATE_META[rail.state] || STATE_META.off).color;
      ctx.font = '11px system-ui';
      ctx.fillText(`${STATE_META[rail.state].text} · ${rail.voltage.toFixed(3)}V`, 10, top + laneH / 2 + 9);

      // 事件标记：电源轨事件画在本泳道；系统事件只画在第一条泳道，避免重复。
      snapshot.events.forEach((ev) => {
        if (ev.railId) {
          if (ev.railId !== rail.id) return;
        } else if (idx !== 0) {
          return;
        }
        if (ev.atMs > tMax) return;
        const x = xOf(ev.atMs);
        const meta = EVENT_META[ev.kind] || { color: '#93a0b8', text: ev.kind };
        const y = top + 12;
        ctx.fillStyle = meta.color;
        ctx.beginPath();
        ctx.moveTo(x, y - 5); ctx.lineTo(x + 5, y); ctx.lineTo(x, y + 5); ctx.lineTo(x - 5, y);
        ctx.closePath(); ctx.fill();
        this.hitAreas.push({ x, y, rail: rail.name, ev });
      });
    });

    // 当前时刻线
    const nx = xOf(snapshot.atMs);
    ctx.strokeStyle = 'rgba(255,255,255,.55)';
    ctx.setLineDash([3, 3]);
    ctx.beginPath(); ctx.moveTo(nx, padT - 8); ctx.lineTo(nx, cssH - padB + 8); ctx.stroke();
    ctx.setLineDash([]);

    // 图例
    ctx.textAlign = 'left';
    ctx.font = '11px system-ui';
    let lx = padL;
    Object.values(STATE_META).forEach((m) => {
      ctx.fillStyle = m.color;
      ctx.fillRect(lx, 8, 10, 10);
      ctx.fillStyle = '#93a0b8';
      ctx.fillText(m.text, lx + 14, 13);
      lx += ctx.measureText(m.text).width + 34;
    });
  }

  niceStep(tMax) {
    const target = tMax / 8;
    const pow = Math.pow(10, Math.floor(Math.log10(target)));
    const n = target / pow;
    const step = n < 2 ? 1 : n < 5 ? 2 : n < 10 ? 5 : 10;
    return step * pow;
  }

  onMove(e) {
    const rect = this.canvas.getBoundingClientRect();
    const mx = e.clientX - rect.left, my = e.clientY - rect.top;
    let best = null, bestD = 14;
    for (const h of this.hitAreas) {
      const d = Math.hypot(h.x - mx, h.y - my);
      if (d < bestD) { bestD = d; best = h; }
    }
    if (!best) { this.hideTooltip(); return; }
    const ev = best.ev;
    const meta = EVENT_META[ev.kind] || { text: ev.kind, color: '#93a0b8' };
    this.tooltip.innerHTML =
      `<div class="tt-title" style="color:${meta.color}">${best.rail} · ${meta.text} · ${ev.atMs}ms（第${ev.generation}轮）</div>` +
      `<div>${ev.message}</div><div class="tt-reason">原因：${ev.reason}</div>`;
    this.tooltip.classList.remove('hidden');
    this.tooltip.style.left = Math.min(mx + 14, rect.width - 320) + 'px';
    this.tooltip.style.top = (my + 12) + 'px';
  }

  hideTooltip() { this.tooltip.classList.add('hidden'); }
}
