// 程序转弯与侧风 · 教学模拟演练器（原生 JS + Canvas）
import {
  createRun, createPlaybackDriver, restoreRun, setWind,
  defaultConfig, defaultPlan, headingDeg, groundVelocity, formatWind,
  REASON_LABELS, scenarioConfigs,
} from './sim.js';

const $ = (sel) => document.querySelector(sel);
const fmt = (n, d = 2) => (Number.isFinite(n) ? n.toFixed(d) : '—');

const canvas = $('#map');
const ctx = canvas.getContext('2d');
const COLORS = ['#58a6ff', '#ff7b72', '#56d364', '#bc8cff', '#e3b341', '#39c5cf', '#f778ba'];

const ui = {
  airspeed: $('#airspeed'), turnRate: $('#turnrate'),
  windDir: $('#winddir'), windKt: $('#windkt'),
  stepSec: $('#stepsec'), speed: $('#speed'), spshow: $('#spshow'),
  newFlight: $('#resetbtn'), run: $('#runbtn'), pause: $('#pausebtn'),
  applyWind: $('#applywind'), branches: $('#branches'),
  timeline: $('#timeline'), reasons: $('#reasons'),
  readout: $('#readout'), status: $('#status'),
};

const S = {
  run: null,
  driver: null,
  branches: [],
  nextId: 1,
  running: false,
  raf: 0,
  lastTime: 0,
  playSpeed: 1,
};

// ---------- 分支管理 ----------
function currentBranch() {
  return S.branches.find((b) => b.active) || null;
}

function branchById(id) {
  return S.branches.find((b) => b.id === id) || null;
}

function addBranch(run, baseLabel, parentId = null) {
  const id = S.nextId++;
  const branch = {
    id, run, parentId,
    label: baseLabel.replace('#', String(id)),
    color: COLORS[(id - 1) % COLORS.length],
    active: true,
    visible: true,
  };
  for (const b of S.branches) b.active = false;
  S.branches.push(branch);
  S.run = run;
  S.driver = createPlaybackDriver(run, S.playSpeed);
  renderAll();
  return branch;
}

function activateBranch(id) {
  const branch = branchById(id);
  if (!branch) return;
  stopPlayback();
  for (const b of S.branches) b.active = b.id === id;
  S.run = branch.run;
  S.driver = createPlaybackDriver(branch.run, S.playSpeed);
  renderAll();
}

// ---------- 播放控制 ----------
function startPlayback() {
  if (!S.run || S.run.finished) {
    if (S.run?.finished) setStatus('当前分支已飞完。可新建试飞，或从某段起点重新试飞。');
    return;
  }
  S.running = true;
  S.lastTime = performance.now();
  // 新试飞用当前 UI 倍率；中途切分支后仍沿用同一倍率
  S.driver.setSpeed(S.playSpeed);
  ui.run.disabled = true;
  ui.pause.disabled = false;
  const loop = (now) => {
    if (!S.running) return;
    const realDt = Math.min(0.25, (now - S.lastTime) / 1000);
    S.lastTime = now;
    S.driver.frame(realDt);
    // 播放中只重绘画布与读数，避免每帧重建面板按钮
    renderCanvas();
    renderReadout();
    if (S.run.finished) {
      stopPlayback();
      renderAll();
      setStatus(`本次试飞结束：${describeRunEnd(S.run)}。可点“回到本段起点重新试飞”。`);
      return;
    }
    S.raf = requestAnimationFrame(loop);
  };
  S.raf = requestAnimationFrame(loop);
}

function describeRunEnd(run) {
  if (run.endReason === 'complete') return '全部计划完成';
  const last = run.segments[run.segments.length - 1];
  return last?.reasonText || run.endReason;
}

function stopPlayback() {
  S.running = false;
  if (S.raf) cancelAnimationFrame(S.raf);
  S.raf = 0;
  ui.run.disabled = false;
  ui.pause.disabled = true;
}

// ---------- 操作 ----------
function readParams() {
  return {
    airspeedKt: Number(ui.airspeed.value) || 100,
    turnRateDegPerSec: Number(ui.turnRate.value) || 3,
    wind: { fromDeg: Number(ui.windDir.value) || 0, kt: Number(ui.windKt.value) || 0 },
    stepSec: Math.max(0.001, Number(ui.stepSec.value) || 1),
  };
}

