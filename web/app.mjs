// 交互调参台前端：两套 Simulator（方案 A/B）由同一播放时钟同步推进，
// 所有算法都来自 ../src（与 node:test 共用同一份实现）。

import { Simulator } from '../src/simulator.mjs';
import { PlaybackClock } from '../src/clock.mjs';
import { TimeChart } from '../src/chart.mjs';
import { DEFAULT_PID_A, DEFAULT_PID_B, DEFAULT_DT, CHART_WINDOW_S, MODEL } from '../src/defaults.mjs';
import { run as runSaturation } from '../tests/materials/saturation.mjs';
import { run as runBumpless } from '../tests/materials/bumpless.mjs';
import { run as runPeriod } from '../tests/materials/period.mjs';
import { run as runPlayback } from '../tests/materials/playback.mjs';

const $ = (sel) => document.querySelector(sel);
const $$ = (sel) => [...document.querySelectorAll(sel)];

const COLOR = {
  A: '#165dff',
  B: '#e08e0b',
  sp: '#374151',
};

const state = {
  params: { A: { ...DEFAULT_PID_A }, B: { ...DEFAULT_PID_B } },
  sims: {},
  clocks: {},
  running: false,
  speed: 1,
  dt: DEFAULT_DT,
  sp: 40,
  mode: 'auto',
  compare: true,
  locked: false,
  activeScheme: 'A',
};

// ---------------- 仿真生命周期 ----------------

function buildSims() {
  state.sims.A = new Simulator({ ...state.params.A }, { sp: state.sp, dt: state.dt });
  state.sims.B = new Simulator({ ...state.params.B }, { sp: state.sp, dt: state.dt });
  state.clocks.A = new PlaybackClock(state.sims.A, state.speed);
  state.clocks.B = new PlaybackClock(state.sims.B, state.speed);
  if (state.mode === 'manual') {
    state.sims.A.enterManual();
    state.sims.B.enterManual();
  }
}

function resetAll() {
  buildSims();
  syncManualSlider();
  render();
}

// 两方案同拍数推进，保证对照时刻严格对齐
function advanceBoth(wallDt) {
  const nA = state.clocks.A.advance(wallDt);
  const nB = state.clocks.B.advance(wallDt);
  if (nA !== nB) console.warn('两方案推进拍数不一致', nA, nB);
}

function singleStepBoth() {
  state.clocks.A.singleStep();
  state.clocks.B.singleStep();
  render();
}

// ---------------- 图表 ----------------

const tempChart = new TimeChart($('#chart-temp'), {
  yMin: 15, yMax: 85, windowS: CHART_WINDOW_S, yLabel: '°C', formatY: (v) => v.toFixed(0),
});
const outChart = new TimeChart($('#chart-out'), {
  yMin: -0.2, yMax: 1.15, windowS: CHART_WINDOW_S, formatY: (v) => v.toFixed(2),
});

function chartConfig() {
  const showB = state.compare;
  const primary = state.sims[state.activeScheme];
  const primaryColor = state.activeScheme === 'A' ? COLOR.A : COLOR.B;
  const otherScheme = state.activeScheme === 'A' ? 'B' : 'A';
  const secondary = showB ? state.sims[otherScheme] : null;
  const secondaryColor = otherScheme === 'A' ? COLOR.A : COLOR.B;

  tempChart.setSeries([
    { key: 'sp', color: COLOR.sp, dashed: true, width: 1.4, label: '设定值 SP' },
    { key: 'y', color: primaryColor, width: 2, label: showB ? `温度 PV · ${state.activeScheme}` : '温度 PV' },
    ...(secondary ? [{ key: 'y', color: secondaryColor, width: 2, label: `温度 PV · ${otherScheme}` }] : []),
  ]);
  const tempHists = [primary.history, primary.history];
  if (secondary) tempHists.push(secondary.history);
  tempChart.draw(
    tempHists,
    primary.t,
    [{ t: MODEL.theta, label: 'θ=2s 纯滞后', color: '#9ca3af' }],
  );

  const outSeries = [
    { key: 'u', color: primaryColor, width: 2, label: showB ? `输出 u · ${state.activeScheme}` : '输出 u' },
    { key: 'i', color: primaryColor, width: 1.3, dashed: true, label: `积分 I · ${state.activeScheme}` },
    { key: 'uMax', color: primaryColor, width: 1, dashed: true, step: true, label: `uMax · ${state.activeScheme}` },
  ];
  const outHists = [primary.history, primary.history, primary.history];
  if (secondary) {
    outSeries.push(
      { key: 'u', color: secondaryColor, width: 2, label: `输出 u · ${otherScheme}` },
      { key: 'i', color: secondaryColor, width: 1.3, dashed: true, label: `积分 I · ${otherScheme}` },
      { key: 'uMax', color: secondaryColor, width: 1, dashed: true, step: true, label: `uMax · ${otherScheme}` },
    );
    outHists.push(secondary.history, secondary.history, secondary.history);
  }
  outChart.setSeries(outSeries);
  outChart.draw(outHists, primary.t);
}

