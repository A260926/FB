// 自动微分教学台前端控制器：原生 JS + SVG，无框架、无外部依赖。
// 负责：节点库拖放、SVG 图编辑与高亮、单步播放、讲解/伴随表/版本/差分四个面板、
// 本机保存恢复与 JSON 导入导出。领域逻辑全部在 src/ad.js、src/studio.js 中。

import {
  NODE_TYPES,
  PALETTE_TYPES,
  NODE_W,
  NODE_H,
  getNode,
  getEdge,
  edgePath,
  outputPortPos,
} from './model.js';
import { fmt, TIE_POLICIES, DIFF_H, diffCheckAll } from './ad.js';
import { PRESETS, getPreset } from './presets.js';
import { Studio } from './studio.js';
import { saveStudio, loadSavedData, restoreStudio, exportStudioFile, importStudioText } from './store.js';
import { renderExplain, renderAdjTable, currentStep, esc, policyName } from './explain.js';

const $ = (id) => document.getElementById(id);
const SVG_NS = 'http://www.w3.org/2000/svg';

// ---- 全局 UI 状态 ----
let studio;
try {
  studio = restoreStudio() ?? new Studio();
} catch (err) {
  console.warn('恢复本机存档失败，使用初始材料：', err);
  studio = new Studio();
}
let selected = null; // { kind:'node'|'edge', id }
let activeTab = 'explain';
let autoplayTimer = null;
const diffCache = new Map(); // runId -> DiffRow[]
let toastTimer = null;
let connectDrag = null; // { fromId, x, y }
let nodeDrag = null;   // { id, startX, startY, origX, origY, moved }
let persistTimer = null;

const svg = $('canvas');

// ---------- 小工具 ----------
function toast(message, ms = 2600) {
  const t = $('toast');
  t.textContent = message;
  t.classList.add('show');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => t.classList.remove('show'), ms);
}

function svgEl(tag, attrs = {}) {
  const el = document.createElementNS(SVG_NS, tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (v === null || v === undefined) continue;
    el.setAttribute(k, String(v));
  }
  return el;
}

function toSvg(e) {
  const pt = svg.createSVGPoint();
  pt.x = e.clientX;
  pt.y = e.clientY;
  const ctm = svg.getScreenCTM();
  if (!ctm) return { x: 0, y: 0 };
  const p = pt.matrixTransform(ctm.inverse());
  return { x: p.x, y: p.y };
}

function clamp(v, lo, hi) {
  return Math.max(lo, Math.min(hi, v));
}

function schedulePersist() {
  clearTimeout(persistTimer);
  persistTimer = setTimeout(() => {
    try { saveStudio(studio); } catch (err) { console.warn('自动保存失败', err); }
  }, 500);
}

function persistNow() {
  try {
    saveStudio(studio);
    return true;
  } catch (err) {
    console.warn(err);
    toast('保存失败：浏览器本地存储不可用');
    return false;
  }
}

// 任何语义改版后的统一刷新
function afterChange(message) {
  stopAuto();
  diffCache.clear();
  renderAll();
  schedulePersist();
  if (message) toast(message);
}

// ---------- 节点库 ----------
function buildPalette() {
  const pal = $('palette');
  pal.innerHTML = '';
  for (const type of PALETTE_TYPES) {
    const meta = NODE_TYPES[type];
    const btn = document.createElement('button');
    btn.className = 'palette-item';
    btn.draggable = true;
    btn.dataset.nodeType = type;
    btn.title = `${meta.name}：${meta.desc}（可拖到画布）`;
    btn.innerHTML = `
      <span class="palette-glyph" style="background:${meta.color};font-size:${type === 'max' ? 12 : 15}px">${esc(meta.glyph)}</span>
      <span><span class="p-name">${esc(meta.name)}</span><br><span class="p-sym">${esc(meta.desc)}</span></span>`;
    btn.addEventListener('dragstart', (e) => {
      e.dataTransfer.setData('application/x-ad-node-type', type);
      e.dataTransfer.setData('text/plain', `ad-node:${type}`); // 兼容性回退
      e.dataTransfer.effectAllowed = 'copy';
    });
    btn.addEventListener('click', () => {
      const n = studio.graph.nodes.length;
      const pos = { x: 150 + ((n * 47) % 460), y: 110 + ((n * 61) % 360) };
      addNodeAt(type, pos.x, pos.y);
    });
    pal.appendChild(btn);
  }
}

function addNodeAt(type, x, y) {
  const { node } = studio.addNodeOfType(type, {
    x: Math.round(clamp(x, 8, 1180 - NODE_W - 8)),
    y: Math.round(clamp(y, 8, 720 - NODE_H - 8)),
  });
  selected = { kind: 'node', id: node.id };
  afterChange(`已添加「${NODE_TYPES[type].name}」节点并生成新版本运行`);
}

// ---------- SVG 画布渲染 ----------
function displayContext() {
  const run = studio.displayRun;
  const graph = studio.isViewingOld ? run.graph : studio.graph;
  const cursor = studio.cursorOf(run);
  const cur = currentStep(run, cursor);
  return { run, graph, cursor, cur };
}

