// 页面主控制器：参数编辑 → 整条流水线重算 → Canvas 重绘。
// 任何参数（尤其采样相位）变化都会重新调用 runSimulation，
// 采样位置、训练目标对齐与均衡延迟在 sim.mjs 内一次性重建。
import { runSimulation, eyeFolds, DEFAULTS } from '../src/sim.mjs';
import { MATERIALS, getMaterial } from '../src/materials.mjs';
import { drawWaveform, drawEye, drawMse, drawCoeffs, REGION_COLORS } from './render.mjs';

const STORAGE_KEY = 'eye-bench-params-v1';
const $ = (sel) => document.querySelector(sel);

const state = {
  params: structuredClone(DEFAULTS),
  result: null,
  folds: null,
  cursor: 0,
  playing: false,
  timer: null,
  snapshot: null, // { params, result, folds }
  visible: { startup: true, train: true, gap: true, decision: true }
};

function toast(msg) {
  const el = $('#toast');
  el.textContent = msg;
  el.classList.add('show');
  clearTimeout(toast._t);
  toast._t = setTimeout(() => el.classList.remove('show'), 2200);
}

function rebuild({ keepCursor = false } = {}) {
  let r;
  try {
    r = runSimulation(state.params);
  } catch (err) {
    toast('参数无效：' + err.message);
    return false;
  }
  state.result = r;
  state.folds = eyeFolds(r);
  state.params = r.params; // 归一化后的参数回写
  if (!keepCursor || state.cursor > r.rxWave.length - 1) state.cursor = 0;
  renderAll();
  return true;
}

function renderAll() {
  const r = state.result;
  if (!r) return;
  const snap = state.snapshot;
  drawWaveform($('#waveCv'), r, state.cursor, snap?.result ?? null);
  drawEye($('#eyeCv'), state.folds, state.visible, r, snap?.folds ?? null);
  drawMse($('#mseCv'), r);
  drawCoeffs($('#coefCv'), r, snap?.result ?? null);
  renderStats();
  renderStatus();
  renderTable();
  renderSnapshotInfo();
}

function renderStats() {
  const r = state.result;
  const s = r.stats;
  const berClass = s.errors === 0 ? 'good' : 'bad';
  $('#stats').innerHTML = `
    <div class="stat"><span>正式判决符号</span><b>${s.decisionCount}</b></div>
    <div class="stat ${berClass}"><span>均衡误码 / BER</span><b>${s.errors} / ${s.ber === null ? '-' : (s.ber * 100).toFixed(2) + '%'}</b></div>
    <div class="stat"><span>未均衡误码 / BER</span><b>${s.rawErrors} / ${(s.rawBer * 100).toFixed(2)}%</b></div>
    <div class="stat"><span>训练 MSE（冻结时）</span><b>${r.trainMse === null ? '-' : r.trainMse.toFixed(4)}</b></div>
    <div class="stat"><span>LMS 更新次数</span><b>${r.updates}</b></div>
    <div class="stat"><span>冻结位置（样本步 k）</span><b>${r.regions.frozenAt}</b></div>`;
}

function regionOf(d) {
  const { trainStart, trainEnd, decStart } = state.result.regions;
  if (d < trainStart) return ['startup', '滤波启动'];
  if (d < trainEnd) return ['train', '训练段'];
  if (d < decStart) return ['gap', '冻结排空'];
  return ['decision', '正式判决'];
}

