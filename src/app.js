/**
 * 斗拱装配讲解器 —— 应用控制器（DOM / 交互 / 播放编排）。
 * 领域规则全部来自 engine.js；3D 绘制来自 webgl.js；本文件只负责界面状态与事件。
 */
import {
  normalizeDataset,
  createInitialState,
  AssemblyStore,
  computeOperability,
  evaluateScript,
  actionLabel,
  activeSupporters,
  topologicalOrder,
} from './engine.js';
import { WebGLViewer } from './webgl.js';

const $ = (sel) => document.querySelector(sel);

const DATASET_METAS = [
  { id: 'main', label: '合成斗拱 · 十字层（10 件，含三类教学场景）', url: 'data/dougong.json', select: 'gongZ' },
  { id: 'cycle', label: '装配偏序环样例（6 件，requires 含环）', url: 'data/cycle-demo.json', select: 'e' },
  { id: 'sample', label: '公开最小样例 fixtures/sample.json（承重约定）', url: 'fixtures/sample.json', select: 'left', adapt: 'sample' },
];

const DIR_TEXT = {
  '1,0,0': '+X 面阔方向（向东）',
  '-1,0,0': '−X 面阔方向（向西）',
  '0,1,0': '+Y 竖直向上（抬出）',
  '0,-1,0': '−Y 竖直向下',
  '0,0,1': '+Z 进深方向（向前）',
  '0,0,-1': '−Z 进深方向（向后）',
};

let viewer = null;
try {
  viewer = new WebGLViewer($('#glcanvas'), {
    onSelect: (id) => selectPart(id),
    onFrame: () => positionLabels(),
  });
} catch (err) {
  const glErr = $('#gl-error');
  glErr.classList.remove('hidden');
  glErr.innerHTML = '<b>3D 场景无法启动：</b>' + escapeHtml(err.message) +
    '<br>右侧讲解面板、构件列表与播放/测试逻辑仍可使用。建议使用支持 WebGL 的现代浏览器。';
  console.error(err);
}

let session = null; // { meta, ds, store, player, log, labelEls }
let selectedId = null;
let playTimer = null;
let messageTimer = null;

/* ---------------- 工具 ---------------- */

function escapeHtml(s) {
  return String(s ?? '').replace(/[&<>"']/g, (c) => ({
    '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;',
  }[c]));
}
function rgbCss(color) {
  if (!color) return '#b98a4e';
  const c = color.map((v) => Math.max(0, Math.min(255, Math.round(v * 255))));
  return `rgb(${c[0]},${c[1]},${c[2]})`;
}
function fmtNum(n) {
  if (n === null || n === undefined || !Number.isFinite(n)) return '∞';
  return String(Math.round(n * 100) / 100);
}
function fmtSize(v) { return fmtNum(v); }
function dirTextOf(p) {
  const key = (p.exitDir || [0, 1, 0]).map((v) => Math.round(v)).join(',');
  return DIR_TEXT[key] || `方向 [${(p.exitDir || []).join(', ')}]`;
}

function showMessage(kind, text, sticky = false) {
  const bar = $('#message-bar');
  bar.className = `message-bar show ${kind}`;
  bar.textContent = text;
  clearTimeout(messageTimer);
  if (!sticky) messageTimer = setTimeout(() => bar.classList.remove('show'), 5200);
}

function setBanner(kind, text) {
  const b = $('#play-banner');
  const icon = kind === 'blocked' ? '⛔' : kind === 'paused' ? '⏸' : '✓';
  b.className = `play-banner ${kind}`;
  b.replaceChildren();
  const ic = document.createElement('span');
  ic.className = 'banner-icon';
  ic.textContent = icon;
  const tx = document.createElement('span');
  tx.textContent = text;
  b.append(ic, tx);
}
function hideBanner() { $('#play-banner').className = 'play-banner hidden'; }

function addLog(kind, text) {
  if (!session) return;
  session.log.unshift({ kind, text, time: new Date().toLocaleTimeString('zh-CN', { hour12: false }) });
  if (session.log.length > 40) session.log.length = 40;
  renderLog();
}

/* ---------------- 数据集载入 ---------------- */

