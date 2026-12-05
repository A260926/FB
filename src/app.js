// 界面装配：联动图（可行域 + 零等值线）、滑杆、物种卡、反应商、守恒量、
// 逐步求解解释、事件时间线、保存/载入。所有化学与求解逻辑都在 chemistry/solver/project 模块中。

import {
  SPECIES,
  amountsFromExtents,
  reactionQuotients,
  invariants,
  feasibility,
  feasiblePolygon,
  constraintLines,
  sliderLimits,
  clampToFeasible,
  nullclineR1,
  nullclineR2,
} from './chemistry.js';
import { solveEquilibrium } from './solver.js';
import {
  createProject,
  currentState,
  activeEvents,
  applySolve,
  applyDilute,
  applyFeed,
  undoLastPerturbation,
  serializeProject,
  parseProject,
  replayProject,
  validateSetup,
} from './project.js';
import { buildExamples } from './examples-data.js';

const $ = (id) => document.getElementById(id);
const STORAGE_KEY = 'equilibrium-extent-lab.project';

const ROLE = {
  A: '共享反应物 · 被 R1、R2 同时消耗',
  B: '反应物 · 仅 R1',
  C: '中间物 · R1 的产物、R2 的反应物',
  D: '产物 · 仅 R2',
};
const COLORS = { A: '#d1495b', B: '#0077b6', C: '#2a9d8f', D: '#e9a13b' };

// 视图状态：project 是唯一事实来源；view 只是瞬态（滑杆位置、对照快照、最近求解报告）。
const app = {
  project: null,
  view: { xi: [0, 0], comparison: null, lastReport: null },
};

// ---------- 数字格式化 ----------
function fmt(x, sig = 4) {
  if (!Number.isFinite(x)) return String(x);
  if (x === 0) return '0';
  const a = Math.abs(x);
  if (a >= 1e-3 && a < 1e5) {
    const s = x.toPrecision(sig);
    return s.includes('.') ? s.replace(/\.?0+$/, '').replace(/\.$/, '') : s;
  }
  return x.toExponential(2);
}
const fmtN = (n) => SPECIES.map((s) => `${s}=${fmt(n[s])}`).join('  ');

// ---------- 消息 ----------
function showMessage(text, kind = 'info') {
  const div = document.createElement('div');
  div.className = 'message' + (kind === 'info' ? '' : ' ' + kind);
  div.textContent = text;
  const area = $('msgArea');
  area.appendChild(div);
  const timer = setTimeout(() => div.remove(), kind === 'error' ? 12000 : 7000);
  if (typeof timer === 'object' && typeof timer.unref === 'function') timer.unref(); // Node 测试环境不阻塞退出
}

// ---------- 项目操作 ----------
function setProject(project, note) {
  app.project = project;
  const cur = currentState(project);
  app.view.xi = [...cur.xi];
  app.view.comparison = null;
  app.view.lastReport = null;
  persist();
  render();
  if (note) showMessage(note);
}

function persist() {
  try { localStorage.setItem(STORAGE_KEY, serializeProject(app.project)); } catch { /* 隐私模式下忽略 */ }
}

function setupFromInputs() {
  return {
    n0: { A: +$('inA').value, B: +$('inB').value, C: +$('inC').value, D: +$('inD').value },
    V: +$('inV').value,
    K1: +$('inK1').value,
    K2: +$('inK2').value,
  };
}

function fillSetupInputs(setup) {
  $('inA').value = setup.n0.A; $('inB').value = setup.n0.B;
  $('inC').value = setup.n0.C; $('inD').value = setup.n0.D;
  $('inV').value = setup.V; $('inK1').value = setup.K1; $('inK2').value = setup.K2;
}