function renderStatus() {
  const r = state.result;
  const n = state.cursor;
  const lines = [];
  lines.push(`游标样本 n=${n}，rx[n]=${r.rxWave[n]?.toFixed(4) ?? '-'}`);
  const k = r.sampleIndices.indexOf(n);
  if (k >= 0) {
    const st = r.steps[k];
    const regionName = { fill: '延迟线填充', train: '训练段', gap: '冻结排空', decision: '正式判决' }[st.mode];
    lines.push(`→ 符号速率步 k=${k}，对应发送符号 d=${st.d}（${regionName}），实际采样索引=${st.sampleIndex}，采样值 x=${st.x.toFixed(4)}`);
    lines.push(`  均衡输出 y=${st.y.toFixed(4)}${st.target === null ? '，本步无目标（不训练）' : `，训练目标=${st.target}，误差 e=${st.e.toFixed(4)}`}`);
    const dec = r.decisions.find((d) => d.sampleIndex === n);
    if (dec) {
      lines.push(`  正式判决：抽头实际输入 u=[${Array.from(dec.input).map((v) => v.toFixed(3)).join(', ')}]`);
      lines.push(`  判决=${dec.hat} 真实=${dec.truth} 未均衡判决=${dec.rawHat}（基于 rawX=${dec.rawX.toFixed(3)}）${dec.isError ? '  ★ 误码' : ''}`);
    }
  } else {
    lines.push('（该样本不是符号采样点，仅参与波形/眼图显示）');
  }
  const [rid, rname] = k >= 0 ? regionOf(r.steps[k].d) : ['-', '-'];
  if (k >= 0) lines.push(`区间归属：${rname}，颜色 ${rid}`);
  $('#status').textContent = lines.join('\n');
}

function renderTable() {
  const r = state.result;
  const head = `<tr><th>符号 d</th><th>步 k</th><th>样本索引</th><th>实际样本 rawX</th><th>抽头输入 u0..u4</th><th>均衡输出 y</th><th>判决</th><th>真实</th><th>未均衡</th><th>结果</th></tr>`;
  const rows = r.decisions.map((d) => {
    const cur = d.sampleIndex === state.cursor ? ' class="current"' : '';
    const u = Array.from(d.input).map((v) => v.toFixed(2)).join(', ');
    return `<tr${cur}>
      <td>${d.d}</td><td>${d.k}</td><td>${d.sampleIndex}</td><td>${d.rawX.toFixed(3)}</td>
      <td>${u}</td><td>${d.y.toFixed(3)}</td>
      <td class="${d.isError ? 'ng' : 'ok'}">${d.hat}</td><td>${d.truth}</td>
      <td class="${d.isRawError ? 'ng' : 'ok'}">${d.rawHat}</td>
      <td class="${d.isError ? 'ng' : 'ok'}">${d.isError ? '误码' : '正确'}</td></tr>`;
  }).join('');
  $('#decisionTable').innerHTML = head + rows;
  const cur = $('#decisionTable tr.current');
  if (cur) cur.scrollIntoView({ block: 'nearest' });
}

function renderSnapshotInfo() {
  const el = $('#snapshotInfo');
  if (!state.snapshot) {
    el.innerHTML = '尚无冻结快照。调整参数后点击「冻结快照」可把当前结果以紫色虚线叠加比较。';
    return;
  }
  const s = state.snapshot;
  const p = s.params;
  el.innerHTML = `快照参数：相位 ${p.phase}，多径系数 ${p.taps.map((t) => t.gain).join(' / ')}，` +
    `训练 ${p.trainSymbols} 符号，均衡 BER ${(s.result.stats.ber * 100).toFixed(2)}%（${s.result.stats.errors}/${s.result.stats.decisionCount}）`;
}

// ---------- 控件 ----------
const SLIDERS = [
  { id: 'phase', key: 'phase', min: 0, max: 7, step: 1, fmt: (v) => v + '（4=符号中心）' },
  { id: 'mu', key: 'mu', min: 0.01, max: 0.3, step: 0.01, fmt: (v) => v.toFixed(2) },
  { id: 'rolloff', key: 'rolloff', min: 0.1, max: 1, step: 0.05, fmt: (v) => v.toFixed(2) },
  { id: 'numSymbols', key: 'numSymbols', min: 80, max: 400, step: 10, fmt: String },
  { id: 'guardSymbols', key: 'guardSymbols', min: 0, max: 16, step: 1, fmt: String },
  { id: 'trainSymbols', key: 'trainSymbols', min: 10, max: 80, step: 2, fmt: String }
];