// ---------------- 读数卡片 ----------------

function buildReadouts() {
  const root = $('#readouts');
  root.innerHTML = '';
  const schemes = state.compare ? ['A', 'B'] : [state.activeScheme];
  for (const s of schemes) {
    for (const key of ['sp', 'y', 'u', 'i']) {
      const card = document.createElement('div');
      card.className = `readout scheme-${s.toLowerCase()}`;
      card.innerHTML = `<div class="name" id="rd-name-${s}-${key}"></div>
        <div class="val"><span id="rd-val-${s}-${key}">–</span> <span class="unit" id="rd-unit-${s}-${key}"></span></div>`;
      root.appendChild(card);
    }
  }
  const meta = document.createElement('div');
  meta.className = 'readout';
  meta.innerHTML = `<div class="name">仿真时间 / 模式</div>
    <div class="val"><span id="rd-time">0.0</span> <span class="unit">s</span></div>
    <div style="margin-top:2px"><span id="rd-mode" class="badge man">自动</span><span id="rd-sat" class="badge sat" style="display:none">饱和</span></div>`;
  root.appendChild(meta);
}

const READOUT_DEF = {
  sp: ['设定值 SP', '°C', 1],
  y: ['温度 PV', '°C', 2],
  u: ['执行器输出 u', '', 3],
  i: ['积分分量 I', '', 3],
};

function updateReadouts() {
  const schemes = state.compare ? ['A', 'B'] : [state.activeScheme];
  for (const s of schemes) {
    const p = state.sims[s].latest();
    for (const [key, [name, unit, dig]] of Object.entries(READOUT_DEF)) {
      const nameEl = document.getElementById(`rd-name-${s}-${key}`);
      const valEl = document.getElementById(`rd-val-${s}-${key}`);
      const unitEl = document.getElementById(`rd-unit-${s}-${key}`);
      if (!nameEl) continue;
      nameEl.textContent = `${name} · ${s}`;
      valEl.textContent = p[key].toFixed(dig);
      unitEl.textContent = unit;
    }
  }
  $('#rd-time').textContent = state.sims[state.activeScheme].t.toFixed(1);
  const primary = state.sims[state.activeScheme].latest();
  const modeEl = $('#rd-mode');
  modeEl.textContent = primary.mode === 'manual' ? '手动' : '自动';
  modeEl.className = `badge ${primary.mode === 'manual' ? 'man' : ''}`;
  const satEl = $('#rd-sat');
  satEl.style.display = primary.saturated ? 'inline-block' : 'none';
}

// ---------------- 控件绑定 ----------------

function bindControls() {
  $('#btn-play').addEventListener('click', () => {
    state.running = !state.running;
    $('#btn-play').textContent = state.running ? '⏸ 暂停' : '▶ 播放';
  });
  $('#btn-step').addEventListener('click', singleStepBoth);
  $('#btn-reset').addEventListener('click', () => {
    state.running = false;
    $('#btn-play').textContent = '▶ 播放';
    resetAll();
  });
  $('#sel-speed').addEventListener('change', (e) => {
    state.speed = Number(e.target.value);
    state.clocks.A.setSpeed(state.speed);
    state.clocks.B.setSpeed(state.speed);
  });
  $('#sel-dt').addEventListener('change', (e) => {
    state.dt = Number(e.target.value);
    // 关键：只改后续区间长度，积分状态与滞后队列原样保留
    state.sims.A.setDt(state.dt);
    state.sims.B.setDt(state.dt);
    render();
  });

  // 模式切换
  $('#btn-auto').addEventListener('click', () => switchMode('auto'));
  $('#btn-manual').addEventListener('click', () => switchMode('manual'));
  $('#in-manual').addEventListener('input', (e) => {
    const u = Number(e.target.value);
    $('#out-manual').textContent = u.toFixed(2);
    state.sims.A.setManualOutput(u);
    state.sims.B.setManualOutput(u);
  });

  // 设定值（数字框与滑块联动）
  const spNum = $('#in-sp-num');
  const spRange = $('#in-sp-range');
  const onSp = (v) => {
    state.sp = Number(v);
    spNum.value = state.sp;
    spRange.value = state.sp;
    state.sims.A.setSp(state.sp);
    state.sims.B.setSp(state.sp);
  };
  spNum.addEventListener('change', () => onSp(spNum.value));
  spRange.addEventListener('input', () => onSp(spRange.value));

  // 方案选择与对照
  $$('input[name="scheme"]').forEach((r) => r.addEventListener('change', (e) => {
    state.activeScheme = e.target.value;
    buildReadouts();
    render();
  }));
  $('#ck-compare').addEventListener('change', (e) => {
    state.compare = e.target.checked;
    buildReadouts();
    render();
  });
  $('#ck-lock').addEventListener('change', (e) => {
    state.locked = e.target.checked;
    applyLock();
  });

  // 八个调参输入
  $$('input[data-scheme]').forEach((input) => {
    input.addEventListener('change', () => {
      const s = input.dataset.scheme;
      const key = input.dataset.key;
      const v = Number(input.value);
      if (!Number.isFinite(v)) return;
      state.params[s][key] = v;
      state.sims[s].setPidParams({ ...state.params[s] });
      render();
    });
  });
}