async function loadDataset(metaId) {
  const meta = DATASET_METAS.find((m) => m.id === metaId);
  if (!meta) return;
  stopPlaybackTimer();
  try {
    const raw = await fetch(meta.url, { cache: 'no-store' }).then((r) => {
      if (!r.ok) throw new Error(`HTTP ${r.status} ${meta.url}`);
      return r.json();
    });
    const initialPresent = meta.adapt === 'sample' ? raw.present : raw.initialPresent;
    const ds = normalizeDataset({ ...raw, initialPresent });
    if (meta.adapt === 'sample') presentSampleLayout(ds, raw);

    session = {
      meta,
      ds,
      store: new AssemblyStore(ds),
      player: freshPlayer(ds),
      log: [],
      labelEls: new Map(),
    };
    const fallback = computeOperability(ds, createInitialState(ds)).operable[0]
      || ds.parts.find((p) => !p.fixed)?.id || ds.parts[0]?.id;
    selectedId = meta.select && ds.partById[meta.select] ? meta.select : fallback;

    buildLabels();
    hideBanner();
    addLog('info', `载入「${ds.title}」：${ds.parts.length} 件构件、${ds.scripts.length} 条播放脚本`);
    refresh();
    if (viewer) viewer.frameScene(ds);
    showMessage('info', `已载入 ${ds.title}，默认选中「${ds.partById[selectedId]?.name || selectedId}」`);
  } catch (err) {
    console.error(err);
    showMessage('error', '数据集加载失败：' + err.message, true);
  }
}

/** 公开最小样例没有长方体几何，给它一套示意排布以便 3D 讲解（判定仍走纯支撑约定）。 */
function presentSampleLayout(ds, raw) {
  const layout = {
    top: {
      color: [0.88, 0.71, 0.48],
      box: { min: [-0.55, 1.7, -0.5], max: [0.55, 2.25, 0.5] },
      exitDir: [0, 1, 0], retreat: 1.0,
      note: '公开样例中的 top：由 left、right 共同支撑；初始 right 不在场。',
    },
    left: {
      color: [0.74, 0.53, 0.30],
      box: { min: [-1.25, 0, -0.5], max: [-0.45, 1.7, 0.5] },
      exitDir: [-1, 0, 0], retreat: 1.3,
      note: '公开样例中的 left：是 top 当前唯一在场支撑，拆卸判定应为 blocked-unsupported-top。',
    },
    right: {
      color: [0.74, 0.53, 0.30],
      box: { min: [0.45, 0, -0.5], max: [1.25, 1.7, 0.5] },
      exitDir: [1, 0, 0], retreat: 1.3,
      note: '公开样例中的 right：初始不在场（present 列表未包含），装回后可恢复 top 的双支撑。',
    },
  };
  for (const [id, spec] of Object.entries(layout)) {
    const p = ds.partById[id];
    if (p) Object.assign(p, spec);
  }
  ds.title = '公开最小样例 · supports 约定验证';
  ds.reference = { expected: raw.expected, remove: raw.remove };
}

function freshPlayer(ds) {
  return { scriptId: ds.scripts[0]?.id ?? null, index: 0, playing: false, engaged: false, blockedAt: null, blockedCode: null, blockedMessage: '' };
}

/* ---------------- 标签 ---------------- */

function buildLabels() {
  const layer = $('#labels');
  layer.replaceChildren();
  session.labelEls = new Map();
  for (const p of session.ds.parts) {
    const el = document.createElement('button');
    el.type = 'button';
    el.className = 'part-label';
    el.dataset.id = p.id;
    const dot = document.createElement('span');
    dot.className = 'label-dot';
    dot.style.background = rgbCss(p.color);
    const name = document.createElement('span');
    name.textContent = p.name;
    el.append(dot, name);
    el.addEventListener('click', () => selectPart(p.id));
    layer.appendChild(el);
    session.labelEls.set(p.id, el);
  }
}

function positionLabels() {
  if (!viewer || !session) return;
  for (const p of session.ds.parts) {
    const el = session.labelEls.get(p.id);
    if (!el) continue;
    const anchor = viewer.getPartAnchor(p.id);
    if (!anchor) { el.style.display = 'none'; continue; }
    const pr = viewer.project(anchor[0], anchor[1], anchor[2]);
    if (!pr.visible) {
      el.style.opacity = '0';
      el.style.pointerEvents = 'none';
    } else {
      el.style.opacity = '1';
      el.style.pointerEvents = 'auto';
      el.style.left = `${pr.x}px`;
      el.style.top = `${pr.y}px`;
    }
  }
}

/* ---------------- 刷新总入口 ---------------- */

function selectPart(id) {
  if (!id) return;
  selectedId = id;
  refresh();
}