function newFlight(overrides = {}) {
  stopPlayback();
  const params = { ...readParams(), ...overrides };
  let run;
  try {
    run = createRun({ ...defaultConfig(), ...params, plan: params.plan || defaultPlan() });
  } catch (error) {
    setStatus(`参数错误：${error.message}`);
    return;
  }
  addBranch(run, `试飞 #`, null);
  setStatus('已新建试飞。按“开始”推进。');
}

function applyWindNow() {
  if (!S.run || S.run.finished) { setStatus('当前试飞已结束，请新建试飞。'); return; }
  if (S.running) { setStatus('请先暂停，再改风。'); return; }
  const wind = { fromDeg: Number(ui.windDir.value) || 0, kt: Number(ui.windKt.value) || 0 };
  const marker = setWind(S.run, wind, { branchId: currentBranch()?.id });
  if (marker) {
    setStatus(`风已改为 ${formatWind(wind)}。分界已标出；此前的航迹保持原样。`);
  } else {
    setStatus('新风与当前风相同，未产生分界。');
  }
  renderAll();
}

function retryFromSegment(index) {
  retryBranchFrom(currentBranch(), index);
}

function retryBranchFrom(branch, index) {
  if (!branch) return;
  stopPlayback();
  const cp = branch.run.checkpoints[index];
  if (!cp) { setStatus(`第 ${index + 1} 段没有段起点快照。`); return; }
  const checkpoints = branch.run.checkpoints.slice(0, index + 1);
  const forked = restoreRun(cp, checkpoints);
  // 从当前界面参数取风，允许“改风后回到段起点”形成可对照的新分支
  const wind = { fromDeg: Number(ui.windDir.value) || 0, kt: Number(ui.windKt.value) || 0 };
  const prevWind = { ...forked.config.wind };
  if (wind.fromDeg !== prevWind.fromDeg || wind.kt !== prevWind.kt) {
    forked.config.wind = wind;
    forked.markers.push({
      t: forked.t, x: forked.x, y: forked.y,
      from: prevWind, to: { ...wind },
      label: `分支起点改风：${formatWind(prevWind)} → ${formatWind(wind)}`,
      branchId: null,
      pathIndex: forked.path.length - 1,
    });
  }
  const newBranch = addBranch(forked, `试飞 #`, branch.id);
  setStatus(`已从 ${branch.label} 的第 ${index + 1} 段起点重新试飞${newBranch ? `（${formatWind(wind)}）` : ''}；旧分支保留，可勾选“参照”对照。`);
}

function loadScenario(key) {
  const sc = scenarioConfigs()[key];
  if (!sc) return;
  ui.airspeed.value = sc.config.airspeedKt;
  ui.turnRate.value = sc.config.turnRateDegPerSec;
  ui.windDir.value = sc.config.wind.fromDeg;
  ui.windKt.value = sc.config.wind.kt;
  ui.stepSec.value = sc.config.stepSec;
  newFlight({ ...sc.config });
  setStatus(`已载入样例：${sc.name}`);
}

// ---------- 渲染：画布 ----------
function fitCanvas() {
  const dpr = window.devicePixelRatio || 1;
  const w = canvas.clientWidth;
  const h = canvas.clientHeight;
  if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
    canvas.width = Math.round(w * dpr);
    canvas.height = Math.round(h * dpr);
  }
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  return { w, h };
}

function makeProjector(w, h) {
  // 依据所有可见分支 + 参考线计算包围盒，留边距
  let minX = Infinity, maxX = -Infinity, minY = Infinity, maxY = -Infinity;
  const include = (x, y) => {
    if (!Number.isFinite(x) || !Number.isFinite(y)) return;
    minX = Math.min(minX, x); maxX = Math.max(maxX, x);
    minY = Math.min(minY, y); maxY = Math.max(maxY, y);
  };
  for (const b of S.branches) {
    if (!b.visible) continue;
    for (const p of b.run.path) include(p.x, p.y);
    for (const seg of b.run.segments) {
      if (seg.line) {
        const n = { x: Math.sin(seg.line.headingRad), y: Math.cos(seg.line.headingRad) };
        include(seg.line.origin.x - n.x * 3.5, seg.line.origin.y - n.y * 3.5);
        include(seg.line.origin.x + n.x * 3.5, seg.line.origin.y + n.y * 3.5);
      }
    }
  }
  include(0, 0);
  if (!Number.isFinite(minX)) { minX = -1; maxX = 1; minY = -1; maxY = 1; }
  const pad = 0.6;
  minX -= pad; maxX += pad; minY -= pad; maxY += pad;
  const scale = Math.min(w / (maxX - minX), h / (maxY - minY));
  const cx = (minX + maxX) / 2;
  const cy = (minY + maxY) / 2;
  return {
    scale,
    to: (x, y) => ({ px: w / 2 + (x - cx) * scale, py: h / 2 - (y - cy) * scale }),
  };
}

