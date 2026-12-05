// 应用主控：状态管理、事件绑定、拖动调参、逐级查看、双网络比较、工程保存/重开。
// 所有射频计算都委托给 domain.js；本文件只做 UI 编排。

import { SmithChart } from './smith.js';
import {
  computeChain, locusGamma, loadToState,
  makeSeries, makeShunt, makeLine, equivalentComponent,
} from './domain.js';
import {
  createProject, createNetwork, parseProject,
  saveAuto, loadAuto, downloadProject,
} from './serialize.js';
import { SAMPLES, buildSample } from './samples.js';

const $ = (id) => document.getElementById(id);
const NET_COLORS = ['#e0533d', '#2f6fed', '#1a9e7a', '#b85cc9'];

let project = null;
let chains = [];                 // [{networkId,color,nodes,loci,loadState}]
const revealByNet = new Map();   // networkId -> 已揭示到的节点序号（逐级查看）
let chart;

// ---------- 工具 ----------

const fmt = (n, d = 4) => {
  if (!Number.isFinite(n)) return '—';
  const s = Number(n.toFixed(d));
  return String(s);
};
const fmtCpx = (z, d = 3) => `${fmt(z.re, d)} ${z.im >= 0 ? '+' : '−'} j${fmt(Math.abs(z.im), d)}`;
const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));

function toast(msg, isError = false) {
  const el = $('toast');
  el.textContent = msg;
  el.className = 'toast' + (isError ? ' error' : '');
  el.hidden = false;
  clearTimeout(toast._t);
  toast._t = setTimeout(() => { el.hidden = true; }, 2600);
}

function activeNetwork() {
  return project.networks.find((n) => n.id === project.activeNetworkId) || project.networks[0];
}

// ---------- 重算：每次参数变化都从物理元件重算整条链 ----------

function recompute() {
  chains = project.networks.map((net, idx) => {
    const nodes = computeChain(net, project.load, project.referenceOhms);
    const loci = [];
    for (let i = 0; i < net.elements.length; i++) {
      loci.push(locusGamma(nodes[i].state, net.elements[i], project.referenceOhms));
    }
    if (!revealByNet.has(net.id)) revealByNet.set(net.id, nodes.length - 1);
    revealByNet.set(net.id, clamp(revealByNet.get(net.id), 0, nodes.length - 1));
    return {
      networkId: net.id,
      color: net.color || NET_COLORS[idx % NET_COLORS.length],
      nodes,
      loci,
      loadState: loadToState(net.loadOverride ?? project.load),
      reveal: revealByNet.get(net.id),
    };
  });
}

// ---------- 渲染 ----------

function render() {
  recompute();
  renderHeader();
  renderNetworkTabs();
  renderElementList();
  renderStep();
  renderChart();
  renderReadoutAndTable();
  renderLegend();
  persist();
}

// 拖动调参时的轻量刷新：不重建元件列表 DOM（避免销毁正在捕获指针的手柄），
// 只重算链路并重绘图、读数与表格。
function lightRender() {
  recompute();
  renderChart();
  renderReadoutAndTable();
  persist();
}

function renderHeader() {
  $('zref').value = project.referenceOhms;
  $('freq').value = project.frequencyHz;
  const kind = project.load.kind;
  document.querySelectorAll('input[name="loadKind"]').forEach((r) => { r.checked = r.value === kind; });
  $('finiteLoadRow').style.display = kind === 'finite' ? '' : 'none';
  if (kind === 'finite') {
    $('loadRe').value = project.load.re;
    $('loadIm').value = project.load.im;
    $('loadHint').textContent = '';
  } else {
    $('loadHint').textContent = kind === 'short'
      ? '短路：Z=0、Γ=−1，是单位圆左端点的显式边界。'
      : '开路：Z→∞、Γ=+1，是单位圆右端点的显式边界。';
  }
  $('compareToggle').checked = project.compareMode;
  const note = project.sampleNote;
  $('sampleNote').hidden = !note;
  if (note) $('sampleNote').textContent = note;
}

function renderNetworkTabs() {
  const tabs = $('netTabs');
  tabs.innerHTML = '';
  project.networks.forEach((net, idx) => {
    const b = document.createElement('button');
    b.type = 'button';
    b.className = 'net-tab' + (net.id === project.activeNetworkId ? ' active' : '');
    b.style.background = net.id === project.activeNetworkId ? (net.color || NET_COLORS[idx]) : '';
    b.textContent = net.name;
    b.onclick = () => { project.activeNetworkId = net.id; project.selection.networkId = net.id; render(); };
    tabs.appendChild(b);
  });
  $('btnAddNetwork').disabled = project.networks.length >= 4;
  $('btnRemoveNetwork').disabled = project.networks.length <= 1;
}