function renderCanvas() {
  const { run, graph, cur } = displayContext();
  const edgeLayer = $('edgeLayer');
  const nodeLayer = $('nodeLayer');
  edgeLayer.innerHTML = '';
  nodeLayer.innerHTML = '';

  const hlNodes = new Set(cur?.step.hl.nodes ?? []);
  const hlEdges = new Set(cur?.step.hl.edges ?? []);
  const activeNodeId = cur?.step.nodeId ?? null;
  const viewingOld = studio.isViewingOld;

  // 边
  for (const e of graph.edges) {
    const geo = edgePath(graph, e);
    if (!geo) continue;
    const isSelected = selected?.kind === 'edge' && selected.id === e.id;
    const isHl = hlEdges.has(e.id);
    const g = svgEl('g', {
      class: `edge-g${isSelected ? ' selected' : ''}${isHl ? ' hl-edge' : ''}${viewingOld && run.superseded ? ' stale-edge' : ''}`,
      'data-edge-g': e.id,
    });
    const marker = isHl ? 'url(#arrowBlue)' : isSelected ? 'url(#arrowAmber)' : 'url(#arrowGray)';
    const path = svgEl('path', { class: 'edge-path', d: geo.d, 'marker-end': marker });
    const hit = svgEl('path', { class: 'edge-hit', d: geo.d, 'data-edge-id': e.id });
    g.appendChild(path);
    g.appendChild(hit);
    edgeLayer.appendChild(g);
  }

  // 临时连线
  renderTempEdge();

  // 节点
  for (const n of graph.nodes) {
    const meta = NODE_TYPES[n.type];
    const isSelected = selected?.kind === 'node' && selected.id === n.id;
    const classes = ['node-g'];
    if (isSelected) classes.push('selected');
    if (activeNodeId === n.id) classes.push('hl-active');
    else if (hlNodes.has(n.id)) classes.push('hl-involved');

    const g = svgEl('g', { class: classes.join(' '), transform: `translate(${n.x},${n.y})`, 'data-node-id': n.id });

    g.appendChild(svgEl('rect', {
      class: 'node-rect', x: 0, y: 0, width: NODE_W, height: NODE_H, rx: 13,
      fill: meta.tint, stroke: meta.color,
    }));

    // 左侧符号块
    g.appendChild(svgEl('rect', { x: 10, y: 15, width: 46, height: 42, rx: 11, fill: meta.color }));
    const glyph = svgEl('text', {
      x: 33, y: 43, 'text-anchor': 'middle', fill: '#ffffff',
      'font-size': n.type === 'max' ? 14 : n.type === 'exp' || n.type === 'square' ? 19 : 22,
      'font-weight': 800, 'font-family': 'var(--mono)',
    });
    glyph.textContent = meta.glyph;
    g.appendChild(glyph);

    const label = svgEl('text', { x: 66, y: 30, class: 'node-label' });
    label.textContent = n.label || meta.name;
    g.appendChild(label);

    const value = run.values[n.id];
    const vtext = svgEl('text', { x: 66, y: 52, class: 'node-value' });
    vtext.textContent = `${n.type === 'input' ? 'v = ' : '= '}${fmt(value)}`;
    g.appendChild(vtext);

    // 输出权重徽章
    const out = graph.outputs.find((o) => o.id === n.id);
    if (out) {
      const badge = svgEl('g', { transform: `translate(${NODE_W - 62},-12)` });
      badge.appendChild(svgEl('rect', { width: 62, height: 21, rx: 10.5, fill: '#dc2626' }));
      const bt = svgEl('text', {
        x: 31, y: 15, 'text-anchor': 'middle', fill: '#fff',
        'font-size': 11.5, 'font-weight': 800, 'font-family': 'var(--mono)',
      });
      bt.textContent = `w=${fmt(out.weight)}`;
      badge.appendChild(bt);
      g.appendChild(badge);
    }

    // max 折点警示角标
    if (run.tieEvents.some((t) => t.nodeId === n.id)) {
      const warn = svgEl('g', { transform: 'translate(12,-8)' });
      warn.appendChild(svgEl('circle', { cx: 0, cy: 0, r: 9.5, fill: '#dc2626', stroke: '#fff', 'stroke-width': 2 }));
      const wt = svgEl('text', { x: 0, y: 4, 'text-anchor': 'middle', fill: '#fff', 'font-size': 13, 'font-weight': 900 });
      wt.textContent = '!';
      warn.appendChild(wt);
      g.appendChild(warn);
    }

    // 输入端口（arity>0）
    if (meta.arity > 0) {
      for (let slot = 0; slot < meta.arity; slot += 1) {
        const y = NODE_H / 2 + (meta.arity === 2 ? (slot === 0 ? -15 : 15) : 0);
        g.appendChild(svgEl('circle', { class: 'port-circle', cx: 0, cy: y, r: 6, stroke: meta.color }));
        g.appendChild(svgEl('circle', {
          class: 'port-hit port-in-hit', cx: 0, cy: y, r: 15,
          'data-to': n.id, 'data-slot': slot,
        }));
      }
    }

    // 输出端口（所有节点都有）
    g.appendChild(svgEl('circle', {
      class: 'port-circle', cx: NODE_W, cy: NODE_H / 2, r: 6.5,
      fill: meta.color, stroke: '#ffffff', 'stroke-width': 2,
    }));
    g.appendChild(svgEl('circle', {
      class: 'port-hit port-out-hit', cx: NODE_W, cy: NODE_H / 2, r: 16,
      'data-from': n.id,
    }));

    nodeLayer.appendChild(g);
  }
}

function renderTempEdge() {
  const layer = $('tempLayer');
  if (!connectDrag) { layer.innerHTML = ''; return; }
  const from = getNode(studio.graph, connectDrag.fromId);
  if (!from) { layer.innerHTML = ''; return; }
  const p1 = outputPortPos(from);
  const d = `M ${p1.x} ${p1.y} C ${p1.x + 70} ${p1.y}, ${connectDrag.x - 70} ${connectDrag.y}, ${connectDrag.x} ${connectDrag.y}`;
  layer.innerHTML = `<path class="temp-edge" d="${d}"></path>`;
}