// ---------- 渲染入口 ----------
function render() {
  const cur = currentState(app.project);
  const n = amountsFromExtents(cur.anchor, app.view.xi);
  renderStateLine(cur);
  renderSliders(cur);
  renderMap(cur);
  renderCards(cur, n);
  renderQPanel(cur, n);
  renderConservation(n);
  renderBars(cur, n);
  renderSolverPanel();
  renderTimeline();
  $('projectTitle').textContent = app.project.title ? `当前项目：${app.project.title}` : '';
}

function renderStateLine(cur) {
  $('stateLine').textContent =
    `当前：V = ${fmt(cur.V)} L，K1 = ${fmt(cur.K1)}，K2 = ${fmt(cur.K2)}，` +
    `锚点 n₀ = (${fmtN(cur.anchor)}) mol —— ξ 相对锚点计量`;
}

// ---------- 滑杆：两个程度共用同一份 A，动态限制使任何物种都不会为负 ----------
function renderSliders(cur) {
  const lim = sliderLimits(cur.anchor);
  const [x1, x2] = app.view.xi;
  const [lo1, hi1] = lim.xi1GivenXi2(x2);
  const [lo2, hi2] = lim.xi2GivenXi1(x1);
  setRange($('xi1Range'), lo1, hi1, x1);
  setRange($('xi2Range'), lo2, hi2, x2);
  $('xi1Num').value = roundForInput(x1);
  $('xi2Num').value = roundForInput(x2);
  $('xi1Num').min = lo1; $('xi1Num').max = hi1;
  $('xi2Num').min = lo2; $('xi2Num').max = hi2;
  const a0 = cur.anchor.A;
  $('sliderHint').textContent =
    `ξ₁、ξ₂ 共用同一份 A：已消耗 ξ₁+ξ₂ = ${fmt(x1 + x2)} mol / 锚点 A = ${fmt(a0)} mol；` +
    `当前 ξ₁ ∈ [${fmt(lo1)}, ${fmt(hi1)}]，ξ₂ ∈ [${fmt(lo2)}, ${fmt(hi2)}]（区间随另一个滑杆实时变化，负物种区域被禁用）。`;
}

function setRange(input, lo, hi, value) {
  const span = hi - lo;
  input.min = lo - (span === 0 ? 1e-9 : 0);
  input.max = hi + (span === 0 ? 1e-9 : 0);
  input.step = span > 0 ? span / 400 : 1e-12;
  input.value = value;
}

const roundForInput = (x) => Math.round(x * 1e9) / 1e9;

function onSlider(which, raw) {
  if (raw === '' || raw === null) return; // 输入框被清空时不跳变
  const cur = currentState(app.project);
  const lim = sliderLimits(cur.anchor);
  const v = Number(raw);
  if (!Number.isFinite(v)) return;
  const xi = [...app.view.xi];
  xi[which] = v;
  // 夹取：先固定另一个程度，把本程度夹进合法区间；越界即禁用方向
  if (which === 0) {
    const [lo, hi] = lim.xi1GivenXi2(xi[1]);
    xi[0] = Math.min(Math.max(xi[0], lo), hi);
  } else {
    const [lo, hi] = lim.xi2GivenXi1(xi[0]);
    xi[1] = Math.min(Math.max(xi[1], lo), hi);
  }
  const n = amountsFromExtents(cur.anchor, xi);
  if (!feasibility(n, 1e-12).feasible) {
    showMessage('该位置会使某物种为负，已拒绝（可行域之外被禁用）。', 'warn');
    return;
  }
  app.view.xi = xi;
  render();
}

// ---------- 可行域联动图 ----------
const MAP_W = 420, MAP_H = 400, MAP_PLOT = { l: 46, r: 8, t: 10, b: 30 };