function elementTitle(el) {
  if (el.type === 'series') return `串联电抗 jX（${el.reactanceOhms >= 0 ? '感性 +' : '容性 −'}）`;
  if (el.type === 'shunt') return `并联电纳 jB（${el.susceptanceSiemens >= 0 ? '容性 +' : '感性 −'}）`;
  return `无损传输线（Z₀=${fmt(el.z0Ohms)}Ω，θ=${fmt(el.thetaDeg)}°）`;
}

function renderElementList() {
  const net = activeNetwork();
  const list = $('elementList');
  list.innerHTML = '';
  if (!net.elements.length) {
    list.innerHTML = '<li class="hint">还没有元件。用上方按钮添加串联电抗、并联电纳或无损线。</li>';
    $('chainHint').textContent = '';
    return;
  }
  net.elements.forEach((el, i) => {
    const card = document.createElement('li');
    card.className = 'element-card';
    card.style.borderLeftColor = net.color;
    const selNode = project.selection.nodeIndex;
    if (project.selection.networkId === net.id && selNode === i + 1) card.classList.add('selected');

    const head = document.createElement('div');
    head.className = 'ec-head';
    head.innerHTML = `<span class="ec-title"><span class="ec-index">${i + 1}</span> ${elementTitle(el)}</span>
      <span><button class="ec-remove" data-act="up" title="上移">↑</button>
      <button class="ec-remove" data-act="down" title="下移">↓</button>
      <button class="ec-remove" data-act="del" title="删除">✕</button></span>`;
    head.querySelector('[data-act="del"]').onclick = () => removeElement(i);
    head.querySelector('[data-act="up"]').onclick = () => moveElement(i, -1);
    head.querySelector('[data-act="down"]').onclick = () => moveElement(i, 1);
    card.appendChild(head);

    const body = document.createElement('div');
    body.className = 'ec-body';
    if (el.type === 'series') {
      body.appendChild(dragInput(el, 'reactanceOhms', 'Ω', '串联电抗 X', 2, 0.2));
    } else if (el.type === 'shunt') {
      body.appendChild(dragInput(el, 'susceptanceSiemens', 'S', '并联电纳 B', 1e-3, 1e-4));
    } else {
      body.appendChild(dragInput(el, 'z0Ohms', 'Ω', '线 Z₀', 1, 0.1));
      body.appendChild(dragInput(el, 'thetaDeg', '°', '电长度 θ', 1, 0.1));
      const wl = document.createElement('span');
      wl.className = 'ec-unit';
      wl.textContent = `= ${fmt(el.thetaDeg / 360, 4)} λ`;
      body.appendChild(wl);
    }
    card.appendChild(body);

    const eq = equivalentComponent(el, project.frequencyHz);
    if (eq) {
      const e = document.createElement('p');
      e.className = 'ec-equiv';
      const valueText = Number.isFinite(eq.value) ? `${fmtEngineering(eq.value)}${eq.unit}` : '—（参数为 0）';
      e.textContent = `@ ${fmt(project.frequencyHz / 1e9, 6)} GHz 等效：${eq.kind} = ${valueText}`;
      card.appendChild(e);
    }
    card.onclick = (ev) => {
      if (ev.target.tagName === 'INPUT' || ev.target.tagName === 'BUTTON' || ev.target.classList.contains('drag-glyph')) return;
      project.selection = { networkId: net.id, nodeIndex: i + 1 };
      render();
    };
    list.appendChild(card);
  });
  $('chainHint').textContent = `共 ${net.elements.length} 个元件；信号自左向右，从负载逐级变换到输入。`;
}