// ---------- 画布指针交互（事件委托 + window 拖拽） ----------
svg.addEventListener('pointerdown', (e) => {
  if (e.button !== 0) return;
  const target = e.target;
  const outHit = target.closest ? target.closest('.port-out-hit') : null;
  const edgeHit = target.closest ? target.closest('.edge-hit') : null;
  const nodeG = target.closest ? target.closest('.node-g') : null;

  if (outHit && !studio.isViewingOld) {
    e.preventDefault();
    const p = toSvg(e);
    connectDrag = { fromId: outHit.dataset.from, x: p.x, y: p.y };
    renderTempEdge();
    return;
  }
  if (edgeHit) {
    selected = { kind: 'edge', id: edgeHit.dataset.edgeId };
    renderAll();
    return;
  }
  if (nodeG) {
    const id = nodeG.dataset.nodeId;
    selected = { kind: 'node', id };
    renderCanvas();
    renderInspector();
    if (!studio.isViewingOld) {
      const n = getNode(studio.graph, id);
      const p = toSvg(e);
      nodeDrag = { id, startX: p.x, startY: p.y, origX: n.x, origY: n.y, moved: false };
    }
    return;
  }
  selected = null;
  renderAll();
});

window.addEventListener('pointermove', (e) => {
  if (connectDrag) {
    const p = toSvg(e);
    connectDrag.x = p.x;
    connectDrag.y = p.y;
    renderTempEdge();
  }
  if (nodeDrag) {
    const p = toSvg(e);
    const dx = p.x - nodeDrag.startX;
    const dy = p.y - nodeDrag.startY;
    if (Math.hypot(dx, dy) > 4) nodeDrag.moved = true;
    const n = getNode(studio.graph, nodeDrag.id);
    if (n) {
      studio.moveNodeLayout(
        nodeDrag.id,
        Math.round(clamp(nodeDrag.origX + dx, -30, 1180 - NODE_W + 30)),
        Math.round(clamp(nodeDrag.origY + dy, -30, 720 - NODE_H + 30)),
      );
      renderCanvas();
    }
  }
});

window.addEventListener('pointerup', (e) => {
  if (connectDrag) {
    const drag = connectDrag;
    connectDrag = null;
    const upEl = document.elementFromPoint(e.clientX, e.clientY);
    const inHit = upEl?.closest ? upEl.closest('.port-in-hit') : null;
    if (inHit) {
      try {
        const { connection, replaced } = studio.connect(drag.fromId, inHit.dataset.to, Number(inHit.dataset.slot));
        selected = { kind: 'edge', id: connection.edge.id };
        afterChange(replaced ? '该输入口原有连线已替换，新版本已重算' : '连线已建立，旧带子已归档，新版本已重算');
      } catch (err) {
        renderCanvas();
        toast(err.message);
      }
    } else {
      renderTempEdge();
      renderCanvas();
    }
    return;
  }
  if (nodeDrag) {
    const wasMoved = nodeDrag.moved;
    nodeDrag = null;
    if (wasMoved) schedulePersist();
  }
});

// 节点库 HTML5 拖放
svg.addEventListener('dragover', (e) => {
  const types = [...(e.dataTransfer?.types ?? [])];
  if (types.includes('application/x-ad-node-type')) {
    e.preventDefault();
    e.dataTransfer.dropEffect = 'copy';
  }
});
svg.addEventListener('drop', (e) => {
  let type = e.dataTransfer?.getData('application/x-ad-node-type');
  if (!type) {
    const text = e.dataTransfer?.getData('text/plain') ?? '';
    type = text.startsWith('ad-node:') ? text.slice('ad-node:'.length) : '';
  }
  if (!type || !NODE_TYPES[type]) return;
  e.preventDefault();
  const p = toSvg(e);
  addNodeAt(type, p.x - NODE_W / 2, p.y - NODE_H / 2);
});

// 键盘：Delete 删除、方向键单步
window.addEventListener('keydown', (e) => {
  const tag = (e.target.tagName || '').toLowerCase();
  const typing = tag === 'input' || tag === 'textarea' || tag === 'select' || e.target.isContentEditable;
  if ((e.key === 'Delete' || e.key === 'Backspace') && !typing) {
    if (selected) { e.preventDefault(); deleteSelected(); }
    return;
  }
  if (e.key === 'Escape' && !typing) {
    if (studio.isViewingOld) { studio.backToCurrent(); afterChange(); }
    else { selected = null; renderAll(); }
    return;
  }
  if ((e.key === 'ArrowRight' || e.key === 'ArrowLeft') && !typing && tag !== 'button') {
    e.preventDefault();
    if (e.key === 'ArrowRight') stepForward();
    else stepBack();
  }
});

function deleteSelected() {
  if (!selected) return;
  if (selected.kind === 'node') {
    studio.deleteNode(selected.id);
    toast('节点及其连线已删除；旧运行保留为对照');
  } else {
    studio.deleteEdge(selected.id);
    toast('连线已删除；旧运行保留为对照');
  }
  selected = null;
  afterChange();
}