// 画布坐标变换（渲染与点击反解共用，避免两处不一致）
function mapTransform(cur) {
  const poly = feasiblePolygon(cur.anchor);
  const pts = [...poly.vertices, app.view.xi];
  let xMin = Math.min(...pts.map((p) => p[0])), xMax = Math.max(...pts.map((p) => p[0]));
  let yMin = Math.min(...pts.map((p) => p[1])), yMax = Math.max(...pts.map((p) => p[1]));
  const padX = Math.max((xMax - xMin) * 0.18, 1e-6), padY = Math.max((yMax - yMin) * 0.18, 1e-6);
  xMin -= padX; xMax += padX; yMin -= padY; yMax += padY;
  const plot = MAP_PLOT, W = MAP_W, H = MAP_H;
  return {
    poly, plot, W, H, xMin, xMax, yMin, yMax,
    X: (x) => plot.l + ((x - xMin) / (xMax - xMin)) * (W - plot.l - plot.r),
    Y: (y) => H - plot.b - ((y - yMin) / (yMax - yMin)) * (H - plot.t - plot.b),
    invX: (px) => xMin + ((px - plot.l) / (W - plot.l - plot.r)) * (xMax - xMin),
    invY: (py) => yMin + ((H - plot.b - py) / (H - plot.t - plot.b)) * (yMax - yMin),
  };
}

function niceStep(raw) {
  const p = 10 ** Math.floor(Math.log10(raw));
  for (const m of [1, 2, 5, 10]) if (raw <= m * p) return m * p;
  return 10 * p;
}