function currentCorridor(ds, state, op) {
  if (!selectedId) return null;
  const p = ds.partById[selectedId];
  if (!p || p.fixed || !p.box) return null;
  if (state.installed[selectedId]) return op.perPart[selectedId]?.remove?.channel ?? null;
  return op.perPart[selectedId]?.install?.channel ?? null;
}

function buildHighlight(op, corridor) {
  return {
    blockerIds: corridor?.blockers?.map((b) => b.id) || [],
    cycleIds: session.ds.cyclicMembers || [],
    tempIds: op.tempActive || [],
    unsupportedIds: op.unsupported || [],
  };
}

function refresh() {
  if (!session) return;
  const { ds, store } = session;
  const op = store.operability();
  const corridor = currentCorridor(ds, store.state, op);
  if (viewer) {
    viewer.update({
      dataset: ds,
      state: store.state,
      selectionId: selectedId,
      corridor,
      highlight: buildHighlight(op, corridor),
    });
  }
  renderPartList(op);
  renderDetail(op);
  renderTemp();
  renderOrder();
  renderPlayer();
  renderLog();
  updateLabelClasses(op, corridor);
  const operableCount = op.operable.length;
  $('#part-count').textContent = `${ds.parts.length} 件 · 当前可操作 ${operableCount}`;
  $('#btn-undo').disabled = !store.canUndo;
}

function updateLabelClasses(op, corridor) {
  if (!session) return;
  for (const p of session.ds.parts) {
    const el = session.labelEls.get(p.id);
    if (!el) continue;
    const classes = ['part-label'];
    if (p.id === selectedId) classes.push('active');
    if (corridor?.blockers?.some((b) => b.id === p.id)) classes.push('is-blocker');
    if ((session.ds.cyclicMembers || []).includes(p.id)) classes.push('is-cycle');
    el.className = classes.join(' ');
    const info = op.perPart[p.id];
    const stateText = p.fixed ? '固定基座'
      : !session.store.state.installed[p.id] ? (info?.canInstall ? '可装入' : '装入受阻')
      : info?.canRemove ? '可拆下' : '拆卸受阻';
    el.title = `${p.name}（${p.id}）· ${stateText}`;
  }
}

/* ---------------- 左：构件列表 ---------------- */

function renderPartList(op) {
  const ds = session.ds;
  const state = session.store.state;
  $('#part-list').innerHTML = ds.parts.map((p) => {
    const installed = !!state.installed[p.id];
    const info = op.perPart[p.id];
    let badge;
    if (p.fixed) badge = '<span class="badge fixed">基座</span>';
    else if (installed) badge = info.canRemove ? '<span class="badge ok">可拆</span>' : '<span class="badge block">受阻</span>';
    else badge = info.canInstall ? '<span class="badge install-ok">可装</span>' : '<span class="badge block">装入受阻</span>';
    return `
      <button type="button" role="option" aria-selected="${p.id === selectedId}"
        class="part-row ${p.id === selectedId ? 'active' : ''}" data-act="select-part" data-id="${p.id}">
        <span class="part-chip" style="background:${rgbCss(p.color)}"></span>
        <span class="part-meta">
          <span class="part-name">${escapeHtml(p.name)} <span class="part-id">${escapeHtml(p.id)}</span></span>
          <span class="part-kind">${escapeHtml(p.kind || '构件')}</span>
        </span>
        <span class="part-badges">${badge}</span>
      </button>`;
  }).join('');
}

/* ---------------- 右：选中构件详情 ---------------- */