// ---------- 左侧检查器 ----------
function renderInspector() {
  const box = $('inspector');
  if (!selected) {
    box.innerHTML = `<div class="empty">未选中任何对象。<br>点击画布上的<b>节点</b>可修改名称、输入数值、输出权重；点击<b>连线</b>可查看两端并删除。</div>`;
    return;
  }

  // 浏览历史运行时，画布展示的是不可变快照：检查器只读，并提供返回/恢复入口。
  if (studio.isViewingOld) {
    const run = studio.displayRun;
    const oldGraph = run.graph;
    const backBtn = () => {
      const b = $('inspBack');
      if (b) b.addEventListener('click', () => { studio.backToCurrent(); afterChange(); });
    };
    if (selected.kind === 'edge') {
      const edge = getEdge(oldGraph, selected.id);
      if (!edge) {
        box.innerHTML = `<div class="empty">该连线在运行 #${run.seq} 的图版本中不存在。</div><button class="btn brand block" id="inspBack">返回当前版图</button>`;
        backBtn();
        return;
      }
      const from = getNode(oldGraph, edge.from);
      const to = getNode(oldGraph, edge.to);
      box.innerHTML = `
        <div class="warn-box domain" style="margin-bottom:8px">只读对照：正在查看运行 #${run.seq} 的快照</div>
        <div class="node-kind-badge" style="background:#f1f5f9;color:#475569">有向边</div>
        <div class="explain-line" style="margin-bottom:10px">
          <b>${esc(from?.label ?? edge.from)}</b> → <b>${esc(to?.label ?? edge.to)}</b><br>
          接入「${esc(to?.label ?? edge.to)}」的第 <b>${edge.slot + 1}</b> 个输入端口
        </div>
        <button class="btn brand block" id="inspBack">返回当前版图</button>`;
      backBtn();
      return;
    }
    const n = getNode(oldGraph, selected.id);
    if (!n) {
      box.innerHTML = `<div class="empty">该节点在运行 #${run.seq} 的图版本中不存在（可能在后续版本被删除）。</div>
        <button class="btn brand block" id="inspBack">返回当前版图</button>`;
      backBtn();
      return;
    }
    const meta = NODE_TYPES[n.type];
    const out = oldGraph.outputs.find((o) => o.id === n.id);
    const isTie = run.tieEvents.some((t) => t.nodeId === n.id);
    box.innerHTML = `
      <div class="warn-box domain" style="margin-bottom:8px">只读对照：运行 #${run.seq} 的图快照（编辑请返回当前版图）</div>
      <span class="node-kind-badge" style="background:${meta.tint};color:${meta.color}">${esc(meta.name)}</span>
      <div class="explain-line" style="margin:6px 0">名称：<b>${esc(n.label || meta.name)}</b>${n.constant ? '（常数）' : ''}</div>
      ${n.type === 'input' ? `<div class="explain-line" style="margin:6px 0">输入数值：<b class="formula" style="display:inline-block;padding:2px 8px">${fmt(n.value)}</b></div>` : ''}
      <div class="explain-line" style="margin:6px 0">前向值 v = <b style="font-family:var(--mono)">${fmt(run.values[n.id])}</b></div>
      <div class="explain-line" style="margin:6px 0">伴随 ∂L/∂${esc(n.label || meta.name)} = <b style="color:var(--brand);font-family:var(--mono)">${fmt(run.adjoints[n.id] ?? 0)}</b></div>
      ${out ? `<div class="explain-line" style="margin:6px 0">输出权重 w = <b>${fmt(out.weight)}</b></div>` : ''}
      ${isTie ? '<div class="warn-box nondiff" style="margin:8px 0">该节点是 max 折点：不可导，左右分支见「数值讲解」。</div>' : ''}
      <button class="btn brand block" id="inspBack">返回当前版图</button>
      <button class="btn block" id="inspRestore" style="margin-top:6px">以此版本继续编辑（恢复为新当前版）</button>`;
    backBtn();
    $('inspRestore').addEventListener('click', () => {
      studio.restoreRunAsGraph(run.id);
      selected = null;
      afterChange(`已把运行 #${run.seq} 的图恢复为当前版本并重新计算`);
    });
    return;
  }

  if (selected.kind === 'edge') {
    const edge = getEdge(studio.graph, selected.id);
    if (!edge) { selected = null; renderInspector(); return; }
    const from = getNode(studio.graph, edge.from);
    const to = getNode(studio.graph, edge.to);
    box.innerHTML = `
      <div class="node-kind-badge" style="background:#f1f5f9;color:#475569">有向边</div>
      <div class="explain-line" style="margin-bottom:10px">
        <b>${esc(from?.label ?? edge.from)}</b> → <b>${esc(to?.label ?? edge.to)}</b><br>
        接入「${esc(to?.label ?? edge.to)}」的第 <b>${edge.slot + 1}</b> 个输入端口
      </div>
      <button class="btn danger block" id="inspDeleteEdge">删除这条连线（Delete）</button>`;
    $('inspDeleteEdge').addEventListener('click', deleteSelected);
    return;
  }

  const n = getNode(studio.graph, selected.id);
  if (!n) { selected = null; renderInspector(); return; }
  const meta = NODE_TYPES[n.type];
  const out = studio.graph.outputs.find((o) => o.id === n.id);
  const activeVal = studio.activeRun?.values[n.id];

  box.innerHTML = `
    <span class="node-kind-badge" style="background:${meta.tint};color:${meta.color}">${esc(meta.name)} · ${esc(meta.desc)}</span>
    <div class="field">
      <label for="inspLabel">节点名称 / 公式符号</label>
      <input type="text" id="inspLabel" value="${esc(n.label)}" maxlength="24" placeholder="例如 u、f、y₁">
    </div>
    ${n.type === 'input' ? `
      <div class="field">
        <label for="inspValue">标量数值（当前前向值 v = ${fmt(activeVal)}）</label>
        <input type="number" id="inspValue" step="any" value="${n.value}">
      </div>
      <label class="check-row"><input type="checkbox" id="inspConst" ${n.constant ? 'checked' : ''}> 标记为常数（差分批量校验默认跳过，如 max(x,0) 中的 0）</label>
    ` : ''}
    <label class="check-row"><input type="checkbox" id="inspOutput" ${out ? 'checked' : ''}> 设为输出节点（参与 L = Σ w·y）</label>
    ${out ? `
      <div class="field">
        <label for="inspWeight">输出权重 w（反传种子）</label>
        <input type="number" id="inspWeight" step="any" value="${out.weight}">
      </div>` : ''}
    <button class="btn danger block" id="inspDelete">删除该节点（Delete）</button>`;

  const labelInput = $('inspLabel');
  labelInput.addEventListener('change', () => {
    studio.changeLabel(n.id, labelInput.value.trim() || meta.name);
    afterChange();
  });

  if (n.type === 'input') {
    const valueInput = $('inspValue');
    const commitValue = () => {
      const v = Number(valueInput.value);
      if (!Number.isFinite(v)) { toast('请输入有限数值'); renderInspector(); return; }
      if (v === n.value) return;
      studio.changeInputValue(n.id, v);
      afterChange(`输入「${n.label}」改为 ${fmt(v)}：旧带子已在暂停处失效，新版重算`);
    };
    valueInput.addEventListener('change', commitValue);
    valueInput.addEventListener('keydown', (e) => { if (e.key === 'Enter') valueInput.blur(); });
    $('inspConst').addEventListener('change', (e) => {
      studio.changeConstant(n.id, e.target.checked);
      afterChange();
    });
  }

  $('inspOutput').addEventListener('change', (e) => {
    const wInput = $('inspWeight');
    const w = wInput ? Number(wInput.value) : 1;
    studio.setOutput(n.id, e.target.checked, Number.isFinite(w) ? w : 1);
    afterChange(e.target.checked ? '已设为输出：权重作为反传种子' : '已取消输出标记');
  });
  const wInput = $('inspWeight');
  if (wInput) {
    wInput.addEventListener('change', () => {
      const w = Number(wInput.value);
      if (!Number.isFinite(w)) { toast('权重必须是有限数值'); renderInspector(); return; }
      studio.changeOutputWeight(n.id, w);
      afterChange('输出权重已修改：按新的向量雅可比积重算');
    });
    wInput.addEventListener('keydown', (e) => { if (e.key === 'Enter') wInput.blur(); });
  }
  $('inspDelete').addEventListener('click', deleteSelected);
}