function renderMap(cur) {
  const canvas = $('mapCanvas');
  const ctx = canvas.getContext('2d');
  const dpr = window.devicePixelRatio || 1;
  const { poly, plot, W, H, xMin, xMax, yMin, yMax, X, Y } = mapTransform(cur);
  if (canvas.width !== W * dpr) { canvas.width = W * dpr; canvas.height = H * dpr; }
  canvas.style.width = W + 'px'; canvas.style.height = H + 'px';
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, W, H);

  // 背景 = 不可行区域（任一物种为负），淡红表示禁用
  ctx.fillStyle = '#fdf1f1';
  ctx.fillRect(plot.l, plot.t, W - plot.l - plot.r, H - plot.t - plot.b);

  // 网格与刻度
  ctx.strokeStyle = '#e7ebf1'; ctx.fillStyle = '#8a93a3'; ctx.font = '10px system-ui';
  const sx = niceStep((xMax - xMin) / 5), sy = niceStep((yMax - yMin) / 5);
  for (let gx = Math.ceil(xMin / sx) * sx; gx <= xMax; gx += sx) {
    ctx.beginPath(); ctx.moveTo(X(gx), plot.t); ctx.lineTo(X(gx), H - plot.b); ctx.stroke();
    ctx.fillText(fmt(gx, 2), X(gx) - 8, H - plot.b + 14);
  }
  for (let gy = Math.ceil(yMin / sy) * sy; gy <= yMax; gy += sy) {
    ctx.beginPath(); ctx.moveTo(plot.l, Y(gy)); ctx.lineTo(W - plot.r, Y(gy)); ctx.stroke();
    ctx.fillText(fmt(gy, 2), 6, Y(gy) + 3);
  }
  ctx.fillText('ξ₁ →', W - 40, H - 8);
  ctx.fillText('ξ₂ →', 6, plot.t + 4);

  // 可行域多边形
  if (poly.vertices.length >= 2) {
    ctx.beginPath();
    poly.vertices.forEach((p, i) => (i ? ctx.lineTo(X(p[0]), Y(p[1])) : ctx.moveTo(X(p[0]), Y(p[1]))));
    ctx.closePath();
    ctx.fillStyle = '#eefaf3';
    ctx.fill();
    ctx.strokeStyle = '#2a9d8f'; ctx.lineWidth = 1.5; ctx.stroke();
  }

  // 约束线（物种 = 0 的边界）及标签
  ctx.font = '11px system-ui';
  for (const L of constraintLines(cur.anchor)) {
    ctx.strokeStyle = '#b9c2cf'; ctx.setLineDash([4, 4]); ctx.lineWidth = 1;
    ctx.beginPath();
    if (L.kind === 'x') { ctx.moveTo(X(L.value), plot.t); ctx.lineTo(X(L.value), H - plot.b); }
    else if (L.kind === 'y') { ctx.moveTo(plot.l, Y(L.value)); ctx.lineTo(W - plot.r, Y(L.value)); }
    else if (L.kind === 'diag-down') { ctx.moveTo(X(xMin), Y(L.value - xMin)); ctx.lineTo(X(xMax), Y(L.value - xMax)); }
    else { ctx.moveTo(X(xMin), Y(L.value + xMin)); ctx.lineTo(X(xMax), Y(L.value + xMax)); }
    ctx.stroke();
    ctx.setLineDash([]);
    // 标签放在该约束对应的多边形边中点
    const onLine = poly.vertices.filter((p) => {
      const n = amountsFromExtents(cur.anchor, p);
      return Math.abs(n[L.species]) <= 1e-9 * Math.max(1, cur.anchor[L.species]);
    });
    if (onLine.length >= 2) {
      const mx = (X(onLine[0][0]) + X(onLine[1][0])) / 2;
      const my = (Y(onLine[0][1]) + Y(onLine[1][1])) / 2;
      ctx.fillStyle = '#8a93a3';
      ctx.fillText(`${L.species}=0`, mx + 3, my - 3);
    }
  }

  // 零等值线：ln(Q1/K1)=0（蓝）与 ln(Q2/K2)=0（橙），交点即平衡
  drawNullclines(ctx, cur, xMin, xMax, X, Y, plot, W, H);

  // 平衡点标记（现场求解，仅作图示；不改变任何状态）
  const eq = solveEquilibrium(cur.anchor, cur.V, cur.K1, cur.K2);
  if (eq.status === 'converged' || eq.status === 'boundary') {
    ctx.fillStyle = '#7b2cbf';
    ctx.font = '13px system-ui';
    ctx.fillText('★', X(eq.xi[0]) - 6, Y(eq.xi[1]) + 5);
    ctx.fillText('平衡', X(eq.xi[0]) + 6, Y(eq.xi[1]) - 6);
  }

  // 当前点
  const [cx, cy] = app.view.xi;
  ctx.strokeStyle = '#1d2433'; ctx.lineWidth = 1;
  ctx.beginPath(); ctx.moveTo(X(cx), plot.t); ctx.lineTo(X(cx), H - plot.b); ctx.stroke();
  ctx.beginPath(); ctx.moveTo(plot.l, Y(cy)); ctx.lineTo(W - plot.r, Y(cy)); ctx.stroke();
  ctx.fillStyle = '#1d2433';
  ctx.beginPath(); ctx.arc(X(cx), Y(cy), 4.5, 0, 2 * Math.PI); ctx.fill();

  // 图例
  ctx.font = '11px system-ui';
  ctx.fillStyle = '#165dff'; ctx.fillText('— ln(Q1/K1)=0', plot.l + 6, plot.t + 14);
  ctx.fillStyle = '#e07a1f'; ctx.fillText('— ln(Q2/K2)=0', plot.l + 6, plot.t + 28);
  ctx.fillStyle = '#8a93a3'; ctx.fillText('淡红区域：有物种为负（禁用）', plot.l + 6, H - plot.b - 6);
}