function switchMode(mode) {
  if (mode === state.mode) return;
  state.mode = mode;
  if (mode === 'manual') {
    state.sims.A.enterManual();
    state.sims.B.enterManual();
  } else {
    // 无扰切换：由当前输出反算积分状态，输出不跳变
    state.sims.A.enterAuto();
    state.sims.B.enterAuto();
  }
  $('#btn-auto').classList.toggle('active', mode === 'auto');
  $('#btn-manual').classList.toggle('active', mode === 'manual');
  $('#in-manual').disabled = mode !== 'manual';
  $('#mode-hint').textContent = mode === 'manual'
    ? '手动模式：直接拖动改变执行器输出，积分冻结；切回自动时按当前输出反算 I。'
    : '自动模式：PID 计算输出。';
  syncManualSlider();
  render();
}

function syncManualSlider() {
  const u = state.sims[state.activeScheme].latest().u;
  $('#in-manual').value = u;
  $('#out-manual').textContent = u.toFixed(2);
}

function applyLock() {
  $$('input[data-scheme]').forEach((i) => { i.disabled = state.locked; });
  $('.locked-banner')?.remove();
  if (state.locked) {
    const banner = document.createElement('div');
    banner.className = 'locked-banner show';
    banner.textContent = '参数已锁定：Kp / Ki / Kd / uMax 不可修改（播放、单步、设定值与采样周期仍可调）。';
    $('#fs-params').prepend(banner);
  }
}

function fillParamInputs() {
  for (const s of ['A', 'B']) {
    for (const [key, v] of Object.entries(state.params[s])) {
      const input = document.querySelector(`input[data-scheme="${s}"][data-key="${key}"]`);
      if (input && v != null) input.value = v;
    }
  }
}

// ---------------- 渲染与主循环 ----------------

function render() {
  updateReadouts();
  chartConfig();
}

function loop() {
  if (state.running) {
    // 墙钟间隔由 rAF 时间戳给出；倍率只换算仿真时间，不改变仿真结果
    const wallDt = state._lastFrame == null ? 0 : Math.min(0.25, (performance.now() - state._lastFrame) / 1000);
    state._lastFrame = performance.now();
    advanceBoth(wallDt);
    render();
  } else {
    state._lastFrame = null;
  }
  requestAnimationFrame(loop);
}

// ---------------- 教学材料页 ----------------