// ---------- 输出权重列表 ----------
function renderOutputs() {
  const list = $('outputList');
  const outs = studio.graph.outputs;
  if (!outs.length) {
    list.innerHTML = `<p class="hint" style="margin:0">还没有输出。选中任意节点，勾选「设为输出」，即可指定一个或多个输出并分别给权重。</p>`;
    return;
  }
  list.innerHTML = outs.map((o) => {
    const n = getNode(studio.graph, o.id);
    const v = studio.activeRun?.values[o.id];
    const color = NODE_TYPES[n?.type]?.color ?? '#0f172a';
    return `
      <div class="output-row">
        <span class="o-tag" style="color:${color}">${esc(n?.label ?? o.id)}</span>
        <span style="font-size:11px;color:var(--ink-3)">w</span>
        <input type="number" data-weight-for="${o.id}" step="any" value="${o.weight}" aria-label="输出权重">
        <span class="o-val">y=${fmt(v)}</span>
        <button class="icon-btn" data-remove-output="${o.id}" title="取消输出">✕</button>
      </div>`;
  }).join('');
  list.querySelectorAll('input[data-weight-for]').forEach((inp) => {
    inp.addEventListener('change', () => {
      const w = Number(inp.value);
      if (!Number.isFinite(w)) { toast('权重必须是数值'); renderOutputs(); return; }
      studio.changeOutputWeight(inp.dataset.weightFor, w);
      afterChange('输出权重已修改：按新的加权目标重算');
    });
  });
  list.querySelectorAll('[data-remove-output]').forEach((btn) => {
    btn.addEventListener('click', () => {
      studio.setOutput(btn.dataset.removeOutput, false);
      afterChange('已取消该输出');
    });
  });
}

// ---------- 播放控制 ----------
function canStep() {
  const run = studio.displayRun;
  const c = studio.cursorOf(run);
  const cap = studio.invalidCap(run);
  if (c.pos < run.fsteps.length && c.pos < cap.f) return true;
  if (c.bpos < run.bsteps.length && c.bpos < cap.b) return true;
  return false;
}

function stepForward() {
  const run = studio.displayRun;
  const c = studio.cursorOf(run);
  const cap = studio.invalidCap(run);
  let moved = false;
  if (c.pos < run.fsteps.length && c.pos < cap.f) {
    c.pos += 1;
    moved = true;
  } else if (c.bpos < run.bsteps.length && c.bpos < cap.b) {
    c.bpos += 1;
    moved = true;
  }
  if (!moved) {
    stopAuto();
    renderAll();
    toast(run.superseded ? '旧带子的后续步骤已失效；请在“运行版本”查看对照或返回当前版' : '已经走到本运行的最后一步');
    return;
  }
  studio.setCursor(run, c);
  renderAll();
}

function stepBack() {
  const run = studio.displayRun;
  const c = studio.cursorOf(run);
  if (c.bpos > 0) c.bpos -= 1;
  else if (c.pos > 0) c.pos -= 1;
  studio.setCursor(run, c);
  renderAll();
}

function resetPlayback() {
  stopAuto();
  const run = studio.displayRun;
  studio.setCursor(run, { pos: 0, bpos: 0 });
  renderAll();
}

function startAuto() {
  if (autoplayTimer) return;
  autoplayTimer = setInterval(() => {
    if (!canStep()) { stopAuto(); renderAll(); return; }
    stepForward();
  }, 900);
  $('playBtn').textContent = '⏸ 暂停';
}

function stopAuto() {
  if (autoplayTimer) { clearInterval(autoplayTimer); autoplayTimer = null; }
  const btn = $('playBtn');
  if (btn) btn.textContent = '自动播放';
}

function toggleAuto() {
  if (autoplayTimer) stopAuto();
  else {
    if (!canStep()) { toast('已到有效步骤末尾，请先重置'); return; }
    startAuto();
    stepForward();
  }
}