function drawNullclines(ctx, cur, xMin, xMax, X, Y, plot, W, H) {
  const V = cur.V, K1 = cur.K1, K2 = cur.K2;
  const inView = (y) => Y(y) >= plot.t - 2 && Y(y) <= H - plot.b + 2;
  const N = 260;
  // R1：ln(Q1/K1)=0 的有理式曲线（渐近线处断笔）
  ctx.strokeStyle = '#165dff'; ctx.lineWidth = 1.6; ctx.beginPath();
  let pen = false;
  for (let i = 0; i <= N; i++) {
    const x = xMin + ((xMax - xMin) * i) / N;
    const y = nullclineR1(cur.anchor, V, K1, x);
    if (Number.isFinite(y) && inView(y)) {
      if (pen) ctx.lineTo(X(x), Y(y)); else ctx.moveTo(X(x), Y(y));
      pen = true;
    } else pen = false;
  }
  ctx.stroke();
  // R2：ln(Q2/K2)=0 的二次方程曲线，最多两支
  ctx.strokeStyle = '#e07a1f';
  for (const sign of [1, -1]) {
    ctx.beginPath(); pen = false;
    for (let i = 0; i <= N; i++) {
      const x = xMin + ((xMax - xMin) * i) / N;
      const roots = nullclineR2(cur.anchor, V, K2, x);
      if (roots.length === 0) { pen = false; continue; }
      const y = sign === 1 ? roots[0] : roots[1];
      if (Number.isFinite(y) && inView(y)) {
        if (pen) ctx.lineTo(X(x), Y(y)); else ctx.moveTo(X(x), Y(y));
        pen = true;
      } else pen = false;
    }
    ctx.stroke();
  }
}

// ---------- 物种卡 / 反应商 / 守恒量 ----------
function renderCards(cur, n) {
  const cmp = app.view.comparison;
  $('speciesCards').innerHTML = SPECIES.map((s) => {
    const delta = cmp ? n[s] - cmp.n[s] : null;
    const extra = s === 'A'
      ? `<div class="delta">R1 消耗 ξ₁=${fmt(app.view.xi[0])}，R2 消耗 ξ₂=${fmt(app.view.xi[1])}，合计 ${fmt(app.view.xi[0] + app.view.xi[1])} / 锚点 ${fmt(cur.anchor.A)} mol</div>`
      : '';
    return `<div class="card ${s}">
      <h3 style="color:${COLORS[s]}">${s}</h3>
      <div class="role">${ROLE[s]}</div>
      <div class="num">n = ${fmt(n[s])} mol　c = ${fmt(n[s] / cur.V)} mol/L</div>
      ${delta !== null ? `<div class="delta">较对照 Δn = ${delta >= 0 ? '+' : ''}${fmt(delta)} mol</div>` : ''}
      ${extra}
    </div>`;
  }).join('');
}

function renderQPanel(cur, n) {
  let rows;
  if (SPECIES.every((s) => n[s] > 0)) {
    const { Q1, Q2 } = reactionQuotients(n, cur.V);
    rows = [
      ['R1: A+B⇌C', Q1, cur.K1],
      ['R2: A+C⇌D', Q2, cur.K2],
    ].map(([name, Q, K]) => {
      const t = Math.log(Q / K);
      const dir = Math.abs(t) < 1e-6 ? '⇌ 处于平衡' : t < 0 ? '→ 正向趋势（Q<K）' : '← 逆向趋势（Q>K）';
      return `<div class="qrow"><b>${name}</b><span>Q = ${fmt(Q)}</span><span>K = ${fmt(K)}</span><span class="dir">ln(Q/K) = ${fmt(t)}，${dir}</span></div>`;
    }).join('');
  } else {
    rows = '<p class="hint">有物种为零或负，反应商无定义（位于可行域边界或之外）。</p>';
  }
  $('qPanel').innerHTML = rows;
}

function renderConservation(n) {
  const { T1, T2 } = invariants(n);
  $('consPanel').innerHTML =
    `<div class="cons"><span>T1 = n<sub>A</sub>+n<sub>C</sub>+2n<sub>D</sub> = <b>${fmt(T1, 6)}</b> mol</span>` +
    `<span>T2 = n<sub>B</sub>+n<sub>C</sub>+n<sub>D</sub> = <b>${fmt(T2, 6)}</b> mol</span></div>` +
    '<p class="hint">拖动 ξ、求解平衡时 T1、T2 严格不变；只有补料才会改变它们（稀释只改变 V）。</p>';
}