function buildSliders() {
  const host = $('#sliders');
  host.innerHTML = SLIDERS.map((c) => `
    <div class="control">
      <label for="${c.id}">${labelOf(c.key)}<output id="${c.id}Val"></output></label>
      <input type="range" id="${c.id}" min="${c.min}" max="${c.max}" step="${c.step}">
    </div>`).join('') + `
    <div class="control">
      <label for="seed">PRNG 种子<output id="seedVal"></output></label>
      <input type="number" id="seed" min="1" max="4294967295" step="1">
    </div>`;
  for (const c of SLIDERS) {
    const input = $('#' + c.id);
    input.addEventListener('input', () => {
      state.params[c.key] = c.key === 'phase' || c.key.includes('Symbols') || c.key === 'numSymbols'
        ? parseInt(input.value, 10) : parseFloat(input.value);
      if (rebuild()) $('#' + c.id + 'Val').textContent = c.fmt(state.params[c.key]);
    });
  }
  $('#seed').addEventListener('change', () => {
    state.params.seed = parseInt($('#seed').value, 10) >>> 0;
    rebuild();
    syncControls();
  });
}

function labelOf(key) {
  return {
    phase: '接收采样相位', mu: 'LMS 步长 μ', rolloff: '升余弦滚降 β',
    numSymbols: '符号总数', guardSymbols: '滤波启动保护符号', trainSymbols: '训练符号数'
  }[key];
}

function buildTapControls() {
  const host = $('#taps');
  host.innerHTML = state.params.taps.map((t, i) => `
    <div class="control">
      <label>径 ${i + 1}：延迟 ${t.delay} 样本，增益<output id="tap${i}Val"></output></label>
      <input type="range" id="tap${i}" min="-1" max="1" step="0.05" value="${t.gain}">
    </div>`).join('');
  state.params.taps.forEach((_, i) => {
    $('#tap' + i).addEventListener('input', (e) => {
      state.params.taps[i].gain = parseFloat(e.target.value);
      if (rebuild()) $('#tap' + i + 'Val').textContent = state.params.taps[i].gain.toFixed(2);
    });
  });
}

function buildMaterials() {
  const host = $('#materials');
  host.innerHTML = MATERIALS.map((m) => `
    <button class="material" data-id="${m.id}">${m.label}<small>${m.description}</small></button>`).join('');
  host.querySelectorAll('button').forEach((btn) => {
    btn.addEventListener('click', () => loadMaterial(btn.dataset.id));
  });
}

function loadMaterial(id) {
  const m = getMaterial(id);
  state.params = structuredClone(m.params);
  rebuild();
  syncControls();
  document.querySelectorAll('.material').forEach((b) => b.classList.toggle('active', b.dataset.id === id));
  toast('已载入 ' + m.label);
}

function syncControls() {
  for (const c of SLIDERS) {
    const input = $('#' + c.id);
    if (input) {
      input.value = state.params[c.key];
      $('#' + c.id + 'Val').textContent = c.fmt(state.params[c.key]);
    }
  }
  $('#seed').value = state.params.seed;
  $('#seedVal').textContent = state.params.seed;
  state.params.taps.forEach((t, i) => {
    const el = $('#tap' + i);
    if (el) {
      el.value = t.gain;
      $('#tap' + i + 'Val').textContent = t.gain.toFixed(2);
    }
  });
}

// ---------- 步进 / 播放 / 快照 / 存取 ----------
function setCursor(n) {
  const max = state.result.rxWave.length - 1;
  state.cursor = Math.max(0, Math.min(max, n));
  renderAll();
}

function stopPlay() {
  state.playing = false;
  clearInterval(state.timer);
  $('#playBtn').textContent = '▶ 播放';
}