// 带拖动手柄的数值输入：精确保存原始 Number，拖动与键入都走同一提交。
function dragInput(el, param, unit, label, coarse, fine) {
  const wrap = document.createElement('label');
  wrap.style.flexDirection = 'row';
  wrap.style.alignItems = 'center';
  wrap.style.gap = '0.35rem';
  wrap.style.gridColumn = '1 / -1';
  const glyph = document.createElement('span');
  glyph.className = 'drag-glyph';
  glyph.textContent = '⇔';
  glyph.title = '左右拖动调数值（Shift 微调）';
  const input = document.createElement('input');
  input.type = 'number';
  input.step = 'any';
  input.value = el[param];
  input.setAttribute('aria-label', label);
  input.onchange = () => commitParam(el, param, parseFloat(input.value), input);

  glyph.onpointerdown = (ev) => {
    ev.preventDefault();
    const startX = ev.clientX;
    const startVal = el[param];
    const scale = ev.shiftKey ? fine : coarse;
    glyph.setPointerCapture(ev.pointerId);
    document.body.classList.add('dragging');
    const move = (e) => {
      const next = startVal + (e.clientX - startX) * scale;
      el[param] = next;
      input.value = next;
      lightRender();
    };
    const up = () => {
      glyph.removeEventListener('pointermove', move);
      glyph.removeEventListener('pointerup', up);
      document.body.classList.remove('dragging');
      render(); // 松手后完整刷新（等效元件、逐级滑块等）
    };
    glyph.addEventListener('pointermove', move);
    glyph.addEventListener('pointerup', up);
  };

  wrap.append(glyph, input, Object.assign(document.createElement('span'), { className: 'ec-unit', textContent: unit }));
  return wrap;
}

function commitParam(el, param, value, input) {
  if (!Number.isFinite(value)) {
    toast('请输入有限数值；开路/短路请用负载的显式边界选项。', true);
    input.value = el[param];
    return;
  }
  if (param === 'z0Ohms' && value <= 0) {
    toast('传输线特性阻抗必须为正数。', true);
    input.value = el[param];
    return;
  }
  el[param] = value;
  render();
}

function fmtEngineering(v) {
  const units = [
    [1e9, 'G'], [1e6, 'M'], [1e3, 'k'], [1, ''], [1e-3, 'm'], [1e-6, 'µ'], [1e-9, 'n'], [1e-12, 'p'],
  ];
  for (const [f, p] of units) {
    if (Math.abs(v) >= f || f === 1e-12) return fmt(v / f, 4) + ' ' + p;
  }
  return fmt(v, 4);
}

// ---------- 逐级查看 ----------

function renderStep() {
  const net = activeNetwork();
  const chain = chains.find((c) => c.networkId === net.id);
  const max = chain.nodes.length - 1;
  const cur = clamp(revealByNet.get(net.id) ?? max, 0, max);
  revealByNet.set(net.id, cur);
  const slider = $('stepSlider');
  slider.max = max;
  slider.value = cur;
  $('stepPrev').disabled = cur <= 0;
  $('stepNext').disabled = cur >= max;
  const node = chain.nodes[cur];
  $('stepLabel').textContent = cur === 0
    ? '第 0 级：原始负载，尚未接入任何元件。'
    : `第 ${cur} 级：经过「${elementTitle(node.element)}」之后的状态。`;
}

// ---------- 图 ----------

function renderChart() {
  const visible = project.compareMode
    ? chains
    : chains.filter((c) => c.networkId === project.activeNetworkId);
  const viewChains = visible.map((c) => ({ ...c, reveal: revealByNet.get(c.networkId) }));
  chart.resize();
  chart.render({
    chains: viewChains,
    selection: project.selection,
    reveal: Object.fromEntries(revealByNet),
    showAdmittance: $('gridToggle').checked,
  });
}

function renderLegend() {
  const el = $('legend');
  el.innerHTML = '';
  (project.compareMode ? chains : chains.filter((c) => c.networkId === project.activeNetworkId))
    .forEach((c) => {
      const net = project.networks.find((n) => n.id === c.networkId);
      const s = document.createElement('span');
      s.innerHTML = `<span class="dot" style="background:${c.color}"></span>${net.name}`;
      el.appendChild(s);
    });
}

// ---------- 读数与节点表 ----------

function selectedChainNode() {
  const sel = project.selection;
  const chain = chains.find((c) => c.networkId === sel.networkId) || chains[0];
  const idx = clamp(sel.nodeIndex ?? 0, 0, chain.nodes.length - 1);
  return { chain, node: chain.nodes[idx], idx };
}

