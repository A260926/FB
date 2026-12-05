// 教员台：频道占用、席位卡片、呼叫记录与画布时间线。
import { api, connectStream, Tone, channelBadge, esc } from '/static/app.js';

const canvas = document.getElementById('timeline');
const ctx = canvas.getContext('2d');
let latest = null;
let lastEventCount = 0;

// ---- 控制 ----
document.querySelectorAll('.speed-pill').forEach((btn) => {
  btn.addEventListener('click', async () => {
    await api('/api/clock/speed', { speed: Number(btn.dataset.speed) });
  });
});
document.getElementById('reset').addEventListener('click', async () => {
  await api('/api/reset', {});
  lastEventCount = 0;
});

function drawTimeline(state) {
  const dpr = window.devicePixelRatio || 1;
  const cssW = canvas.clientWidth || 1000;
  const cssH = 260;
  if (canvas.width !== cssW * dpr) { canvas.width = cssW * dpr; canvas.height = cssH * dpr; }
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, cssW, cssH);

  const seats = state.stations;
  const labelW = 76;
  const rowH = (cssH - 30) / Math.max(seats.length, 1);
  const now = Math.max(state.now, 1);

  // 视窗：始终覆盖最早通话到当前时刻，最小 1000ms。
  let earliest = now;
  for (const c of state.calls) earliest = Math.min(earliest, c.start);
  const span = Math.max(1000, now - earliest + 100);
  const x = (t) => labelW + ((t - (now - span)) / span) * (cssW - labelW - 12);

  // 网格与时间刻度。
  const step = span > 4000 ? 1000 : span > 1500 ? 500 : 200;
  ctx.strokeStyle = '#2c3a58'; ctx.fillStyle = '#93a1bd'; ctx.font = '11px system-ui';
  ctx.lineWidth = 1;
  for (let t = Math.ceil((now - span) / step) * step; t <= now; t += step) {
    const gx = x(t);
    ctx.beginPath(); ctx.moveTo(gx, 20); ctx.lineTo(gx, cssH - 14); ctx.stroke();
    ctx.fillText(t + 'ms', gx + 3, 14);
  }

  seats.forEach((s, i) => {
    const y = 24 + i * rowH;
    ctx.fillStyle = '#e7edf7'; ctx.font = '12px system-ui';
    ctx.fillText(`${s.id}·${s.name}`, 6, y + rowH / 2 + 4);
    ctx.strokeStyle = '#26324d';
    ctx.beginPath(); ctx.moveTo(labelW, y); ctx.lineTo(cssW - 8, y + rowH - 6); ctx.stroke();

    for (const c of state.calls.filter((c) => c.station === s.id)) {
      const end = c.end || now;
      const color = c.kind === 'emergency' ? '#ef4444' : '#3b82f6';
      // 尾音窗口（半透明）。
      if (c.tailEnd > end) {
        ctx.fillStyle = c.kind === 'emergency' ? 'rgba(239,68,68,.25)' : 'rgba(59,130,246,.25)';
        ctx.fillRect(x(end), y + 4, Math.max(2, x(c.tailEnd) - x(end)), rowH - 14);
      }
      // 发射区间（实色）。
      ctx.fillStyle = color;
      const bx = x(c.start), bw = Math.max(3, x(end) - x(c.start));
      ctx.fillRect(bx, y + 4, bw, rowH - 14);
      if (c.endReason === 'abort') {
        ctx.fillStyle = '#fff';
        ctx.beginPath();
        ctx.moveTo(x(end), y + 4); ctx.lineTo(x(end) - 8, y + rowH / 2 - 3);
        ctx.lineTo(x(end), y + rowH - 10); ctx.closePath(); ctx.fill();
      }
      if (bw > 46) {
        ctx.fillStyle = '#fff'; ctx.font = '11px system-ui';
        ctx.fillText(c.kind === 'emergency' ? '紧急' : '普通', bx + 6, y + rowH / 2 + 1);
      }
    }
  });

  // 当前时刻竖线。
  ctx.strokeStyle = '#f59e0b';
  ctx.beginPath(); ctx.moveTo(x(now), 20); ctx.lineTo(x(now), cssH - 14); ctx.stroke();
}

function renderSeats(state) {
  document.getElementById('seats').innerHTML = state.stations.map((s) => {
    const cls = ['seat-card'];
    if (!s.connected) cls.push('offline');
    else if (state.channel.holder === s.id) cls.push(state.channel.kind === 'emergency' ? 'emg' : 'tx');
    const last = s.last ? s.last.kind : '';
    return `<div class="${cls.join(' ')}">
      <div style="font-weight:700">席位 ${s.id} · ${esc(s.name)}</div>
      <div class="muted" style="margin:.3rem 0">
        ${s.connected ? '在线' : '断线'} · 会话 ${s.session}
        ${s.transmitting ? ' · <b style="color:#93c5fd">发射中</b>' : ''}
        ${s.aborted ? ' · <b style="color:#ff8a8a">已中止需重按</b>' : ''}
      </div>
      <div class="badge off">最近反馈：${esc(last)}</div>
    </div>`;
  }).join('');
}

function renderLog(state) {
  const log = document.getElementById('log');
  log.innerHTML = state.events.slice().reverse().map((ev) => `
    <div>
      <span class="t">${ev.at}ms</span>
      <span class="who">${ev.station ? '席' + ev.station : '系统'}</span>
      <span class="ev-${esc(ev.type)}">${esc(ev.detail)}</span>
    </div>`).join('');
}

function render(state) {
  latest = state;
  document.getElementById('clock').textContent = `${state.now} ms · ${state.speed}×`;
  document.getElementById('channel').innerHTML = channelBadge(state.channel);
  document.querySelectorAll('.speed-pill').forEach((btn) => {
    btn.classList.toggle('active', Number(btn.dataset.speed) === state.speed);
  });
  drawTimeline(state);
  renderSeats(state);
  renderLog(state);

  // 新事件提示音：本页只做监听，不发射。
  if (state.events.length > lastEventCount && lastEventCount !== 0) {
    const ev = state.events[state.events.length - 1];
    if (ev.type === 'grant') {
      ev.detail.includes('紧急') ? Tone.emergency() : Tone.granted();
    } else if (ev.type === 'aborted') Tone.abort();
    else if (ev.type === 'tail-end') Tone.tailEnd();
  }
  lastEventCount = state.events.length;
}

window.addEventListener('resize', () => { if (latest) drawTimeline(latest); });
connectStream(render);