// ---------- 摩尔数柱状图（对照 = 扰动前快照） ----------
function renderBars(cur, n) {
  const canvas = $('barsCanvas');
  const ctx = canvas.getContext('2d');
  const dpr = window.devicePixelRatio || 1;
  const W = 420, H = 190;
  if (canvas.width !== W * dpr) { canvas.width = W * dpr; canvas.height = H * dpr; }
  canvas.style.width = W + 'px'; canvas.style.height = H + 'px';
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, W, H);
  const cmp = app.view.comparison;
  const maxV = Math.max(1e-12, ...SPECIES.map((s) => n[s]), ...(cmp ? SPECIES.map((s) => cmp.n[s]) : []));
  const base = H - 26, top = 12;
  const bw = 56, gap = (W - 40 - bw * 4) / 5;
  SPECIES.forEach((s, i) => {
    const x = 20 + gap + i * (bw + gap);
    const h = ((n[s] || 0) / maxV) * (base - top);
    if (cmp) {
      const hc = (cmp.n[s] / maxV) * (base - top);
      ctx.strokeStyle = COLORS[s]; ctx.lineWidth = 1.5; ctx.setLineDash([3, 3]);
      ctx.strokeRect(x - 5, base - hc, bw + 10, hc);
      ctx.setLineDash([]);
    }
    ctx.fillStyle = COLORS[s];
    ctx.fillRect(x, base - h, bw, Math.max(0, h));
    ctx.fillStyle = '#1d2433'; ctx.font = '12px system-ui'; ctx.textAlign = 'center';
    ctx.fillText(s, x + bw / 2, base + 16);
    ctx.fillText(fmt(n[s]), x + bw / 2, base - h - 5);
    ctx.textAlign = 'left';
  });
  $('comparisonInfo').textContent = cmp
    ? `对照（虚线框）：扰动前状态 n = (${fmtN(cmp.n)}) mol，V = ${fmt(cmp.V)} L。`
    : '暂无对照：发生稀释或补料后，这里会保留扰动前的状态作对照。';
}

// ---------- 求解面板与逐步解释 ----------
function renderSolverPanel() {
  const r = app.view.lastReport;
  if (!r) {
    $('solverStatus').textContent = '';
    $('solverMessage').textContent = '尚未求解。';
    $('stepsTable').querySelector('tbody').innerHTML = '';
    return;
  }
  const label = { converged: '收敛', boundary: '边界平衡', failed: '未收敛', degenerate: '退化体系' }[r.status];
  $('solverStatus').innerHTML = `<span class="badge ${r.status}">${label}</span><span>${r.message}</span>`;
  $('solverMessage').innerHTML =
    `<p><span class="badge ${r.status}">${label}</span>${r.message}</p>` +
    (r.residuals ? `<p>最终残差：f₁ = ${fmt(r.residuals[0])}，f₂ = ${fmt(r.residuals[1])}；迭代 ${r.iterations} 次。` +
      '残差定义为 f = ln(Q/K)，平衡 ⇔ f = 0；牛顿步在 ξ 平面进行，线搜索保证所有物种严格为正。</p>' : '');
  const tbody = $('stepsTable').querySelector('tbody');
  tbody.innerHTML = (r.steps || []).map((s) =>
    `<tr><td>${s.k}</td><td>${fmt(s.xi[0])}</td><td>${fmt(s.xi[1])}</td>` +
    `<td>${fmt(s.n.A)}</td><td>${fmt(s.n.B)}</td><td>${fmt(s.n.C)}</td><td>${fmt(s.n.D)}</td>` +
    `<td>${fmt(s.f[0])}</td><td>${fmt(s.f[1])}</td>` +
    `<td>${s.lambda === null ? '—' : fmt(s.lambda, 2)}</td><td>${s.note}</td></tr>`,
  ).join('');
}