// ---------- 工具条 / 时间条 ----------
function renderToolbar() {
  const banner = $('runBanner');
  if (studio.isViewingOld) {
    const run = studio.displayRun;
    banner.className = 'run-banner view-old';
    banner.innerHTML = `正在查看历史运行 <b>#${run.seq}</b>（${esc(run.reason || '运行')}）的图快照，画布为只读。
      <button class="btn sm brand mini-btn" id="backCurrentBtn">返回当前版图</button>
      <button class="btn sm mini-btn" id="restoreRunBtn">以此版本继续编辑</button>`;
    $('backCurrentBtn').addEventListener('click', () => { studio.backToCurrent(); afterChange(); });
    $('restoreRunBtn').addEventListener('click', () => {
      studio.restoreRunAsGraph(run.id);
      selected = null;
      afterChange(`已把运行 #${run.seq} 的图恢复为当前版本并重新计算`);
    });
  } else {
    const run = studio.activeRun;
    const prev = run?.supersedes ? studio.runs.find((r) => r.id === run.supersedes) : null;
    if (prev) {
      banner.className = 'run-banner stale';
      const desc = prev.invalidAt
        ? (prev.invalidAt.phase === 'backward' ? `反传第 ${prev.invalidAt.at} 步之后` : `前向第 ${prev.invalidAt.at} 步之后`)
        : '尚未播放即被替换';
      banner.innerHTML = `新版运行 <b>#${run.seq}</b> 已从当前图重算；旧运行 <b>#${prev.seq}</b> 在${desc}的后续步骤已失效，旧计算完整保留作对照。
        <button class="btn sm mini-btn" id="gotoVersionsBtn">查看版本对照</button>`;
      $('gotoVersionsBtn').addEventListener('click', () => switchTab('versions'));
    } else {
      banner.className = 'run-banner';
      banner.textContent = `当前运行 #${run.seq} · ${run.reason || '当前图'} · ${run.graph.nodes.length} 节点 / ${run.graph.edges.length} 边 / ${run.graph.outputs.length} 输出 · L=${fmt(run.L)}`;
    }
  }

  const run = studio.displayRun;
  const c = studio.cursorOf(run);
  $('stepLabel').textContent = c.bpos > 0
    ? `反向 ${c.bpos}/${run.bsteps.length}`
    : c.pos > 0 ? `前向 ${c.pos}/${run.fsteps.length}` : `就绪 · 共 ${run.fsteps.length + run.bsteps.length} 步`;
  $('prevBtn').disabled = c.pos === 0 && c.bpos === 0;
  $('stepBtn').disabled = !canStep();
  $('playBtn').textContent = autoplayTimer ? '⏸ 暂停' : '自动播放';
}

function renderTimeline() {
  const box = $('timeline');
  const run = studio.displayRun;
  const c = studio.cursorOf(run);
  const cap = studio.invalidCap(run);
  const cur = currentStep(run, c);

  const chipClass = (phase, i) => {
    const isCur = cur?.phase === phase && cur.index === i;
    const revealed = phase === 'forward' ? c.pos > i : c.bpos > i;
    return `chip ${phase === 'forward' ? 'f-chip' : 'b-chip'}${isCur ? ' current' : revealed ? ' done' : ''}`;
  };

  let html = run.fsteps.map((s, i) => {
    const invalid = i >= cap.f;
    return `<button type="button" class="${chipClass('forward', i)}${invalid ? ' invalid' : ''}"
      ${invalid ? `data-invalid-f="${i}"` : `data-jump-f="${i}"`}
      title="前向第 ${i + 1} 步：${esc(s.tag)}">F${i + 1} ${esc(s.tag)}</button>`;
  }).join('');
  html += `<span class="chip-sep">反传 ↓</span>`;
  html += run.bsteps.map((s, i) => {
    const invalid = i >= cap.b;
    return `<button type="button" class="${chipClass('backward', i)}${invalid ? ' invalid' : ''}"
      ${invalid ? `data-invalid-b="${i}"` : `data-jump-b="${i}"`}
      title="反向第 ${i + 1} 步：${esc(s.tag)}">B${i + 1} ${esc(s.tag)}</button>`;
  }).join('');
  box.innerHTML = html;

  box.querySelectorAll('[data-jump-f]').forEach((b) => b.addEventListener('click', () => {
    const i = Number(b.dataset.jumpF);
    studio.setCursor(run, { pos: i + 1, bpos: 0 });
    stopAuto(); renderAll();
  }));
  box.querySelectorAll('[data-jump-b]').forEach((b) => b.addEventListener('click', () => {
    const i = Number(b.dataset.jumpB);
    studio.setCursor(run, { pos: run.fsteps.length, bpos: i + 1 });
    stopAuto(); renderAll();
  }));
  box.querySelectorAll('[data-invalid-f],[data-invalid-b]').forEach((b) => b.addEventListener('click', () => {
    toast('这是旧版本带子中已失效的步骤；旧轨迹可在“运行版本”里查看数值对照');
  }));
}

// ---------- 右侧四个面板 ----------
function renderExplainPane() {
  const run = studio.displayRun;
  const c = studio.cursorOf(run);
  $('tab-explain').innerHTML = renderExplain(run, c);
}

function renderTablePane() {
  const { cur } = displayContext();
  $('tab-table').innerHTML = renderAdjTable(studio.displayRun, cur?.step.nodeId ?? null);
}

function renderCompare(oldR, newR) {
  const oldInputs = oldR.graph.nodes.filter((n) => n.type === 'input');
  const rows = oldInputs.map((n) => {
    const nn = newR.graph.nodes.find((x) => x.id === n.id);
    const og = oldR.adjoints[n.id] ?? 0;
    const ng = nn ? (newR.adjoints[nn.id] ?? 0) : null;
    return `<tr>
      <td class="tag-cell">${esc(n.label)}</td>
      <td>${fmt(oldR.values[n.id])} → ${nn ? fmt(newR.values[nn.id]) : '节点已删除'}</td>
      <td style="color:var(--brand)">${fmt(og)} → ${ng === null ? '—' : fmt(ng)}</td>
    </tr>`;
  }).join('');
  const desc = oldR.invalidAt
    ? (oldR.invalidAt.phase === 'backward' ? `反传播放到第 ${oldR.invalidAt.at} 步（已执行 ${oldR.invalidAt.at} 个反向步）` : `前向播放到第 ${oldR.invalidAt.at} 步`)
    : '尚未执行步骤就发生改版';
  return `
    <div class="compare-box">
      <h3>版本对照：运行 #${oldR.seq}（旧带）→ #${newR.seq}（新版）</h3>
      <div class="explain-line" style="margin-bottom:6px">失效边界：${desc}。旧带其后步骤不再推进，但旧图快照与全部数值保留。</div>
      <table class="data-table">
        <thead><tr><th>输入</th><th>数值 旧 → 新</th><th>伴随 ∂L/∂x 旧 → 新</th></tr></thead>
        <tbody>${rows}</tbody>
      </table>
      <div style="margin-top:8px;display:flex;gap:6px;flex-wrap:wrap">
        <button class="btn sm brand" data-restore-run="${oldR.id}">恢复旧版图继续编辑</button>
        <button class="btn sm" data-view-run="${newR.id}">查看新版步骤</button>
      </div>
    </div>`;
}