function renderDetail(op) {
  const root = $('#detail-section');
  const ds = session.ds;
  const state = session.store.state;
  if (!selectedId || !ds.partById[selectedId]) {
    root.innerHTML = '<h2>构件详情</h2><p class="empty-hint">点击左侧列表或 3D 场景中的构件，查看它的退出方向与当前能否操作。</p>';
    return;
  }
  const p = ds.partById[selectedId];
  const installed = !!state.installed[p.id];
  const channel = p.fixed ? null : (installed ? op.perPart[p.id]?.remove?.channel : op.perPart[p.id]?.install?.channel);
  const supportBlocks = installed ? (op.perPart[p.id]?.remove?.supportBlocks || []) : [];
  const sizeText = p.box
    ? `${fmtSize(p.box.max[0] - p.box.min[0])} × ${fmtSize(p.box.max[1] - p.box.min[1])} × ${fmtSize(p.box.max[2] - p.box.min[2])}`
    : '未提供长方体几何';

  let channelHtml;
  if (p.fixed) {
    channelHtml = `<div class="verdict info"><div class="v-title">● 固定基座</div>立柱/基座属于建筑本体，始终在位，不参与装入或拆下；它仍作为几何与承重关系的一部分被计算。</div>`;
  } else if (!channel?.hasGeometry) {
    channelHtml = `<div class="verdict info"><div class="v-title">ℹ 无 AABB 通道数据</div>该构件来自最小规则样例，未提供长方体与退让距离；本样例只验证承重支撑判定（参考值 ${escapeHtml(ds.reference?.expected || '—')}）。</div>`;
  } else if (channel.ok) {
    const contact = channel.firstContact == null
      ? '沿途没有其他 AABB 遮挡'
      : `到最近遮挡面的自由距离为 <b>${fmtNum(channel.firstContact)}</b>，不小于所需退让`;
    channelHtml = `
      <div class="verdict ok">
        <div class="v-title">✓ 退让通道畅通（几何）</div>
        沿 <b>${escapeHtml(dirTextOf(p))}</b> 退出需要退让 <b>${fmtNum(channel.required)}</b>；${contact}。
        <div class="chip-row"><span class="chip-btn wood">场景中绿色箭头 = 移动方向与退让长度，绿色半透明体 = 扫掠通道</span></div>
      </div>`;
  } else {
    const b0 = channel.blockers[0];
    channelHtml = `
      <div class="verdict bad">
        <div class="v-title">✕ 退让不足：现在沿该方向取不出来（几何通道）</div>
        需要退让 <b>${fmtNum(channel.required)}</b>；沿方向仅移动约 <b>${fmtNum(b0?.contactT ?? 0)}</b> 就会接触
        <b>${escapeHtml(b0?.name || '遮挡件')}</b>，缺口约 <b>${fmtNum(b0?.shortfall ?? 0)}</b>。
        <div class="chip-row">
          ${channel.blockers.map((b) => `<button class="chip-btn red" data-act="select-blocker" data-id="${b.id}">遮挡件：${escapeHtml(b.name)}（${escapeHtml(b.id)}）</button>`).join('')}
        </div>
        <div class="dep-note">这是 <b>几何遮挡</b> 依赖：先拆下遮挡件即可打开通道。它与承重支撑、装配偏序是三种不同关系。</div>
      </div>`;
  }

  // 承重关系
  let supportHtml = '';
  if (installed && !p.fixed) {
    const own = ds.supports[p.id] || [];
    const children = ds.childrenOf[p.id] || [];
    const ownHtml = own.length ? `
      <div class="rel-item">
        <div class="rel-path">它的支撑（承重上游）</div>
        <div class="rel-state chip-row">${own.map((pid) => {
          const sp = ds.partById[pid];
          const on = !!state.installed[pid];
          return `<span class="badge ${on ? 'in' : 'out'}">${escapeHtml(sp?.name || pid)}${on ? '' : '（已拆）'}</span>`;
        }).join('')}${state.tempSupports[p.id] ? '<span class="badge install-ok">临时支撑中</span>' : ''}</div>
      </div>` : '';
    const childHtml = children.map((cid) => {
      const q = ds.partById[cid];
      if (!q) return '';
      const sup = activeSupporters(ds, state, cid);
      const block = supportBlocks.find((b) => b.child === cid);
      const names = (ds.supports[cid] || []).map((pid) => {
        const sp = ds.partById[pid];
        const on = !!state.installed[pid];
        return `${escapeHtml(sp?.name || pid)}${on ? '' : '（已拆）'}`;
      }).join('、') || '无永久支撑定义';
      if (block) {
        return `
          <div class="rel-item warn">
            <div class="rel-path">⚠ 它是「${escapeHtml(q.name)}」当前的唯一有效支撑</div>
            <div class="rel-state">${escapeHtml(names)}${sup.temp ? '、临时支撑' : ''}；拆掉本件且无补偿 → 承重冲突，操作被阻止。</div>
            <div class="chip-row">
              <button class="chip-btn blue" data-act="add-temp" data-target="${cid}">为「${escapeHtml(q.name)}」加临时支撑</button>
            </div>
          </div>`;
      }
      return `
        <div class="rel-item">
          <div class="rel-path">支撑「${escapeHtml(q.name)}」${state.installed[cid] ? '' : '（该件已拆下）'}</div>
          <div class="rel-state">有效支撑：${escapeHtml(names)}${sup.temp ? '、临时支撑' : ''}（共 ${sup.count} 个）</div>
        </div>`;
    }).join('');
    supportHtml = `<div class="rel-list">${ownHtml}${childHtml || '<div class="rel-item"><div class="rel-state">它不在任何承重支撑链上（叶节点或基座层）。</div></div>'}</div>`;
  }

  // 操作按钮
  let actionsHtml = '';
  if (p.fixed) {
    actionsHtml = '<p class="empty-hint">固定基座不可拆卸；请选择斗拱构件进行装配练习。</p>';
  } else if (installed) {
    const can = op.perPart[p.id].canRemove;
    actionsHtml = `
      <div class="action-row">
        <button class="btn ${can ? 'ok' : 'danger'} block" data-act="do-remove" data-id="${p.id}">
          ${can ? `拆下「${escapeHtml(p.name)}」` : `尝试拆下「${escapeHtml(p.name)}」（当前会被阻止）`}
        </button>
        <div class="row2">
          <button class="btn small" data-act="add-temp" data-target="${p.id}">＋ 为本件加临时支撑</button>
          ${state.tempSupports[p.id]
            ? `<button class="btn small" data-act="remove-temp" data-target="${p.id}">解除本件临时撑</button>`
            : '<button class="btn small" disabled>本件无临时撑</button>'}
        </div>
      </div>`;
  } else {
    const can = op.perPart[p.id].canInstall;
    actionsHtml = `
      <div class="action-row">
        <button class="btn ${can ? 'primary' : 'danger'} block" data-act="do-install" data-id="${p.id}">
          ${can ? `装入「${escapeHtml(p.name)}」（沿退出反方向）` : `尝试装入「${escapeHtml(p.name)}」（装入通道受阻）`}
        </button>
      </div>`;
  }

  root.innerHTML = `
    <h2>选中构件 <span class="tag">${escapeHtml(p.id)}</span></h2>
    <div class="detail-head">
      <span class="detail-chip" style="background:${rgbCss(p.color)}"></span>
      <div>
        <div class="detail-title">${escapeHtml(p.name)}</div>
        <div class="detail-sub">${escapeHtml(p.kind || '构件')} · ${installed ? '当前在位' : '当前已拆下（停放位）'}</div>
      </div>
    </div>
    ${p.note ? `<div class="detail-note">${escapeHtml(p.note)}</div>` : ''}
    <dl class="fact-grid">
      <dt>包围盒尺寸</dt><dd>${sizeText}</dd>
      <dt>退出方向</dt><dd class="dir-arrow">${escapeHtml(dirTextOf(p))}</dd>
      <dt>所需退让</dt><dd>${p.retreat > 0 ? fmtNum(p.retreat) + ' 单位' : '—'}</dd>
    </dl>
    ${channelHtml}
    ${supportHtml ? `<h3 style="font-size:13px;color:var(--wood-dark);margin:12px 0 6px">承重支撑关系</h3>${supportHtml}` : ''}
    ${actionsHtml}
  `;
}