function renderReadoutAndTable() {
  const { chain, node, idx } = selectedChainNode();
  const net = project.networks.find((n) => n.id === chain.networkId);
  const r = $('readout');
  const kind = node.state.kind;
  const badge = kind === 'open'
    ? '<span class="badge open">开路边界 Γ=+1</span>'
    : kind === 'short'
      ? '<span class="badge short">短路边界 Γ=−1</span>'
      : '<span class="badge finite">有限阻抗</span>';

  r.innerHTML = `
    <div class="full"><span class="k">网络 / 节点</span><br><span class="v">${net.name} · 第 ${idx} 级</span> ${badge}</div>
    <div><span class="k">物理 Z (Ω)</span><div class="v">${kind === 'finite' ? fmtCpx(node.state.z) : kind === 'open' ? '∞ (开路)' : '0 (短路)'}</div></div>
    <div><span class="k">归一化 z</span><div class="v">${kind === 'finite' ? fmtCpx(node.z.z) : kind === 'open' ? '∞' : '0'}</div></div>
    <div><span class="k">归一化 y = 1/z</span><div class="v">${node.y.kind === 'finite' ? fmtCpx(node.y.y) : '∞'}</div></div>
    <div><span class="k">反射系数 Γ</span><div class="v">${fmtCpx(node.gamma)}</div></div>
    <div><span class="k">|Γ|</span><div class="v">${fmt(node.gammaMag, 5)}</div></div>
    <div><span class="k">∠Γ (°)</span><div class="v">${fmt(node.gammaArgDeg, 3)}</div></div>
    <div class="full"><span class="k">参考阻抗 Zref = ${fmt(project.referenceOhms)} Ω，频率 f = ${fmtEngineering(project.frequencyHz)}Hz</span></div>
  `;

  // 节点表（活动网络全链路）
  const tbody = $('nodeTable').querySelector('tbody');
  tbody.innerHTML = '';
  chain.nodes.forEach((n, i) => {
    const tr = document.createElement('tr');
    if (i === idx && chain.networkId === project.selection.networkId) tr.classList.add('selected');
    const zPhys = n.state.kind === 'finite' ? fmtCpx(n.state.z) : n.state.kind === 'open' ? '∞' : '0';
    const zNorm = n.z.kind === 'finite' ? fmtCpx(n.z.z) : n.z.kind === 'open' ? '∞' : '0';
    const yNorm = n.y.kind === 'finite' ? fmtCpx(n.y.y) : '∞';
    tr.innerHTML = `<td>${i}</td><td>${zPhys}</td><td>${zNorm}</td><td>${yNorm}</td>
      <td>${fmt(n.gammaMag, 4)} / ${fmt(n.gammaArgDeg, 2)}°</td>`;
    tr.onclick = () => { project.selection = { networkId: chain.networkId, nodeIndex: i }; render(); };
    tbody.appendChild(tr);
  });
}

// ---------- 元件增删 / 移动 ----------

function addElement(factory) {
  const net = activeNetwork();
  net.elements.push(factory());
  const max = net.elements.length;
  revealByNet.set(net.id, max);
  project.selection = { networkId: net.id, nodeIndex: max };
  render();
}
function removeElement(i) {
  const net = activeNetwork();
  net.elements.splice(i, 1);
  project.selection.nodeIndex = clamp(project.selection.nodeIndex, 0, net.elements.length);
  render();
}
function moveElement(i, dir) {
  const net = activeNetwork();
  const j = i + dir;
  if (j < 0 || j >= net.elements.length) return;
  [net.elements[i], net.elements[j]] = [net.elements[j], net.elements[i]];
  render();
}

// ---------- 持久化 ----------

let saveTimer = null;
function persist() {
  clearTimeout(saveTimer);
  saveTimer = setTimeout(() => {
    if (saveAuto(project)) $('saveState').textContent = `已自动保存 ${new Date().toLocaleTimeString()}`;
  }, 250);
}

function loadProject(p, message) {
  project = p;
  revealByNet.clear();
  project.networks.forEach((n) => revealByNet.set(n.id, n.elements.length));
  project.selection = project.selection || { networkId: project.activeNetworkId, nodeIndex: 0 };
  render();
  if (message) toast(message);
}

// ---------- 事件绑定 ----------