function renderVersionsPane() {
  const box = $('tab-versions');
  const runs = [...studio.runs].reverse();
  let html = `<p class="hint" style="margin-top:0">每次语义编辑（改数值/连线/权重/策略/载入材料）都会生成一条不可变运行记录，保存时连同图一起写入本机。点击任意记录可查看当时的图与单步轨迹。</p>`;
  html += runs.map((r) => {
    const isActive = r.id === studio.activeRunId;
    const isViewing = r.id === studio.viewRunId;
    let status = '';
    if (isActive) status = '<span class="status-pill now">当前版本</span>';
    else if (r.superseded) {
      const at = r.invalidAt ? `·${r.invalidAt.phase === 'backward' ? '反传' : '前向'}第${r.invalidAt.at}步后失效` : '';
      status = `<span class="status-pill dead">旧带已失效${at}</span>`;
    }
    if (isViewing && !isActive) status += ' <span class="status-pill view">正在查看</span>';
    return `
      <div class="run-item ${isActive ? 'current' : ''} ${r.superseded && !isActive ? 'superseded' : ''} ${isViewing ? 'viewing' : ''}" data-run-id="${r.id}">
        <div class="run-top">#${r.seq} ${esc(r.reason || '运行')} ${status}</div>
        <div class="run-meta">${new Date(r.createdAt).toLocaleString('zh-CN', { hour12: false })} · ${r.graph.nodes.length} 节点 / ${r.graph.edges.length} 边 · 策略 ${esc(policyName(r.tiePolicy))} · L=${fmt(r.L)}</div>
        <div style="margin-top:6px;display:flex;gap:6px">
          <button class="btn sm" data-view-run="${r.id}">${isViewing ? '正在查看…' : '查看图与步骤'}</button>
          ${!isActive ? `<button class="btn sm" data-restore-run="${r.id}">以此版本继续编辑</button>` : ''}
        </div>
      </div>`;
  }).join('');

  if (studio.isViewingOld) {
    const oldR = studio.displayRun;
    const newer = studio.runs.find((r) => r.id === oldR.supersededBy);
    if (newer) html += renderCompare(oldR, newer);
  } else {
    const active = studio.activeRun;
    const prev = active?.supersedes ? studio.runs.find((r) => r.id === active.supersedes) : null;
    if (prev) html += renderCompare(prev, active);
  }
  box.innerHTML = html;

  box.querySelectorAll('[data-view-run]').forEach((b) => b.addEventListener('click', () => {
    studio.viewRun(b.dataset.viewRun);
    selected = null;
    switchTab('explain');
    renderAll();
  }));
  box.querySelectorAll('[data-restore-run]').forEach((b) => b.addEventListener('click', () => {
    const id = b.dataset.restoreRun;
    studio.restoreRunAsGraph(id);
    selected = null;
    afterChange(`已恢复运行版本 #${studio.runs.find((r) => r.id === studio.activeRunId)?.seq} 的图并重新计算`);
  }));
}

function ensureDiff(run) {
  if (!diffCache.has(run.id)) {
    try {
      diffCache.set(run.id, diffCheckAll(run));
    } catch (err) {
      diffCache.set(run.id, [{ status: 'mismatch', tag: '差分', reason: String(err.message) }]);
    }
  }
  return diffCache.get(run.id);
}

function diffRowHtml(r) {
  if (r.status === 'skip') {
    return `<div class="diff-row skip">
      <div class="diff-head">⊘ ${esc(r.tag)} <span class="badge const">x=${fmt(r.value)}</span><span style="margin-left:auto;font-size:11px;color:var(--amber)">不可导，跳过差分</span></div>
      <div class="diff-reason">${esc(r.reason)}</div>
      <div class="diff-nums">AD 主策略伴随 = ${fmt(r.ad)}（折点导数随策略/分支而变，不能用单一导数对照）</div>
    </div>`;
  }
  if (r.status === 'ok') {
    return `<div class="diff-row ok">
      <div class="diff-head">✓ ${esc(r.tag)} <span class="badge const">x=${fmt(r.value)}</span><span style="margin-left:auto;font-size:11px;color:var(--green);font-weight:800">AD 与中心差分一致</span></div>
      <div class="diff-nums">AD 伴随 = <b>${fmt(r.ad)}</b>　｜　中心差分 = <b>${fmt(r.cd)}</b><br>|误差| = ${r.err.toExponential(2)}（容差 ${fmt(r.tol)}，h=${r.h}）</div>
      <div class="diff-formula">${esc(r.formula ?? '')}</div>
    </div>`;
  }
  return `<div class="diff-row mismatch">
    <div class="diff-head">✗ ${esc(r.tag)} <span class="badge tie">x=${fmt(r.value)}</span><span style="margin-left:auto;font-size:11px;color:var(--red)">超差，请检查</span></div>
    <div class="diff-nums">AD = ${fmt(r.ad)}　中心差分 = ${fmt(r.cd)}　|误差| = ${fmt(r.err)}（容差 ${fmt(r.tol)}）</div>
  </div>`;
}