/* ---------------- 右：临时支撑 ---------------- */

function renderTemp() {
  const root = $('#temp-section');
  const ds = session.ds;
  const entries = Object.entries(session.store.state.tempSupports);
  root.innerHTML = `
    <h2>临时支撑 <span class="tag">${entries.length} 个</span></h2>
    ${entries.length ? entries.map(([tid]) => {
      const tp = ds.partById[tid];
      const on = !!session.store.state.installed[tid];
      return `
        <div class="temp-row">
          <span class="detail-chip" style="background:${rgbCss([0.3, 0.48, 0.78])};width:14px;height:14px;flex-basis:14px"></span>
          <span class="temp-name">${escapeHtml(tp?.name || tid)} <span class="part-id">${escapeHtml(tid)}</span></span>
          ${on ? '' : '<span class="temp-stale">目标已拆·遗留撑</span>'}
          <button class="btn small" data-act="remove-temp" data-target="${tid}">解除</button>
        </div>`;
    }).join('') : '<p class="empty-hint">暂无临时支撑。<br>当拆卸被“唯一支撑”阻止时，详情面板会出现“为被支撑构件加临时支撑”按钮；也可选中任意在位构件手动加撑。撤撑后承重判定立即重新计算。</p>'}
  `;
}

/* ---------------- 右：装配偏序 ---------------- */