// ---------- 事件时间线 ----------
function renderTimeline() {
  const activeIds = new Set(activeEvents(app.project).map((e) => e.id));
  const labels = { setup: '初始设定', solve: '求平衡', dilute: '稀释', feed: '补料', undo: '撤销' };
  const items = [...app.project.events].reverse().map((ev) => {
    const undone = !activeIds.has(ev.id) && ev.type !== 'undo' ? ' undone' : '';
    let summary = '';
    if (ev.type === 'setup') summary = `n₀ = (${fmtN(ev.setup.n0)}) mol，V = ${fmt(ev.setup.V)} L，K1 = ${fmt(ev.setup.K1)}，K2 = ${fmt(ev.setup.K2)}`;
    else if (ev.type === 'solve') summary = `ξ → (${fmt(ev.state.xi[0])}, ${fmt(ev.state.xi[1])}) mol，${ev.report.status === 'converged' ? '收敛' : '边界平衡'}`;
    else if (ev.type === 'dilute') summary = `加水 ΔV = ${fmt(ev.deltaV)} L → V = ${fmt(ev.state.V)} L（物质的量不变）`;
    else if (ev.type === 'feed') summary = `补加 ${ev.species} +${fmt(ev.delta)} mol`;
    else if (ev.type === 'undo') {
      const rn = amountsFromExtents(ev.restoredState.anchor, ev.restoredState.xi);
      const rt = invariants(rn);
      summary = `撤销 ${ev.target}，恢复操作前总量 T1 = ${fmt(rt.T1, 6)} mol，T2 = ${fmt(rt.T2, 6)} mol`;
    }
    const st = ev.type === 'undo' ? null : ev.state;
    const stateText = st
      ? `<span class="ev-state">n = (${fmtN(amountsFromExtents(st.anchor, st.xi))}) mol，T1 = ${fmt(invariants(amountsFromExtents(st.anchor, st.xi)).T1, 6)}，T2 = ${fmt(invariants(amountsFromExtents(st.anchor, st.xi)).T2, 6)}</span>`
      : '';
    return `<li class="${undone.trim()}"><span class="ev-id">${ev.id}</span><b>${labels[ev.type]}</b> ${summary}<br>${stateText}</li>`;
  });
  $('timelineList').innerHTML = items.join('');
}

// ---------- 事件处理 ----------
function onSolve() {
  const { event, report } = applySolve(app.project);
  app.view.lastReport = report;
  $('stepsDetails').open = true;
  if (event) {
    app.view.xi = [...report.xi];
    persist();
    render();
    if (report.status === 'boundary') showMessage(report.message, 'warn');
    else showMessage(report.message);
  } else {
    render();
    showMessage(report.message, report.status === 'degenerate' ? 'warn' : 'error');
  }
}

function onDilute() {
  const dv = +$('diluteDV').value;
  try {
    app.view.comparison = currentState(app.project);
    applyDilute(app.project, dv);
    app.view.xi = [0, 0];
    persist(); render();
    showMessage(`已加水 ${fmt(dv)} L：物质的量不变，V 增大，Q 被拉离 K；请从当前真实物质量继续求解。`);
  } catch (e) { app.view.comparison = null; showMessage(e.message, 'error'); render(); }
}

function onFeed() {
  const sp = $('feedSpecies').value;
  const delta = +$('feedAmount').value;
  try {
    app.view.comparison = currentState(app.project);
    applyFeed(app.project, sp, delta);
    app.view.xi = [0, 0];
    persist(); render();
    showMessage(`已补加 ${sp} ${fmt(delta)} mol：总量已更新（守恒量随之改变），请继续求解。`);
  } catch (e) { app.view.comparison = null; showMessage(e.message, 'error'); render(); }
}