function drawGrid(view, w, h) {
  ctx.clearRect(0, 0, w, h);
  const nmStep = chooseGridStep(view.scale);
  const origin = view.to(0, 0);
  const pxStep = nmStep * view.scale;
  // 以 (0,0) 为锚点铺网格
  ctx.lineWidth = 1;
  ctx.strokeStyle = '#161f2c';
  const startX = origin.px % pxStep;
  for (let x = startX; x <= w; x += pxStep) {
    const px = Math.round(x) + 0.5;
    ctx.beginPath(); ctx.moveTo(px, 0); ctx.lineTo(px, h); ctx.stroke();
  }
  const startY = origin.py % pxStep;
  for (let y = startY; y <= h; y += pxStep) {
    const py = Math.round(y) + 0.5;
    ctx.beginPath(); ctx.moveTo(0, py); ctx.lineTo(w, py); ctx.stroke();
  }
  // 起点十字与方位
  ctx.strokeStyle = '#33445c';
  ctx.lineWidth = 1.5;
  ctx.beginPath(); ctx.moveTo(origin.px - 9, origin.py); ctx.lineTo(origin.px + 9, origin.py);
  ctx.moveTo(origin.px, origin.py - 9); ctx.lineTo(origin.px, origin.py + 9); ctx.stroke();
  ctx.fillStyle = '#5d6f87';
  ctx.font = '11px ui-monospace, Menlo, monospace';
  ctx.fillText('起点', origin.px + 12, origin.py + 4);
  ctx.fillText('N ↑', w - 40, 18);
  ctx.fillText('E →', w - 40, 32);
  // 比例尺
  const kmPerNm = 1.852;
  ctx.fillText(`1 nm ≈ ${kmPerNm.toFixed(2)} km · 网格 ${nmStep} nm`, 14, h - 12);
}

function chooseGridStep(scale) {
  const candidates = [0.1, 0.2, 0.5, 1, 2, 5, 10];
  for (const c of candidates) if (c * scale >= 48) return c;
  return 20;
}