function renderOrder() {
  const root = $('#order-section');
  const ds = session.ds;
  const members = ds.cyclicMembers || [];
  let body;
  if (members.length) {
    const path = ds.cycle?.length ? ds.cycle : members;
    const nodes = path.map((id, i) =>
      `<button class="cycle-node" data-act="select-cycle" data-id="${id}">${escapeHtml(ds.partById[id]?.name || id)}</button>`
      + (i < path.length - 1 ? '<span class="cycle-arrow">→</span>' : '')).join('');
    body = `
      <div class="cycle-box">
        <div class="cycle-title">⚠ 装配偏序有环：环内构件 ${members.length} 件（已在 3D 中紫色高亮）</div>
        <div class="cycle-path">${nodes}<span class="cycle-arrow">↻</span></div>
      </div>
      <p class="dep-note">环检测只读取 <code>requires</code> 装配偏序图。AABB 几何遮挡（红色通道）与承重支撑关系都不是偏序边，不会被误判为环的一部分。环外构件（如样例中的 d/e/f）单独列出，不混入环内名单。</p>`;
  } else {
    const topo = topologicalOrder(ds);
    body = `
      <div class="order-ok">✓ 装配偏序为无环 DAG，拓扑顺序即建议装配顺序（前置在前）</div>
      <div class="topo-chips">${topo.order.map((id, i) =>
        `<button class="topo-chip" data-act="topo-select" data-id="${id}"><span class="ord">${i + 1}</span>${escapeHtml(ds.partById[id]?.name || id)}</button>`).join('')}
      </div>
      <p class="dep-note">偏序描述“先装谁”的教学顺序；手动操作仍允许自由试验，但播放脚本会逐步校验当前状态。</p>`;
  }
  root.innerHTML = `<h2>装配偏序 <span class="tag">requires 图</span></h2>${body}`;
}

/* ---------------- 右：播放 ---------------- */

function currentScript() {
  const p = session.player;
  return session.ds.scripts.find((s) => s.id === p.scriptId) || session.ds.scripts[0] || null;
}
function stopPlaybackTimer() {
  if (playTimer) { clearTimeout(playTimer); playTimer = null; }
}
function resetPlayerState(scriptId) {
  session.player = freshPlayer(session.ds);
  session.player.scriptId = scriptId || (session.ds.scripts[0]?.id ?? null);
}

function renderPlayer() {
  const root = $('#player-section');
  const ds = session.ds;
  const p = session.player;
  if (!ds.scripts.length) {
    root.innerHTML = `<h2>播放步骤 <span class="tag">无脚本</span></h2>
      <p class="empty-hint">该数据集没有附带播放脚本。请切换到「合成斗拱 · 十字层」数据集，它提供“标准自上而下拆卸”和“加临时支撑拆栌斗”两条演示脚本。</p>`;
    return;
  }
  const sc = currentScript();
  const stepsHtml = sc.steps.map((st, i) => {
    let cls = 'step-item';
    let mark = '○';
    if (p.blockedAt === i) { cls += ' blocked'; mark = '✖'; }
    else if (i < p.index) { cls += ' done'; mark = '✓'; }
    else if (i === p.index) { cls += ' current'; mark = p.playing ? '▶' : '•'; }
    const target = st.action.id || st.action.target || '';
    return `
      <button type="button" class="${cls}" data-act="step-select" data-index="${i}" data-target="${escapeHtml(target)}" title="选中该步涉及的构件">
        <span class="step-no">${i + 1}</span>
        <span class="step-label">${escapeHtml(st.label)}</span>
        <span class="step-mark">${mark}</span>
      </button>`;
  }).join('');
  const statusText = p.blockedAt != null
    ? `第 ${p.blockedAt + 1} 步失效停下`
    : p.index >= sc.steps.length ? '已完成' : p.playing ? '播放中…' : '待执行';
  root.innerHTML = `
    <h2>播放步骤 <span class="tag">${sc.steps.length} 步</span></h2>
    <select class="script-select" id="script-select" aria-label="选择播放脚本">
      ${ds.scripts.map((s) => `<option value="${escapeHtml(s.id)}" ${s.id === sc.id ? 'selected' : ''}>${escapeHtml(s.title)}</option>`).join('')}
    </select>
    <p class="empty-hint" style="margin:-2px 0 10px">${escapeHtml(sc.description || '')}</p>
    <div class="player-controls">
      <button class="btn ok" data-act="player-play" type="button">▶ 播放</button>
      <button class="btn" data-act="player-pause" type="button">⏸ 暂停</button>
      <button class="btn" data-act="player-step" type="button">⏭ 单步</button>
      <button class="btn" data-act="player-restart" type="button">⟲ 从头播放</button>
    </div>
    <div class="player-progress"><span>进度 ${Math.min(p.index, sc.steps.length)} / ${sc.steps.length}</span><span>${statusText}</span></div>
    <div class="step-list">${stepsHtml}</div>`;
}