function renderDiffPane() {
  const run = studio.displayRun;
  const rows = ensureDiff(run);
  const ok = rows.filter((r) => r.status === 'ok').length;
  const skip = rows.filter((r) => r.status === 'skip').length;
  const bad = rows.filter((r) => r.status === 'mismatch').length;
  $('tab-diff').innerHTML = `
    <div style="display:flex;gap:8px;align-items:center;margin-bottom:8px;flex-wrap:wrap">
      <button class="btn brand sm" id="rerunDiff">重新运行中心差分</button>
      <span class="hint" style="margin:0">h=${DIFF_H}，只检查可导点；当前版本：运行 #${run.seq}
      ${ok ? `· <b style="color:var(--green)">${ok} 项一致</b>` : ''}
      ${skip ? `· <b style="color:var(--amber)">${skip} 项跳过</b>` : ''}
      ${bad ? `· <b style="color:var(--red)">${bad} 项超差</b>` : ''}
      </span>
    </div>
    ${rows.length ? rows.map(diffRowHtml).join('') : '<p class="hint">图中没有标量输入节点。</p>'}
    <p class="hint">差分用 ${DIFF_H} 步长在 x±h 处重新前向求值：(L(x+h)−L(x−h))/(2h)，与反传得到的 ∂L/∂x 对照。max 等值折点、除零等不可导点按要求跳过。</p>`;
  $('rerunDiff').addEventListener('click', () => {
    diffCache.delete(run.id);
    ensureDiff(run);
    renderDiffPane();
    toast('中心差分对照已重新计算');
  });
}

function switchTab(name) {
  activeTab = name;
  document.querySelectorAll('.tab').forEach((b) => b.classList.toggle('active', b.dataset.tab === name));
  document.querySelectorAll('.tab-pane').forEach((p) => p.classList.toggle('active', p.id === `tab-${name}`));
}

function renderAll() {
  renderCanvas();
  renderInspector();
  renderOutputs();
  renderToolbar();
  renderTimeline();
  renderExplainPane();
  renderTablePane();
  renderVersionsPane();
  renderDiffPane();
  const policySelect = $('policySelect');
  if (policySelect) policySelect.value = studio.tiePolicy;
  document.querySelectorAll('.tab').forEach((b) => b.classList.toggle('active', b.dataset.tab === activeTab));
  document.querySelectorAll('.tab-pane').forEach((p) => p.classList.toggle('active', p.id === `tab-${activeTab}`));
}

// ---------- 顶栏与控件接线 ----------
function buildStaticControls() {
  const presetSelect = $('presetSelect');
  presetSelect.innerHTML = PRESETS.map((p) => `<option value="${p.id}">${esc(p.title)}</option>`).join('');
  presetSelect.value = 'shared';
  $('loadPresetBtn').addEventListener('click', () => {
    const preset = getPreset(presetSelect.value);
    studio.loadPreset(preset);
    selected = null;
    afterChange(`已载入材料「${preset.title}」并生成新版本运行`);
    setTimeout(() => toast(preset.hint, 5200), 350);
  });

  const policySelect = $('policySelect');
  policySelect.innerHTML = TIE_POLICIES.map((p) => `<option value="${p.id}">${esc(p.name)}</option>`).join('');
  policySelect.value = studio.tiePolicy;
  const syncPolicyHint = () => { $('policyHint').textContent = TIE_POLICIES.find((p) => p.id === policySelect.value)?.desc ?? ''; };
  syncPolicyHint();
  policySelect.addEventListener('change', () => {
    const p = studio.setTiePolicy(policySelect.value);
    syncPolicyHint();
    if (p) afterChange('最大值等值策略已切换：按新策略重算（左右分支结果始终保留展示）');
  });

  $('stepBtn').addEventListener('click', stepForward);
  $('prevBtn').addEventListener('click', stepBack);
  $('resetBtn').addEventListener('click', resetPlayback);
  $('playBtn').addEventListener('click', toggleAuto);

  document.querySelectorAll('.tab').forEach((b) => b.addEventListener('click', () => switchTab(b.dataset.tab)));

  $('diffBtn').addEventListener('click', () => {
    switchTab('diff');
    diffCache.delete(studio.displayRun.id);
    renderAll();
    toast('已对当前运行的可导输入做中心差分对照');
  });

  $('saveBtn').addEventListener('click', () => {
    if (persistNow()) toast(`已保存：当前图 + ${studio.runs.length} 次运行版本（含各步轨迹）到本机浏览器`);
  });

  $('restoreBtn').addEventListener('click', () => {
    const data = loadSavedData();
    if (!data) { toast('本机还没有存档；请先点击「保存到本机」'); return; }
    try {
      studio = Studio.fromJSON(data);
      selected = null;
      diffCache.clear();
      stopAuto();
      renderAll();
      toast(`已恢复保存的图与 ${studio.runs.length} 次运行版本`);
    } catch (err) {
      toast('恢复失败：' + err.message);
    }
  });

  $('exportBtn').addEventListener('click', () => {
    try { exportStudioFile(studio); toast('已导出 JSON 记录（图 + 全部运行版本）'); }
    catch (err) { toast('导出失败：' + err.message); }
  });

  $('importBtn').addEventListener('click', () => $('importFile').click());
  $('importFile').addEventListener('change', async (e) => {
    const file = e.target.files?.[0];
    if (!file) return;
    try {
      const text = await file.text();
      studio = importStudioText(text);
      selected = null;
      diffCache.clear();
      stopAuto();
      renderAll();
      persistNow();
      toast(`已导入记录：${studio.runs.length} 次运行版本`);
    } catch (err) {
      toast('导入失败：' + err.message);
    } finally {
      e.target.value = '';
    }
  });

  window.addEventListener('beforeunload', () => {
    try { saveStudio(studio); } catch { /* ignore */ }
  });
}

// ---------- 启动 ----------
buildPalette();
buildStaticControls();
renderAll();