function drawBranch(branch, view, { dimmed = false } = {}) {
  const run = branch.run;
  const alpha = dimmed ? 0.26 : 1;
  const color = branch.color;
  const { to } = view;

  // 参考线
  const cap = run.segments.find((s) => s.type === 'capture' && s.line);
  if (cap) {
    const n = { x: Math.sin(cap.line.headingRad), y: Math.cos(cap.line.headingRad) };
    const a = to(cap.line.origin.x - n.x * 2.6, cap.line.origin.y - n.y * 2.6);
    const b = to(cap.line.origin.x + n.x * 2.6, cap.line.origin.y + n.y * 2.6);
    ctx.save();
    ctx.globalAlpha = alpha * 0.55;
    ctx.strokeStyle = color;
    ctx.setLineDash([7, 6]);
    ctx.lineWidth = 1.4;
    ctx.beginPath(); ctx.moveTo(a.px, a.py); ctx.lineTo(b.px, b.py); ctx.stroke();
    ctx.restore();
  }

  // 地面航迹
  ctx.save();
  ctx.globalAlpha = alpha;
  ctx.strokeStyle = color;
  ctx.lineWidth = 2.2;
  ctx.lineJoin = 'round';
  ctx.beginPath();
  run.path.forEach((p, i) => {
    const q = to(p.x, p.y);
    if (i === 0) ctx.moveTo(q.px, q.py); else ctx.lineTo(q.px, q.py);
  });
  ctx.stroke();
  ctx.restore();

  // 每步机头方向短刻度（展示机头与地面航迹的夹角），密度受限于屏幕像素
  ctx.save();
  ctx.globalAlpha = alpha * 0.5;
  ctx.strokeStyle = color;
  ctx.lineWidth = 1;
  const minPixelGap = 26;
  let lastDrawn = { x: -Infinity, y: -Infinity };
  for (const p of run.path) {
    const q = to(p.x, p.y);
    if (Math.hypot(q.px - lastDrawn.x, q.py - lastDrawn.y) < minPixelGap) continue;
    lastDrawn = q;
    ctx.beginPath();
    ctx.moveTo(q.px, q.py);
    ctx.lineTo(q.px + Math.sin(p.heading) * 9, q.py - Math.cos(p.heading) * 9);
    ctx.stroke();
  }
  ctx.restore();

  // 段起点 + 结束原因
  ctx.save();
  ctx.globalAlpha = alpha;
  for (const seg of run.segments) {
    if (!seg.startPose) continue;
    const q = to(seg.startPose.x, seg.startPose.y);
    ctx.fillStyle = '#0b1017';
    ctx.strokeStyle = color;
    ctx.lineWidth = 1.6;
    ctx.beginPath(); ctx.arc(q.px, q.py, 4.2, 0, Math.PI * 2); ctx.fill(); ctx.stroke();
    ctx.fillStyle = color;
    ctx.font = '10.5px ui-monospace, Menlo, monospace';
    ctx.fillText(`${seg.index + 1}`, q.px + 7, q.py - 6);
    if (seg.crossing) {
      const c = to(seg.crossing.x, seg.crossing.y);
      ctx.strokeStyle = color;
      ctx.lineWidth = 1.8;
      ctx.beginPath(); ctx.arc(c.px, c.py, 8, 0, Math.PI * 2); ctx.stroke();
    }
  }
  // 改风分界
  for (const m of run.markers) {
    const q = to(m.x, m.y);
    ctx.strokeStyle = '#ffd166';
    ctx.lineWidth = 1.6;
    ctx.setLineDash([3, 3]);
    ctx.beginPath(); ctx.arc(q.px, q.py, 11, 0, Math.PI * 2); ctx.stroke();
    ctx.setLineDash([]);
    ctx.fillStyle = '#ffd166';
    ctx.font = '10.5px ui-monospace, Menlo, monospace';
    ctx.fillText('改风分界', q.px + 14, q.py - 9);
  }
  ctx.restore();

  if (!dimmed) drawHeadingMarker(branch, view);
}

function drawHeadingMarker(branch, view) {
  const run = branch.run;
  const tip = run.path[run.path.length - 1];
  if (!tip) return;
  const q = view.to(tip.x, tip.y);
  const hd = run.heading;
  const len = 30;
  const ex = q.px + Math.sin(hd) * len;
  const ey = q.py - Math.cos(hd) * len;
  ctx.strokeStyle = branch.color;
  ctx.lineWidth = 2.4;
  ctx.beginPath(); ctx.moveTo(q.px, q.py); ctx.lineTo(ex, ey); ctx.stroke();
  ctx.fillStyle = branch.color;
  ctx.beginPath();
  ctx.moveTo(ex, ey);
  ctx.lineTo(ex - Math.sin(hd + 0.34) * 9, ey + Math.cos(hd + 0.34) * 9);
  ctx.lineTo(ex - Math.sin(hd - 0.34) * 9, ey + Math.cos(hd - 0.34) * 9);
  ctx.closePath(); ctx.fill();
  // 当前位置
  ctx.beginPath(); ctx.arc(q.px, q.py, 5.5, 0, Math.PI * 2); ctx.fill();
  // 标签：机头方向 vs 地速方向
  ctx.font = '11px ui-monospace, Menlo, monospace';
  ctx.fillStyle = branch.color;
  const gv = groundVelocity(headingDeg(hd), run.config.airspeedKt, run.config.wind);
  ctx.fillText(`机头 ${fmt(headingDeg(hd), 0)}° · 地速 ${fmt(gv.speedKt, 1)} kt`, q.px + 12, q.py + 22);
}