function executeStepAt(i) {
  const sc = currentScript();
  if (!sc || i >= sc.steps.length) return { ok: true, finished: true };
  const step = sc.steps[i];
  const res = session.store.dispatch(step.action);
  const target = step.action.id || step.action.target;
  if (target && session.ds.partById[target]) selectPart(target);
  if (!res.ok) {
    const p = session.player;
    p.playing = false;
    stopPlaybackTimer();
    p.blockedAt = i;
    p.blockedCode = res.code;
    p.blockedMessage = res.message || res.code;
    setBanner('blocked', `第 ${i + 1} 步无法执行，播放显式停下：${res.message}`);
    addLog('error', `播放第 ${i + 1} 步失效 [${res.code}] ${res.message}`);
    showMessage('error', `播放停止于第 ${i + 1} 步：${res.message}`, true);
    refresh();
    return { ok: false };
  }
  session.player.index = i + 1;
  session.player.blockedAt = null;
  addLog('play', `第 ${i + 1}/${sc.steps.length} 步完成：${step.label}`);
  refresh();
  return { ok: true };
}

function scheduleNext() {
  stopPlaybackTimer();
  playTimer = setTimeout(() => {
    const p = session.player;
    if (!p.playing) return;
    const sc = currentScript();
    if (p.index >= sc.steps.length) {
      p.playing = false;
      setBanner('done', `脚本「${sc.title}」全部 ${sc.steps.length} 步播放完成。`);
      addLog('ok', '脚本播放完成');
      refresh();
      return;
    }
    const r = executeStepAt(p.index);
    if (r.ok && session.player.playing) scheduleNext();
  }, 1150);
}

function playOrResume() {
  const sc = currentScript();
  if (!sc) return;
  const p = session.player;
  p.engaged = true;
  if (p.index >= sc.steps.length && p.blockedAt == null) { restartRun(true); return; }
  p.playing = true;
  hideBanner();
  if (p.blockedAt != null) {
    const i = p.blockedAt;
    p.blockedAt = null;
    const r = executeStepAt(i);
    if (!r.ok) { p.playing = false; return; }
  }
  scheduleNext();
}

function pausePlay() {
  session.player.playing = false;
  stopPlaybackTimer();
  refresh();
}

function singleStep() {
  const sc = currentScript();
  if (!sc) return;
  const p = session.player;
  p.engaged = true;
  p.playing = false;
  stopPlaybackTimer();
  if (p.blockedAt != null) {
    const i = p.blockedAt;
    p.blockedAt = null;
    executeStepAt(i);
    return;
  }
  if (p.index >= sc.steps.length) {
    showMessage('info', '脚本已全部完成；点击「⟲ 从头播放」可重新演示。');
    return;
  }
  executeStepAt(p.index);
}

function restartRun(autoplay = false) {
  stopPlaybackTimer();
  const scriptId = session.player?.scriptId;
  session.store.reset();
  resetPlayerState(scriptId);
  session.player.engaged = true;
  hideBanner();
  addLog('info', '已重置到数据集初始装配状态，准备重新播放');
  refresh();
  if (autoplay) playOrResume();
}

/** 手动改动后重新校验从当前进度开始的脚本；首条失效步骤显式标出。 */
function revalidateAfterManual() {
  const sc = currentScript();
  const p = session.player;
  if (!sc || !p.engaged) return;
  stopPlaybackTimer();
  p.playing = false;
  if (p.index >= sc.steps.length) return;
  const ev = evaluateScript(session.ds, session.store.state, sc, p.index);
  if (!ev.ok && ev.firstFailure != null) {
    const fr = ev.results.find((r) => r.index === ev.firstFailure);
    p.blockedAt = ev.firstFailure;
    p.blockedCode = fr.code;
    p.blockedMessage = fr.message;
    setBanner('blocked', `检测到手动改动，后续第 ${ev.firstFailure + 1} 步已失效，播放显式停下：${fr.message}`);
  } else if (p.blockedAt != null) {
    p.blockedAt = null;
    setBanner('paused', '手动改动后重新校验通过：原受阻步骤已可执行，点击 ▶ 继续播放。');
  } else {
    setBanner('paused', '检测到手动改动，自动播放已暂停；后续步骤仍通过校验，点击 ▶ 继续。');
  }
}

/* ---------------- 日志 ---------------- */