function bindEvents() {
  $('zref').onchange = (e) => {
    const v = parseFloat(e.target.value);
    if (!(v > 0)) { toast('参考阻抗必须为正数。', true); e.target.value = project.referenceOhms; return; }
    project.referenceOhms = v;
    render(); // 从物理元件重算整条链
  };
  $('freq').onchange = (e) => {
    const v = parseFloat(e.target.value);
    if (!(v > 0)) { toast('频率必须为正数。', true); e.target.value = project.frequencyHz; return; }
    project.frequencyHz = v;
    render();
  };
  document.querySelectorAll('input[name="loadKind"]').forEach((radio) => {
    radio.onchange = () => {
      const kind = radio.value;
      project.load = kind === 'finite' ? { kind, re: 50, im: 0 } : { kind };
      project.selection.nodeIndex = 0;
      render();
    };
  });
  $('loadRe').onchange = (e) => { project.load.re = parseFloat(e.target.value) || 0; render(); };
  $('loadIm').onchange = (e) => { project.load.im = parseFloat(e.target.value) || 0; render(); };

  $('addSeries').onclick = () => addElement(() => makeSeries(25));
  $('addShunt').onclick = () => addElement(() => makeShunt(0.005));
  $('addLine').onclick = () => addElement(() => makeLine(project.referenceOhms, 45));

  $('btnAddNetwork').onclick = () => {
    const idx = project.networks.length;
    const net = createNetwork(`网络 ${String.fromCharCode(65 + idx)}`, NET_COLORS[idx % NET_COLORS.length]);
    project.networks.push(net);
    project.compareMode = true;
    project.activeNetworkId = net.id;
    revealByNet.set(net.id, 0);
    render();
  };
  $('btnRemoveNetwork').onclick = () => {
    if (project.networks.length <= 1) return;
    const id = activeNetwork().id;
    project.networks = project.networks.filter((n) => n.id !== id);
    revealByNet.delete(id);
    project.activeNetworkId = project.networks[0].id;
    project.compareMode = project.networks.length > 1 && project.compareMode;
    project.selection = { networkId: project.activeNetworkId, nodeIndex: 0 };
    render();
  };
  $('compareToggle').onchange = (e) => { project.compareMode = e.target.checked; render(); };
  $('gridToggle').onchange = () => renderChart();

  $('stepSlider').oninput = (e) => {
    revealByNet.set(activeNetwork().id, parseInt(e.target.value, 10));
    render();
  };
  $('stepPrev').onclick = () => {
    const id = activeNetwork().id;
    revealByNet.set(id, Math.max(0, revealByNet.get(id) - 1));
    render();
  };
  $('stepNext').onclick = () => {
    const id = activeNetwork().id;
    revealByNet.set(id, revealByNet.get(id) + 1);
    render();
  };

  // 画布点选节点
  const canvas = $('chart');
  canvas.onpointerdown = (ev) => {
    const rect = canvas.getBoundingClientRect();
    const visible = project.compareMode ? chains : chains.filter((c) => c.networkId === project.activeNetworkId);
    const hit = chart.hitTest(visible, ev.clientX - rect.left, ev.clientY - rect.top);
    if (hit) {
      project.activeNetworkId = hit.networkId;
      project.selection = hit;
      render();
    }
  };

  // 样例
  const sel = $('sampleSelect');
  SAMPLES.forEach((s) => {
    const o = document.createElement('option');
    o.value = s.id;
    o.textContent = s.title;
    sel.appendChild(o);
  });
  sel.onchange = () => {
    if (!sel.value) return;
    try {
      loadProject(buildSample(sel.value), `已载入样例：${sel.options[sel.selectedIndex].textContent}`);
    } catch (err) {
      toast(err.message, true);
    }
    sel.value = '';
  };

  // 工程文件
  $('btnNew').onclick = () => loadProject(createProject(), '已新建空白工程');
  $('btnSave').onclick = () => { downloadProject(project); toast('工程 JSON 已下载，可用“打开工程”继续修改。'); };
  $('btnOpen').onclick = () => $('fileInput').click();
  $('fileInput').onchange = async (e) => {
    const file = e.target.files[0];
    if (!file) return;
    try {
      const text = await file.text();
      loadProject(parseProject(text), `已打开工程：${file.name}`);
    } catch (err) {
      toast(err.message, true);
    }
    e.target.value = '';
  };

  window.addEventListener('resize', renderChart);
}

// ---------- 启动 ----------

function init() {
  chart = new SmithChart($('chart'));
  bindEvents();
  const restored = loadAuto();
  if (restored) {
    project = restored;
    project.networks.forEach((n) => revealByNet.set(n.id, n.elements.length));
    render();
    toast('已恢复上次自动保存的工程。');
  } else {
    loadProject(createProject(), '');
  }
  // 观察容器尺寸，保证 Canvas 位图与 CSS 尺寸一致。
  new ResizeObserver(() => renderChart()).observe($('chart').parentElement);
}

init();