function drawOverlayHUD(branch, w, h) {
  const run = branch.run;
  const boxW = 258, boxH = 118, x = 14, y = 14;
  ctx.fillStyle = 'rgba(10,15,23,.86)';
  ctx.strokeStyle = '#263346';
  ctx.lineWidth = 1;
  ctx.beginPath(); ctx.roundRect(x, y, boxW, boxH, 8); ctx.fill(); ctx.stroke();
  ctx.font = '12px ui-monospace, Menlo, monospace';
  ctx.fillStyle = '#c9d8ec';
  ctx.fillText(`模拟时钟 ${fmt(run.t, 2)} s`, x + 12, y + 20);
  ctx.fillText(`空速 ${run.config.airspeedKt} kt · 步长 ${run.config.stepSec} s`, x + 12, y + 38);
  const gv = groundVelocity(headingDeg(run.heading), run.config.airspeedKt, run.config.wind);
  ctx.fillText(`风 ${formatWind(run.config.wind)}`, x + 12, y + 56);
  ctx.fillText(`地速 ${fmt(gv.speedKt, 1)} kt · 航迹 ${fmt(run.x, 2)} / ${fmt(run.y, 2)} nm`, x + 12, y + 74);
  ctx.fillStyle = branch.color;
  ctx.fillText(branch.label, x + 12, y + 94);
  ctx.fillStyle = run.finished ? '#56d364' : '#ffd166';
  ctx.fillText(run.finished ? '已结束' : '推进中', x + 12, y + 110);
}

function renderCanvas() {
  const { w, h } = fitCanvas();
  if (!S.run) return;
  const view = makeProjector(w, h);
  drawGrid(view, w, h);
  for (const b of S.branches) if (!b.active && b.visible) drawBranch(b, view, { dimmed: true });
  const active = currentBranch();
  if (active) { drawBranch(active, view); drawOverlayHUD(active, w, h); }
}

// ---------- 渲染：面板 ----------
function renderBranchList() {
  ui.branches.innerHTML = '';
  for (const b of S.branches) {
    const row = document.createElement('div');
    row.className = 'branch-row' + (b.active ? ' active' : '');
    const label = document.createElement('span');
    label.className = 'branch-label';
    label.innerHTML = `<span class="dot" style="background:${b.color}"></span>${b.label}`;
    const btn = document.createElement('button');
    btn.className = 'small';
    btn.textContent = b.active ? '查看中' : '查看';
    btn.disabled = b.active;
    btn.addEventListener('click', () => activateBranch(b.id));
    const vis = document.createElement('label');
    const cb = document.createElement('input');
    cb.type = 'checkbox';
    cb.checked = b.visible;
    cb.addEventListener('change', () => { b.visible = cb.checked; renderCanvas(); });
    vis.append(cb, document.createTextNode(' 参照'));
    const t = document.createElement('span');
    t.className = 'muted';
    t.style.fontSize = '11px';
    t.style.marginLeft = 'auto';
    t.textContent = `${fmt(b.run.t, 1)} s`;
    // 每条分支的独立“回到段起点”入口，确保旧分支也能从自己保留的快照重飞
    const fork = document.createElement('select');
    fork.className = 'small';
    fork.title = '回到本分支某段起点试飞';
    fork.innerHTML = '<option value="">分支重飞…</option>'
      + b.run.checkpoints.map((_, i) => `<option value="${i}">段 ${i + 1} 起点</option>`).join('');
    fork.addEventListener('change', () => {
      const v = fork.value;
      fork.value = '';
      if (v !== '') retryBranchFrom(b, Number(v));
    });
    row.append(label, btn, vis, fork, t);
    ui.branches.appendChild(row);
  }
}

function renderTimeline() {
  const b = currentBranch();
  ui.timeline.innerHTML = '';
  if (!b) return;
  for (const seg of b.run.segments) {
    const row = document.createElement('div');
    row.className = 'tl-row';
    const status = seg.endT != null
      ? `${fmt(seg.startT, 1)} → ${fmt(seg.endT, 1)} s`
      : (seg.status === 'active' ? '进行中' : '未开始');
    row.innerHTML = `<div class="tl-name"><span class="dot" style="background:${b.color}"></span>${seg.index + 1}. ${seg.name}</div>
      <div class="tl-time">${status}</div>
      <div class="tl-reason">${seg.endReason ? seg.reasonText : '—'}</div>`;
    // 只有已经出现过段起点（已开始过）的段才允许回退，避免点空快照
    if (seg.startPose && seg.status === 'ended') {
      const btn = document.createElement('button');
      btn.className = 'small';
      btn.textContent = '回到本段起点重新试飞';
      btn.addEventListener('click', () => retryFromSegment(seg.index));
      row.appendChild(btn);
    }
    ui.timeline.appendChild(row);
  }
}