function renderLog() {
  const root = $('#log-section');
  if (!session) { root.innerHTML = '<h2>操作日志</h2>'; return; }
  root.innerHTML = `
    <h2>操作日志</h2>
    <ul class="log-list">${session.log.slice(0, 30).map((l) =>
      `<li class="${l.kind}"><span class="log-time">${escapeHtml(l.time)}</span><span>${escapeHtml(l.text)}</span></li>`).join('')}
    </ul>`;
}

/* ---------------- 手动动作 / 撤销 / 重置 ---------------- */

function manualAction(action) {
  if (!session) return;
  stopPlaybackTimer();
  session.player.playing = false;
  const res = session.store.dispatch(action);
  const label = actionLabel(action, session.ds);
  if (res.ok) {
    addLog('ok', label + (res.duplicate ? '（该支撑已存在）' : ''));
    showMessage('success', `✓ ${label}`);
  } else {
    addLog('error', `${label} → 被阻止 [${res.code}] ${res.message}`);
    showMessage('error', `✕ ${res.message}`, true);
  }
  revalidateAfterManual();
  refresh();
  return res;
}

function onUndo() {
  if (!session?.store.canUndo) return;
  stopPlaybackTimer();
  session.player.playing = false;
  const r = session.store.undo();
  if (r.ok) {
    addLog('ok', '撤销上一步：构件位置与临时支撑状态已恢复');
    showMessage('success', '↶ 已撤销，构件位置与临时支撑状态已恢复');
    revalidateAfterManual();
    refresh();
  }
}

function onReset() {
  if (!session) return;
  stopPlaybackTimer();
  const scriptId = session.player?.scriptId;
  session.store.reset();
  resetPlayerState(scriptId);
  hideBanner();
  addLog('info', '已重置为数据集初始状态');
  showMessage('info', '已重置装配（所有构件回到初始位、临时支撑清空）');
  refresh();
}

/* ---------------- 全局事件绑定 ---------------- */

document.addEventListener('click', (e) => {
  const btn = e.target.closest('[data-act]');
  if (!btn) return;
  const act = btn.dataset.act;
  const id = btn.dataset.id;
  const target = btn.dataset.target;
  switch (act) {
    case 'select-part':
    case 'select-blocker':
    case 'select-cycle':
    case 'topo-select':
      selectPart(id);
      break;
    case 'do-remove': manualAction({ type: 'remove', id }); break;
    case 'do-install': manualAction({ type: 'install', id }); break;
    case 'add-temp': manualAction({ type: 'addTemp', target: target || id }); break;
    case 'remove-temp': manualAction({ type: 'removeTemp', target: target || id }); break;
    case 'player-play': playOrResume(); break;
    case 'player-pause': pausePlay(); break;
    case 'player-step': singleStep(); break;
    case 'player-restart': restartRun(true); break;
    case 'step-select': {
      const sc = currentScript();
      const i = Number(btn.dataset.index);
      const st = sc?.steps[i];
      if (st) {
        const t = st.action.id || st.action.target;
        if (t) selectPart(t);
      }
      break;
    }
    default: break;
  }
});

$('#player-section').addEventListener('change', (e) => {
  if (e.target.id !== 'script-select' || !session) return;
  stopPlaybackTimer();
  const scriptId = e.target.value;
  session.store.reset();
  resetPlayerState(scriptId);
  hideBanner();
  addLog('info', `切换脚本：${currentScript()?.title || scriptId}（状态已重置）`);
  refresh();
});

$('#btn-undo').addEventListener('click', onUndo);
$('#btn-reset').addEventListener('click', onReset);
$('#btn-view').addEventListener('click', () => { if (viewer && session) viewer.frameScene(session.ds); });
$('#btn-rules').addEventListener('click', () => $('#rules-modal').classList.remove('hidden'));
$('#rules-close').addEventListener('click', () => $('#rules-modal').classList.add('hidden'));
$('#rules-modal').addEventListener('click', (e) => {
  if (e.target.id === 'rules-modal') $('#rules-modal').classList.add('hidden');
});
document.addEventListener('keydown', (e) => {
  if (e.key === 'Escape') $('#rules-modal').classList.add('hidden');
});

// 数据集下拉
const datasetSelect = $('#dataset-select');
for (const meta of DATASET_METAS) {
  const opt = document.createElement('option');
  opt.value = meta.id;
  opt.textContent = meta.label;
  datasetSelect.appendChild(opt);
}
datasetSelect.addEventListener('change', () => loadDataset(datasetSelect.value));

// 启动
loadDataset('main');