async function renderMaterials() {
  const root = $('#materials-root');
  if (root.dataset.rendered) return;
  root.dataset.rendered = '1';
  const fixture = await (await fetch('/sample.json')).json();
  const results = [
    { r: runSaturation(), charts: [
      { title: '温度 PV', key: 'y', yMin: 15, yMax: 55, dig: 1 },
      { title: '执行器输出 u', key: 'u', yMin: -0.1, yMax: 1.0, dig: 2 },
    ] },
    { r: runBumpless(fixture), charts: [
      { title: '执行器输出 u 与积分 I', key: 'u', yMin: -0.3, yMax: 1.2, dig: 2, extraKey: 'i' },
    ] },
    { r: runPeriod(), charts: [
      { title: '温度 PV（固定 vs 变速采样周期）', key: 'y', yMin: 15, yMax: 65, dig: 1 },
    ] },
    { r: runPlayback(), charts: [
      { title: '温度 PV（1×/2×/4× 与单步参考完全重合）', key: 'y', yMin: 15, yMax: 60, dig: 1 },
    ] },
  ];

  for (const { r, charts } of results) {
    const card = document.createElement('section');
    card.className = 'material';
    const pass = materialPass(r);
    card.innerHTML = `
      <h3>${r.meta.title} <span class="pass-pill"></span></h3>
      <p class="desc">${r.meta.desc}</p>
      <ul class="checks">${r.meta.checks.map((c) => `<li>${c}</li>`).join('')}</ul>
      <div class="summary">${r.summary.map((s) => `<p>${s}</p>`).join('')}</div>
      <div class="mat-charts"></div>
      <div class="metric-row">${metricChips(r).map((c) => `<span class="metric-chip">${c}</span>`).join('')}</div>`;
    card.querySelector('.pass-pill').textContent = pass ? '断言通过 ✓' : '请检查';
    card.querySelector('.pass-pill').style.background = pass ? '#e9f9ef' : '#fde8e6';
    card.querySelector('.pass-pill').style.color = pass ? '#16a34a' : '#e74c3c';

    const chartsHost = card.querySelector('.mat-charts');
    for (const spec of charts) {
      const wrap = document.createElement('div');
      wrap.innerHTML = `<h2 style="font-size:.86rem;margin:.6rem 0 .3rem">${spec.title}</h2>`;
      const cv = document.createElement('canvas');
      wrap.appendChild(cv);
      chartsHost.appendChild(wrap);
      const chart = new TimeChart(cv, {
        yMin: spec.yMin, yMax: spec.yMax, windowS: 1e9, formatY: (v) => v.toFixed(spec.dig),
      });
      const series = r.traces.map((tr, idx) => ({
        key: spec.key,
        color: ['#165dff', '#e08e0b', '#16a34a', '#9333ea'][idx % 4],
        width: idx === 0 ? 2 : 1.4,
        dashed: idx > 0,
        label: tr.label,
      }));
      if (spec.extraKey) {
        for (const tr of r.traces) {
          series.push({ key: spec.extraKey, color: '#7a8190', width: 1.2, dashed: true, label: `${tr.label} · I` });
        }
      }
      chart.setSeries(series);
      const hists = r.traces.map((tr) => tr.points);
      const endT = Math.max(...hists.map((h) => h.at(-1).t));
      chart.configure({ windowS: endT });
      const highlights = (r.events || []).map((ev) => ({ t: ev.t, label: ev.type, color: '#9ca3af' }));
      chart.draw(hists, endT, highlights);
    }
    root.appendChild(card);
  }
}

function materialPass(r) {
  switch (r.meta.id) {
    case 'saturation-recovery':
      return r.metrics.withBackCalc.saturatedAtEnd === false
        && r.metrics.noBackCalc.saturationFraction === 1;
    case 'manual-auto-bumpless':
      return r.metrics.jumpOnEnterAuto === 0 && r.metrics.fixtureCheck.matchesFixtureValue;
    case 'sample-period-change':
      return r.metrics.lagOk && r.metrics.queueOk
        && r.metrics.boundaries.every((b) => b.yJump === 0 && b.iJump === 0);
    case 'playback-speed-consistency':
      return r.metrics.comparisons.every((c) => c.maxAbs === 0);
    default:
      return false;
  }
}

function metricChips(r) {
  const m = r.metrics;
  switch (r.meta.id) {
    case 'saturation-recovery':
      return [
        `回算贴边比例 <b>${(m.withBackCalc.saturationFraction * 100).toFixed(0)}%</b>`,
        `无回算贴边比例 <b>${(m.noBackCalc.saturationFraction * 100).toFixed(0)}%</b>`,
        `回算积分峰值 <b>${m.withBackCalc.maxI.toFixed(3)}</b>`,
        `无回算积分峰值 <b>${m.noBackCalc.maxI.toFixed(3)}</b>`,
      ];
    case 'manual-auto-bumpless':
      return [
        `切手动跳变 <b>${m.jumpOnEnterManual}</b>`,
        `切自动跳变 <b>${m.jumpOnEnterAuto}</b>`,
        `反算 I <b>${m.integralBackCalc.toFixed(4)}</b>`,
        `fixture 约定 <b>${m.fixtureCheck.expectedIntegralOnAuto}</b>`,
      ];
    case 'sample-period-change':
      return [
        ...m.lagTests.map((l) => `dt=${l.dt}s 首响应 <b>${l.t}s</b>`),
        `共同时间点温差 <b>${m.maxCommonDiff.toFixed(3)}°C</b>`,
        `终值差 <b>${m.finalDiff.toExponential(1)}°C</b>`,
      ];
    case 'playback-speed-consistency':
      return m.comparisons.map((c) => `${c.speed}× 墙钟 <b>${c.wallTime.toFixed(1)}s</b> 偏差 <b>${c.maxAbs}</b>`);
    default:
      return [];
  }
}

// ---------------- 启动 ----------------

$$('.tab').forEach((tab) => tab.addEventListener('click', () => {
  $$('.tab').forEach((t) => t.classList.toggle('active', t === tab));
  $$('.tab-panel').forEach((p) => p.classList.toggle('active', p.id === `tab-${tab.dataset.tab}`));
  if (tab.dataset.tab === 'materials') renderMaterials();
}));

bindControls();
fillParamInputs();
buildSims();
buildReadouts();
render();
requestAnimationFrame(loop);