function renderReasons() {
  const b = currentBranch();
  ui.reasons.innerHTML = '';
  if (!b) return;
  const head = document.createElement('div');
  head.className = 'reasons-head';
  head.textContent = `${b.label} · 步长 ${b.run.config.stepSec} s · 播放倍率 ${S.playSpeed}×`;
  ui.reasons.appendChild(head);
  for (const seg of b.run.segments) {
    const row = document.createElement('div');
    row.className = 'reason-row';
    const tag = seg.endReason ? `<span class="tag ${seg.endReason}">${REASON_LABELS[seg.endReason]}</span>` : '<span class="tag active">进行中</span>';
    row.innerHTML = `${tag}${seg.index + 1}. ${seg.name}<span class="muted">${seg.endReason ? seg.reasonText : '尚未结束'}</span>`;
    ui.reasons.appendChild(row);
  }
}

function renderReadout() {
  if (!S.run) return;
  const b = currentBranch();
  ui.readout.textContent = JSON.stringify({
    branch: b?.label,
    clock: Number(S.run.t.toFixed(3)),
    headingDeg: Number(headingDeg(S.run.heading).toFixed(2)),
    groundPosNm: [Number(S.run.x.toFixed(4)), Number(S.run.y.toFixed(4))],
    finished: S.run.finished,
    markers: S.run.markers.map((m) => ({ t: Number(m.t.toFixed(3)), x: Number(m.x.toFixed(3)), y: Number(m.y.toFixed(3)), to: m.to })),
    segments: S.run.segments.map((s) => ({
      name: s.name, reason: s.endReason, endT: s.endT == null ? null : Number(s.endT.toFixed(3)),
      crossing: s.crossing ? { t: Number(s.crossing.t.toFixed(3)), rel: s.crossing.rel } : null,
    })),
  }, null, 1);
}

function renderAll() {
  renderCanvas();
  renderBranchList();
  renderTimeline();
  renderReasons();
  renderReadout();
}

function setStatus(text) {
  ui.status.textContent = text;
}

// ---------- 事件绑定 ----------
ui.run.addEventListener('click', startPlayback);
ui.pause.addEventListener('click', () => {
  stopPlayback();
  setStatus('已暂停。可改风或回到某段起点；修改风只影响后续积分。');
});
ui.newFlight.addEventListener('click', () => newFlight());
ui.applyWind.addEventListener('click', applyWindNow);

ui.speed.addEventListener('input', () => {
  S.playSpeed = Number(ui.speed.value) || 1;
  ui.spshow.textContent = `${S.playSpeed}×`;
  S.driver?.setSpeed(S.playSpeed);
  setStatus(`播放倍率 ${S.playSpeed}×：只改变观看速度，不改变最终轨迹。`);
});

for (const [id, key] of [['#example-nw', 'noWind'], ['#example-xw', 'crosswind'], ['#example-coarse', 'coarse']]) {
  $(id).addEventListener('click', () => loadScenario(key));
}

// 暂停时改步长：从当前时刻按新步长继续同一模拟时钟（历史点保留）
ui.stepSec.addEventListener('change', () => {
  if (!S.run) return;
  if (S.running) { setStatus('请先暂停再改步长。'); return; }
  const next = Math.max(0.001, Number(ui.stepSec.value) || 1);
  if (next === S.run.config.stepSec) return;
  S.run.config.stepSec = next;
  S.driver = createPlaybackDriver(S.run, S.playSpeed);
  renderAll();
  setStatus(`步长已改为 ${next} s：仅影响后续积分，此前航迹保留。`);
});

window.addEventListener('resize', () => { if (S.run) renderAll(); });

// 启动：无风样例
loadScenario('noWind');
S.playSpeed = 1;
ui.spshow.textContent = '1×';
setStatus('就绪。拖动“播放倍率”只影响观看速度；“暂停后应用新风”会留下分界。');