function bindButtons() {
  $('#stepBack').onclick = () => setCursor(state.cursor - 1);
  $('#stepFwd').onclick = () => setCursor(state.cursor + 1);
  $('#symBack').onclick = () => setCursor(state.cursor - 8);
  $('#symFwd').onclick = () => setCursor(state.cursor + 8);
  $('#homeBtn').onclick = () => setCursor(0);
  $('#endBtn').onclick = () => setCursor(state.result.rxWave.length - 1);
  $('#playBtn').onclick = () => {
    if (state.playing) { stopPlay(); return; }
    state.playing = true;
    $('#playBtn').textContent = '⏸ 暂停';
    // 播放时每 tick 前进 4 个样本（逐样本讲解仍可用单步按钮），全程约半分钟
    state.timer = setInterval(() => {
      if (state.cursor >= state.result.rxWave.length - 1) { stopPlay(); return; }
      setCursor(state.cursor + 4);
    }, 100);
  };
  $('#snapBtn').onclick = () => {
    state.snapshot = {
      params: structuredClone(state.result.params),
      result: state.result,
      folds: state.folds
    };
    renderAll();
    toast('快照已冻结，后续调参将以紫色虚线叠加对比');
  };
  $('#snapClear').onclick = () => { state.snapshot = null; renderAll(); };
  $('#exportBtn').onclick = exportParams;
  $('#importBtn').onclick = () => $('#importFile').click();
  $('#importFile').addEventListener('change', importParams);
  $('#saveBtn').onclick = () => {
    localStorage.setItem(STORAGE_KEY, JSON.stringify(state.result.params));
    toast('参数已保存到本机浏览器');
  };
  $('#loadBtn').onclick = () => {
    const raw = localStorage.getItem(STORAGE_KEY);
    if (!raw) { toast('没有已保存的参数'); return; }
    try {
      state.params = JSON.parse(raw);
      rebuild();
      syncControls();
      toast('已读取本机保存的参数');
    } catch { toast('保存的参数已损坏'); }
  };
}

function exportParams() {
  const payload = {
    app: 'eye-diagram-bench',
    version: 1,
    exportedAt: new Date().toISOString(),
    params: state.result.params
  };
  const blob = new Blob([JSON.stringify(payload, null, 2)], { type: 'application/json' });
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = 'eye-bench-params.json';
  a.click();
  URL.revokeObjectURL(a.href);
  toast('参数 JSON 已下载');
}

function importParams(evt) {
  const file = evt.target.files?.[0];
  if (!file) return;
  const reader = new FileReader();
  reader.onload = () => {
    try {
      const data = JSON.parse(reader.result);
      const params = data.params ?? data; // 兼容直接保存 params 的文件
      state.params = params;
      if (rebuild()) { syncControls(); toast('参数已导入并重算'); }
    } catch (err) {
      toast('导入失败：' + err.message);
    }
  };
  reader.readAsText(file);
  evt.target.value = '';
}

function bindLegend() {
  document.querySelectorAll('.legend input[type=checkbox]').forEach((cb) => {
    cb.addEventListener('change', () => {
      state.visible[cb.dataset.region] = cb.checked;
      drawEye($('#eyeCv'), state.folds, state.visible, state.result, state.snapshot?.folds ?? null);
    });
  });
}

function buildLegend() {
  const items = [
    ['startup', '滤波启动（不计误码）'], ['train', '训练段（不计误码）'],
    ['gap', '冻结排空（不计误码）'], ['decision', '正式判决段']
  ];
  $('#eyeLegend').innerHTML = items.map(([id, name]) => `
    <label><input type="checkbox" data-region="${id}" checked>
    <span class="sw block" style="background:${REGION_COLORS[id]}"></span>${name}</label>`).join('');
}

// 点击波形画布可把游标移到最近样本
function bindCanvasClick() {
  $('#waveCv').addEventListener('click', (e) => {
    const rect = e.target.getBoundingClientRect();
    const frac = (e.clientX - rect.left - 46) / (rect.width - 46 - 14);
    const n = Math.round(frac * (state.result.rxWave.length - 1));
    setCursor(n);
  });
}

function init() {
  buildSliders();
  buildTapControls();
  buildMaterials();
  buildLegend();
  bindButtons();
  bindLegend();
  bindCanvasClick();
  const saved = localStorage.getItem(STORAGE_KEY);
  if (saved) {
    try { state.params = JSON.parse(saved); } catch { /* 损坏则用默认 */ }
  }
  rebuild();
  syncControls();
  window.addEventListener('resize', () => renderAll());
}

init();