function onUndo() {
  const ev = undoLastPerturbation(app.project);
  if (!ev) { showMessage('没有可撤销的扰动（补料/稀释）。', 'warn'); return; }
  const cur = currentState(app.project);
  app.view.xi = [...cur.xi];
  app.view.comparison = null;
  persist(); render();
  showMessage(`已撤销 ${ev.target}：恢复该次操作前的总量 T1 = ${fmt(cur.totals.T1, 6)} mol，T2 = ${fmt(cur.totals.T2, 6)} mol。`);
}

function onSave() {
  const json = serializeProject(app.project);
  const blob = new Blob([json], { type: 'application/json' });
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = (app.project.title || 'equilibrium-project') + '.json';
  a.click();
  URL.revokeObjectURL(a.href);
  persist();
  showMessage('项目已保存（下载 JSON 并写入本地存储）；重放事件日志可复现每次扰动。');
}

function onLoadFile(file) {
  file.text().then((text) => {
    try {
      const project = parseProject(text);
      const replay = replayProject(project);
      if (!replay.ok) {
        showMessage(`载入失败：重放与记录不符（${replay.mismatches[0].eventId}），文件可能被篡改。`, 'error');
        return;
      }
      setProject(project, `已载入「${project.title}」，重放 ${project.events.length} 个事件全部吻合。`);
      fillSetupInputs(project.events[0].setup);
    } catch (e) {
      showMessage('载入失败：' + e.message, 'error');
    }
  });
}

function loadExample(idx) {
  const ex = buildExamples()[idx];
  setProject(ex.project, `已载入${ex.title}。${ex.description}`);
  fillSetupInputs(ex.project.events[0].setup);
}

// ---------- 启动 ----------
function init() {
  $('btnApplySetup').addEventListener('click', () => {
    const setup = setupFromInputs();
    const errs = validateSetup(setup);
    if (errs.length) { showMessage(errs.join('；'), 'error'); return; }
    setProject(createProject(setup), '已开始新项目：拖动 ξ₁、ξ₂ 观察两个反应争用 A，然后求平衡。');
  });
  $('btnSolve').addEventListener('click', onSolve);
  $('btnDilute').addEventListener('click', onDilute);
  $('btnFeed').addEventListener('click', onFeed);
  $('btnUndo').addEventListener('click', onUndo);
  $('btnSave').addEventListener('click', onSave);
  $('btnLoad').addEventListener('click', () => $('fileLoad').click());
  $('fileLoad').addEventListener('change', (e) => { if (e.target.files[0]) onLoadFile(e.target.files[0]); e.target.value = ''; });
  $('btnEx1').addEventListener('click', () => loadExample(0));
  $('btnEx2').addEventListener('click', () => loadExample(1));
  $('xi1Range').addEventListener('input', (e) => onSlider(0, e.target.value));
  $('xi2Range').addEventListener('input', (e) => onSlider(1, e.target.value));
  $('xi1Num').addEventListener('change', (e) => onSlider(0, e.target.value));
  $('xi2Num').addEventListener('change', (e) => onSlider(1, e.target.value));
  $('mapCanvas').addEventListener('click', (e) => {
    // 画布点击 → 反解 ξ 并夹取到可行域
    const cur = currentState(app.project);
    const rect = e.target.getBoundingClientRect();
    const t = mapTransform(cur);
    const x = t.invX(e.clientX - rect.left);
    const y = t.invY(e.clientY - rect.top);
    app.view.xi = clampToFeasible(cur.anchor, [x, y]);
    render();
  });

  // 启动：优先恢复本地存储的项目，否则新建默认项目
  let restored = null;
  try {
    const saved = localStorage.getItem(STORAGE_KEY);
    if (saved) {
      const p = parseProject(saved);
      if (replayProject(p).ok) restored = p;
    }
  } catch { /* 损坏的存档直接忽略 */ }
  if (restored) {
    setProject(restored, `已恢复上次项目「${restored.title}」。`);
    fillSetupInputs(restored.events[0].setup);
  } else {
    setProject(createProject(setupFromInputs()), null);
  }
}

init();
