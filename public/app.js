// public/app.js — 接缝配准工作台前端（原生 ESM + SVG，无框架/无优化库）。
// 核心求解与映射直接复用 /src/core.mjs，保证浏览器与 Node 测试同一实现。

// 相对路径：由 /app.js 解析为 /src/core.mjs（HTTP 服务），file:// 直开也可用。
import { fitSeam, mapSeamPosition, polylineLength, pointAtDistance, slicePolyline, distanceFromPoint } from '../src/core.mjs';

const $ = (sel, root = document) => root.querySelector(sel);
const $$ = (sel, root = document) => [...root.querySelectorAll(sel)];
const clone = (v) => JSON.parse(JSON.stringify(v));
const fmt = (v, n = 2) => (Number.isFinite(v) ? String(Number(v.toFixed(n))) : '—');
const cssEsc = (s) => (window.CSS && CSS.escape ? CSS.escape(String(s)) : String(s).replace(/["\\]/g, '\\$&'));

const svgA = $('#svg-a');
const svgB = $('#svg-b');
const dragLayer = $('#drag-layer');

const state = {
  server: null,
  applied: null,        // { seam, plan, versionId, seq, label } —— 上次成功方案（含版本）
  draft: null,          // 正在编辑的候选文档
  candidate: null,      // fitSeam(draft)
  history: [],          // 撤销栈：applied 快照
  redo: [],             // 重做栈
  pinned: null,         // { side, distance }
  hover: null,          // { side, distance }
  dragNotch: null,      // { fromSide, fromId, x, y }
  dragVertex: null,     // { side, index }
  vertexJustDragged: false,
  rafPending: false,
  toastTimer: 0,
};

/* ---------------- 通用 UI ---------------- */

function toast(message, kind = 'info') {
  const el = $('#toast');
  el.textContent = message;
  el.className = kind === 'error' ? 'toast error' : 'toast';
  el.hidden = false;
  clearTimeout(state.toastTimer);
  state.toastTimer = setTimeout(() => { el.hidden = true; }, 3200);
}

async function api(method, url, body) {
  const opts = { method, headers: {} };
  if (body !== undefined) {
    opts.headers['content-type'] = 'application/json';
    opts.body = JSON.stringify(body);
  }
  const res = await fetch(url, opts);
  const data = await res.json().catch(() => ({}));
  if (!res.ok) {
    const msg = data?.errors?.[0]?.message || `HTTP ${res.status}`;
    const err = new Error(msg);
    err.status = res.status;
    err.data = data;
    throw err;
  }
  return data;
}

function isDirty() {
  return !!state.applied && !!state.draft && JSON.stringify(state.draft) !== JSON.stringify(state.applied.seam);
}

/**
 * 当前用于联动绘制的方案：
 * - 草稿与已应用一致 -> 上次成功方案；
 * - 候选有效但未应用 -> 候选方案（明确是预览）；
 * - 候选非法 -> null：保留 applied 旧方案与版本号，但绝不在新轮廓上画旧映射。
 */
function currentView() {
  if (!isDirty()) return { plan: state.applied?.plan || state.candidate, kind: 'applied' };
  if (state.candidate && state.candidate.errors.length === 0) return { plan: state.candidate, kind: 'candidate' };
  return { plan: null, kind: 'invalid' };
}

function activeQuery() {
  return state.pinned || state.hover;
}

/** 计算当前查询在两侧的弧长距离；plan 与几何版本不一致等情况返回 null。 */
function computeMarker() {
  const view = currentView();
  const q = activeQuery();
  if (!view.plan || !q || !state.draft) return null;
  try {
    const other = mapSeamPosition(view.plan, { side: q.side, distance: q.distance });
    const dA = q.side === 'a' ? q.distance : other.otherDistance;
    const dB = q.side === 'b' ? q.distance : other.otherDistance;
    return { q, otherDistance: other.otherDistance, dA, dB, plan: view.plan, kind: view.kind };
  } catch {
    return null;
  }
}

/* ---------------- 候选计算与刷新 ---------------- */

function refreshCandidate() {
  state.candidate = fitSeam(state.draft);
  renderAll();
}

/**
 * 打字编辑比例/distance 时只刷新反馈区（横幅、错误、SVG、读数、按钮与
 * 计算单元格），不重建输入表格本身，避免输入框失焦与光标跳动。
 */
function refreshFeedback() {
  state.candidate = fitSeam(state.draft);
  renderFeedback();
}

function renderFeedback() {
  renderStatus();
  renderErrors();
  renderSvgs();
  renderReadouts();
  updateButtons();
  updateSegmentCalcCells();
}

function renderAll() {
  renderStatus();
  renderErrors();
  renderNotchEditor();
  renderMatchList();
  renderSegmentTable();
  renderVersions();
  renderSvgs();
  renderReadouts();
  updateButtons();
}

function updateButtons() {
  const dirty = isDirty();
  const valid = !!state.candidate && state.candidate.errors.length === 0;
  $('#btn-apply').disabled = !dirty || !valid;
  $('#btn-discard').disabled = !dirty;
  $('#btn-undo').disabled = state.history.length === 0;
  $('#btn-redo').disabled = state.redo.length === 0;
  if (state.draft) $('#direction-select').value = state.draft.direction || 'reverse';
}

function renderStatus() {
  const banner = $('#status-banner');
  if (!state.draft || !state.applied) return;
  const seq = state.applied.seq ?? '?';
  const label = state.applied.label || '';
  const errs = state.candidate?.errors || [];
  if (isDirty() && errs.length > 0) {
    banner.className = 'banner banner-error';
    banner.textContent =
      `草稿非法：${errs.length} 个问题，未生成新方案。工作台仍保留上次成功方案 v${seq}（${label}），` +
      `并标注版本；当前新轮廓上不绘制旧映射。请按右侧位置提示修复、重新绑定缺口，或「放弃候选」恢复 v${seq}。`;
  } else if (isDirty()) {
    banner.className = 'banner banner-warn';
    banner.textContent =
      `候选修改有效（${state.candidate.segments.length} 个细分段、${state.candidate.knots.length} 个配对结点），尚未应用。` +
      `当前联动高亮为候选预览；点击「应用候选」确认并保存为服务端新版本，或「放弃候选」。`;
  } else {
    banner.className = 'banner banner-ok';
    banner.textContent =
      `当前方案有效 · 已应用版本 v${seq} ${label} · direction=${state.draft.direction} · ` +
      `A 总长 ${fmt(polylineLength(state.draft.a.points), 3)}，B 总长 ${fmt(polylineLength(state.draft.b.points), 3)}。`;
  }
}

function renderErrors() {
  const box = $('#error-list');
  const badge = $('#error-badge');
  const errs = state.candidate?.errors || [];
  if (errs.length === 0) {
    badge.textContent = 'OK';
    badge.className = 'badge ok';
    const plan = state.candidate;
    const hit = [];
    plan?.segments.forEach((s) => {
      if (s.atLowerBound) hit.push(`#${s.index} 触及下界 ratio=${fmt(s.ratio, 4)}`);
      if (s.atUpperBound) hit.push(`#${s.index} 触及上界 ratio=${fmt(s.ratio, 4)}`);
    });
    box.innerHTML =
      `<div class="error-ok">✓ 校验通过，最优分配已求出：${plan?.segments.length ?? 0} 段，` +
      `targetLength 合计 ${fmt((plan?.segments || []).reduce((a, s) => a + s.targetLength, 0), 6)}；` +
      `${plan?.knots.length ?? 0} 个配对结点。</div>` +
      (hit.length ? `<div class="error-item" style="background:var(--warn-bg);border-color:#f3d9a8;color:var(--warn)"><div class="code" style="background:#f7e3c2;color:#92400e">BOUND</div>${hit.join('；')}</div>` : '');
    return;
  }
  badge.textContent = `${errs.length} 问题`;
  badge.className = 'badge err';
  box.innerHTML = errs.map((e) => {
    let detail = '';
    if (e.code === 'INFEASIBLE_INTERVAL') {
      detail = `<details open><summary>区间可达长度</summary><table>
        <tr><th>目标 T</th><th>最小可达</th><th>最大可达</th></tr>
        <tr><td>${fmt(e.targetLength, 6)}</td><td>${fmt(e.minLength, 6)}</td><td>${fmt(e.maxLength, 6)}</td></tr>
      </table></details>`;
    }
    const loc = e.path ? `<div class="loc">位置：${escapeHtml(e.path)}</div>` : '';
    return `<div class="error-item"><span class="code">${escapeHtml(e.code || 'ERROR')}</span><div>${escapeHtml(e.message)}</div>${loc}${detail}</div>`;
  }).join('');
}

function escapeHtml(s) {
  return String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
}

/* ---------------- 缺口距离编辑 + 配对列表 ---------------- */

function renderNotchEditor() {
  const root = $('#notch-editor');
  if (!state.draft) return;
  const col = (sideKey, title, color) => {
    const side = state.draft[sideKey];
    const L = polylineLength(side.points);
    const rows = (side.notches || []).map((n) => {
      const bad = !Number.isFinite(n.distance) || n.distance < -1e-9 || n.distance > L + 1e-9;
      return `<label class="notch-row"><span class="nid" style="color:${color}">${escapeHtml(n.id)}</span>
        <input type="number" step="any" data-notch-dist-side="${sideKey}" data-notch-dist-id="${escapeHtml(n.id)}"
          value="${Number.isFinite(n.distance) ? n.distance : ''}" class="${bad ? 'invalid' : ''}"
          title="${sideKey} 侧弧长 distance（单位与坐标相同）；改轮廓后保留原值，越界需显式重绑"></label>`;
    }).join('');
    return `<div class="notch-col"><h4>${title}（总长 ${fmt(L, 3)}）</h4>${rows}</div>`;
  };
  root.innerHTML = col('a', 'A 缺口 distance', 'var(--a)') + col('b', 'B 缺口 distance', 'var(--b)');
}

function renderMatchList() {
  const root = $('#match-list');
  $('#match-count').textContent = state.draft?.matches?.length ? `（${state.draft.matches.length}）` : '';
  if (!state.draft) return;
  const aOptions = (selected) => state.draft.a.notches.map((n) =>
    `<option value="${escapeHtml(n.id)}"${n.id === selected ? ' selected' : ''}>${escapeHtml(n.id)} @${fmt(n.distance, 2)}</option>`).join('');
  const bOptions = (selected) => state.draft.b.notches.map((n) =>
    `<option value="${escapeHtml(n.id)}"${n.id === selected ? ' selected' : ''}>${escapeHtml(n.id)} @${fmt(n.distance, 2)}</option>`).join('');
  root.innerHTML = (state.draft.matches || []).map((m, i) => `
    <div class="match-row" data-match-index="${i}">
      <select data-match-field="a" data-match-index="${i}" aria-label="A 缺口">${aOptions(m.a)}</select>
      <span class="match-arrow" title="配对方向由顶部 direction 决定">⇄</span>
      <select data-match-field="b" data-match-index="${i}" aria-label="B 缺口">${bOptions(m.b)}</select>
      <button type="button" class="icon-btn" data-del-match="${i}" title="删除该配对">✕</button>
    </div>`).join('') || '<p class="muted">尚无配对（必须包含两侧端点，否则校验报错）。</p>';
}

/* ---------------- 分段比例表 ---------------- */

function ratioColor(r, minR, maxR) {
  if (!Number.isFinite(r)) return '#cbd5e1';
  const pos = Number.isFinite(minR) && Number.isFinite(maxR) && maxR > minR
    ? Math.min(1, Math.max(0, (r - minR) / (maxR - minR))) : 0.5;
  const hue = Math.round(210 - 200 * pos); // 下界蓝 → 中部绿 → 上界橙红
  return `hsl(${hue}, 68%, 45%)`;
}

function segmentCalcHtml(i) {
  const s = state.draft.b.segments[i];
  const planSegs = state.candidate?.errors?.length === 0 ? state.candidate.segments : [];
  const ps = planSegs[i];
  if (!ps) return '<span class="calc muted">—</span>';
  return `<span class="ratio-swatch" style="background:${ratioColor(ps.ratio, s.minRatio, s.maxRatio)}"></span>` +
    `<span class="calc">${fmt(ps.ratio, 4)}<br>${fmt(ps.targetLength, 4)}</span>` +
    (ps.atLowerBound ? ' <span class="hit" title="触及 minRatio 下界">▼</span>' : '') +
    (ps.atUpperBound ? ' <span class="hit" title="触及 maxRatio 上界">▲</span>' : '');
}

/** 打字编辑后只更新计算列，不重建输入框（保持焦点）。 */
function updateSegmentCalcCells() {
  if (!state.draft) return;
  (state.draft.b.segments || []).forEach((_, i) => {
    const td = $('#segment-tbody')?.querySelector?.(`td[data-calc-i="${i}"]`);
    if (td) td.innerHTML = segmentCalcHtml(i);
  });
}

function renderSegmentTable() {
  const tbody = $('#segment-tbody');
  if (!state.draft) return;
  tbody.innerHTML = (state.draft.b.segments || []).map((s, i) => {
    const input = (field, val, step) =>
      `<input type="number" step="${step}" data-seg-i="${i}" data-seg-field="${field}" value="${Number.isFinite(val) ? val : ''}"
        class="${Number.isFinite(val) ? '' : 'invalid'}" aria-label="段 ${i} ${field}">`;
    return `<tr>
      <td>${i}</td>
      <td>${fmt(s.from, 2)}→${fmt(s.to, 2)}</td>
      <td>${fmt((Number.isFinite(s.to) && Number.isFinite(s.from)) ? s.to - s.from : NaN, 3)}</td>
      <td>${input('minRatio', s.minRatio, '0.01')}</td>
      <td>${input('maxRatio', s.maxRatio, '0.01')}</td>
      <td>${input('preferredRatio', s.preferredRatio, '0.05')}</td>
      <td>${input('weight', s.weight, '0.1')}</td>
      <td data-calc-i="${i}">${segmentCalcHtml(i)}</td>
    </tr>`;
  }).join('');
}

function renderVersions() {
  const box = $('#version-list');
  const versions = state.server?.versions || [];
  if (!versions.length) { box.innerHTML = '<p class="muted">暂无服务端版本。</p>'; return; }
  const currentId = state.applied?.versionId;
  box.innerHTML = [...versions].reverse().map((v) => `
    <button type="button" class="version-row${v.id === currentId ? ' current' : ''}" data-version-id="${escapeHtml(v.id)}">
      <span class="vseq">v${v.seq}</span>${escapeHtml(v.label || '')}
      <span class="vtime">${escapeHtml(v.savedAt || '')} · direction=${escapeHtml(v.direction || '?')} · ${v.segmentCount ?? '?'} 段${v.id === currentId ? ' · 当前' : ''}</span>
    </button>`).join('');
}

/* ---------------- SVG 渲染 ---------------- */

function viewBoxFor(points) {
  let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
  for (const p of points) {
    if (!Array.isArray(p) || !Number.isFinite(p[0]) || !Number.isFinite(p[1])) continue;
    minX = Math.min(minX, p[0]); maxX = Math.max(maxX, p[0]);
    minY = Math.min(minY, p[1]); maxY = Math.max(maxY, p[1]);
  }
  if (!Number.isFinite(minX)) { minX = 0; minY = 0; maxX = 10; maxY = 10; }
  const span = Math.max(maxX - minX, maxY - minY, 1);
  const pad = Math.max(0.9, 0.12 * span);
  return { minX: minX - pad, minY: minY - pad, w: maxX - minX + 2 * pad, h: maxY - minY + 2 * pad, unit: Math.max(0.22, (maxX - minX + 2 * pad) / 42) };
}

function pathD(points) {
  return points.map((p, i) => `${i === 0 ? 'M' : 'L'}${fmt(p[0], 4)} ${fmt(p[1], 4)}`).join(' ');
}

function tangentAt(points, d) {
  const info = pointAtDistance(points, d);
  const i = Math.min(info.segmentIndex + 1, points.length - 1);
  const p0 = points[i - 1] || points[0];
  const p1 = points[i] || points[points.length - 1];
  const len = Math.hypot(p1[0] - p0[0], p1[1] - p0[1]) || 1;
  return { tx: (p1[0] - p0[0]) / len, ty: (p1[1] - p0[1]) / len };
}

function renderSideSvg(side) {
  const svg = side === 'a' ? svgA : svgB;
  const seam = state.draft;
  const sideData = seam[side];
  const points = sideData.points || [];
  const vb = viewBoxFor(points);
  svg.setAttribute('viewBox', `${vb.minX} ${vb.minY} ${vb.w} ${vb.h}`);
  const u = vb.unit; // 随 viewBox 宽度自适应的手柄尺寸（用户单位）
  // viewBox 按 meet 缩放：测得屏幕像素/用户单位，把期望的屏幕 px 尺寸换算回用户单位，
  // 保证描边/字号在不同面板宽度下视觉一致（所有动态尺寸都用 presentation 属性）。
  const rect = svg.getBoundingClientRect();
  const scale = Math.min((rect.width || 520) / vb.w, (rect.height || 330) / vb.h) || 1;
  const su = (screenPx) => screenPx / scale;
  const L = polylineLength(points);
  const marker = computeMarker();
  const view = currentView();

  let html = '';

  // 底衬整条折线
  html += `<path class="edge-base ${side}" d="${pathD(points)}" stroke-width="${fmt(u * 0.17, 3)}"/>`;

  if (side === 'a') {
    // A 的配对区间着色（区间长度即求解目标 T）。
    const knots = view.plan?.knots || [];
    if (knots.length >= 2) {
      for (let i = 0; i < knots.length - 1; i++) {
        const k0 = knots[i], k1 = knots[i + 1];
        const pts = slicePolyline(points, k0.aDistance, k1.aDistance);
        const hl = !!marker && marker.dA >= k0.aDistance - 1e-9 && marker.dA <= k1.aDistance + 1e-9;
        const stroke = hl ? '#d97706' : (i % 2 ? 'rgba(59,91,219,.42)' : 'rgba(59,91,219,.62)');
        const width = hl ? u * 0.3 : u * 0.17;
        const opacity = hl ? 0.95 : 0.55;
        html += `<path class="interval-path" d="${pathD(pts)}" stroke="${stroke}" stroke-width="${fmt(width, 3)}" opacity="${opacity}"><title>A 区间 ${i}：aDistance [${fmt(k0.aDistance, 2)}, ${fmt(k1.aDistance, 2)}]</title></path>`;
      }
    }
  } else {
    // B 的每个细分段按求解 ratio 着色；非法候选时中性显示原细分。
    const planSegs = view.plan?.segments || [];
    const rawSegs = sideData.segments || [];
    const hlIndex = marker ? planSegs.findIndex((s) => marker.dB >= s.from - 1e-9 && marker.dB <= s.to + 1e-9) : -1;
    rawSegs.forEach((s, i) => {
      const ps = planSegs[i];
      let stroke = '#cbd5e1';
      if (ps) stroke = ratioColor(ps.ratio, s.minRatio, s.maxRatio);
      const pts = slicePolyline(points, s.from, s.to);
      const hl = i === hlIndex;
      html += `<path class="seg-path${hl ? ' highlight' : ''}" d="${pathD(pts)}" stroke="${hl ? '#f59e0b' : stroke}" stroke-width="${fmt(hl ? u * 0.32 : u * 0.19, 3)}">
        <title>B 段 #${i}：原 [${fmt(s.from, 2)}, ${fmt(s.to, 2)}] d=${fmt(s.to - s.from, 3)}` +
        (ps ? `；ratio=${fmt(ps.ratio, 4)}；新长=${fmt(ps.targetLength, 4)}` : '（候选非法，未求解）') + `</title></path>`;
      if (ps && (s.to - s.from) >= 1.6) {
        const mid = pointAtDistance(points, (s.from + s.to) / 2);
        html += `<text class="seg-label" x="${fmt(mid.x, 3)}" y="${fmt(mid.y - u * 0.55, 3)}" text-anchor="middle"
          font-size="${fmt(su(11), 3)}" stroke="#fcfdff" stroke-width="${fmt(su(3), 3)}" paint-order="stroke">${fmt(ps.ratio, 2)}</text>`;
      }
    });
    // 细分边界小刻线
    const bounds = new Set();
    rawSegs.forEach((s) => { bounds.add(Number(s.from)); bounds.add(Number(s.to)); });
    for (const b of bounds) {
      if (!Number.isFinite(b)) continue;
      const bp = Math.min(Math.max(b, 0), L);
      const p = pointAtDistance(points, bp);
      const tg = tangentAt(points, bp);
      const nx = -tg.ty, ny = tg.tx;
      const h = u * 0.8;
      html += `<line class="sub-tick" x1="${fmt(p.x - nx * h, 3)}" y1="${fmt(p.y - ny * h, 3)}" x2="${fmt(p.x + nx * h, 3)}" y2="${fmt(p.y + ny * h, 3)}"
        stroke-width="${fmt(u * 0.12, 3)}"><title>B 细分边界 d=${fmt(b, 2)}</title></line>`;
    }
  }

  // 缺口（菱形拖柄 + 垂直缺口刻痕）
  const pairedIds = new Set((seam.matches || []).map((m) => (side === 'a' ? m.a : m.b)));
  for (const n of sideData.notches || []) {
    const d = Number.isFinite(n.distance) ? n.distance : 0;
    const outOfRange = !Number.isFinite(n.distance) || n.distance < -1e-9 || n.distance > L + 1e-9;
    const posD = Math.min(Math.max(d, 0), L);
    const p = pointAtDistance(points, posD);
    const tg = tangentAt(points, posD);
    const nx = -tg.ty, ny = tg.tx;
    const cut = u * 1.25;
    const isPaired = pairedIds.has(n.id);
    html += `<line x1="${fmt(p.x - nx * cut, 3)}" y1="${fmt(p.y - ny * cut, 3)}" x2="${fmt(p.x + nx * cut, 3)}" y2="${fmt(p.y + ny * cut, 3)}"
        stroke="${outOfRange ? '#b91c1c' : (side === 'a' ? '#3b5bdb' : '#0d9488')}" stroke-width="${fmt(u * 0.22, 3)}" stroke-linecap="round" opacity="0.85"/>`;
    html += `<g class="notch-handle${isPaired ? ' paired' : ''}${outOfRange ? ' bad' : ''}" data-notch-side="${side}" data-notch-id="${escapeHtml(n.id)}" transform="translate(${fmt(p.x, 4)} ${fmt(p.y, 4)})">
      <circle r="${fmt(u * 2.1, 3)}" fill="transparent"/>
      <path class="notch-diamond" d="M0 ${fmt(-u, 3)} L${fmt(u, 3)} 0 L0 ${fmt(u, 3)} L${fmt(-u, 3)} 0 Z"
        fill="${outOfRange ? '#fecaca' : (isPaired ? (side === 'a' ? '#c7d2fe' : '#b2dfdb') : '#ffffff')}"
        stroke="${outOfRange ? '#b91c1c' : '#334155'}" stroke-width="${fmt(u * 0.16, 3)}"/>
      <text class="notch-label" x="${fmt(u * 1.5, 3)}" y="${fmt(-u * 1.1, 3)}"
        font-size="${fmt(su(12.5), 3)}" stroke="#fcfdff" stroke-width="${fmt(su(3.5), 3)}" paint-order="stroke">${escapeHtml(n.id)}${outOfRange ? ' ⚠越界' : ''}
        <tspan class="notch-dist" x="${fmt(u * 1.5, 3)}" dy="${fmt(u * 1.35, 3)}" font-size="${fmt(su(10), 3)}">d=${fmt(n.distance, 2)}</tspan></text>
      <title>${side} 缺口 ${n.id} distance=${n.distance}${outOfRange ? `（越界，边长 ${fmt(L, 3)}）` : ''}；拖动到对侧缺口可配对</title>
    </g>`;
  }

  // 顶点（改轮廓拖柄）
  points.forEach((p, i) => {
    if (!Array.isArray(p) || !Number.isFinite(p[0]) || !Number.isFinite(p[1])) return;
    const s = u * 0.62;
    html += `<g class="vertex-handle" data-vertex-side="${side}" data-vertex-index="${i}" transform="translate(${fmt(p[0], 4)} ${fmt(p[1], 4)})">
      <rect x="${fmt(-s, 3)}" y="${fmt(-s, 3)}" width="${fmt(2 * s, 3)}" height="${fmt(2 * s, 3)}" rx="${fmt(s * 0.22, 3)}" stroke-width="${fmt(u * 0.14, 3)}"/>
      <title>${side}.points[${i}] = (${fmt(p[0], 3)}, ${fmt(p[1], 3)})；拖动修改轮廓（缺口 distance 不变）</title>
    </g>`;
  });

  // 拾取热区（整条折线的宽透明描边）
  html += `<path class="pick-hit" d="${pathD(points)}" stroke-width="${fmt(su(22), 3)}"/>`;

  // 联动映射标记（SMIL 原生脉冲，尺寸用用户单位随 viewBox 缩放）
  if (marker) {
    const dThis = side === 'a' ? marker.dA : marker.dB;
    const p = pointAtDistance(points, Math.min(Math.max(dThis, 0), L));
    html += `<g class="map-marker" transform="translate(${fmt(p.x, 4)} ${fmt(p.y, 4)})">
      <circle class="pulse" r="${fmt(u * 0.9, 3)}" stroke="#d97706" stroke-width="${fmt(su(2), 3)}" fill="none" opacity="0.9">
        <animate attributeName="r" from="${fmt(u * 0.9, 3)}" to="${fmt(u * 2.8, 3)}" dur="1.4s" repeatCount="indefinite"/>
        <animate attributeName="opacity" from="0.9" to="0" dur="1.4s" repeatCount="indefinite"/>
      </circle>
      <circle class="ring" r="${fmt(u * 0.95, 3)}" stroke="#d97706" stroke-width="${fmt(su(2), 3)}" fill="none"/>
      <circle class="core" r="${fmt(u * 0.55, 3)}" fill="#f59e0b" stroke="#ffffff" stroke-width="${fmt(su(1.6), 3)}"/>
      <text x="${fmt(u * 1.2, 3)}" y="${fmt(-u * 1.4, 3)}"
        font-size="${fmt(su(12), 3)}" stroke="#fffbeb" stroke-width="${fmt(su(3), 3)}" paint-order="stroke">${side === 'a' ? 'A' : 'B'} d=${fmt(dThis, 2)}</text>
    </g>`;
  }

  svg.innerHTML = html;

  const meta = $(`#meta-${side}`);
  const notchCount = (sideData.notches || []).length;
  const segCount = side === 'b' ? (sideData.segments || []).length : '';
  meta.textContent = `总长 ${fmt(L, 3)} · ${points.length} 点 · ${notchCount} 缺口${side === 'b' ? ` · ${segCount} 细分段` : ''}${marker ? ` · 映射${marker.kind === 'candidate' ? '（候选预览）' : ''}` : ''}`;
}

function renderSvgs() {
  if (!state.draft) return;
  renderSideSvg('a');
  renderSideSvg('b');
}

function renderReadouts() {
  const ra = $('#readout-a');
  const rb = $('#readout-b');
  if (!state.draft) return;
  const La = polylineLength(state.draft.a.points);
  const Lb = polylineLength(state.draft.b.points);
  const marker = computeMarker();
  const view = currentView();
  if (marker) {
    const tag = marker.kind === 'candidate' ? '候选预览' : `v${state.applied?.seq ?? '?'}`;
    ra.innerHTML = `[${tag}] 选中 A 弧长 <b>d=${fmt(marker.dA, 3)}</b> / ${fmt(La, 3)}  →  对应 B 弧长 <b>d=${fmt(marker.dB, 3)}</b> / ${fmt(Lb, 3)}（${state.draft.direction}）`;
    rb.innerHTML = `[${tag}] B 侧对应位置 <b>d=${fmt(marker.dB, 3)}</b>；在 B 上移动/点击同样可反查 A（两侧互逆）。`;
  } else if (view.kind === 'invalid') {
    ra.textContent = `草稿非法，映射已停用（保留上次成功方案 v${state.applied?.seq ?? '?'}，不在新轮廓上绘制旧映射）。A 总长 ${fmt(La, 3)}`;
    rb.textContent = `B 总长 ${fmt(Lb, 3)}；请修复右侧校验错误后再查看联动。`;
  } else {
    ra.textContent = `A 边总长 ${fmt(La, 3)}：在折线上移动指针选择位置（点击钉住，点空白取消）。`;
    rb.textContent = `B 边总长 ${fmt(Lb, 3)}：联动高亮对侧位置；也可直接在 B 上查询。`;
  }
}

/* ---------------- 坐标换算与指针交互 ---------------- */

function clientToSvg(svg, clientX, clientY) {
  const ctm = svg.getScreenCTM();
  if (!ctm) return { x: 0, y: 0 };
  const pt = new DOMPoint(clientX, clientY).matrixTransform(ctm.inverse());
  return { x: pt.x, y: pt.y };
}

function scheduleHover(side, event) {
  state.hover = { side, clientX: event.clientX, clientY: event.clientY };
  if (state.rafPending) return;
  state.rafPending = true;
  requestAnimationFrame(() => {
    state.rafPending = false;
    const h = state.hover;
    if (!h || state.dragVertex) return;
    const svg = h.side === 'a' ? svgA : svgB;
    const p = clientToSvg(svg, h.clientX, h.clientY);
    const d = distanceFromPoint(state.draft[h.side].points, p.x, p.y);
    state.hover = { side: h.side, distance: d };
    renderSvgs();
    renderReadouts();
  });
}

function bindSvgInteractions(svg, side) {
  svg.addEventListener('pointerdown', (e) => {
    const notchEl = e.target.closest?.('[data-notch-id]');
    const vertexEl = e.target.closest?.('[data-vertex-index]');
    if (notchEl) {
      e.preventDefault();
      state.dragNotch = {
        fromSide: notchEl.dataset.notchSide,
        fromId: notchEl.dataset.notchId,
        x: e.clientX, y: e.clientY,
      };
      window.addEventListener('pointermove', onNotchDragMove);
      window.addEventListener('pointerup', onNotchDragUp, { once: true });
      renderDragLayer();
      return;
    }
    if (vertexEl) {
      e.preventDefault();
      state.dragVertex = { side, index: Number(vertexEl.dataset.vertexIndex) };
      state.vertexJustDragged = false;
      try { svg.setPointerCapture(e.pointerId); } catch { /* 某些浏览器对已释放指针报错，忽略 */ }
    }
  });

  svg.addEventListener('pointermove', (e) => {
    if (state.dragVertex && state.dragVertex.side === side) {
      const p = clientToSvg(svg, e.clientX, e.clientY);
      const pts = state.draft[side].points;
      if (pts[state.dragVertex.index]) {
        pts[state.dragVertex.index] = [Number(p.x.toFixed(4)), Number(p.y.toFixed(4))];
        state.vertexJustDragged = true;
        refreshCandidate();
      }
      return;
    }
    if (state.dragNotch) return;
    scheduleHover(side, e);
  });

  const endVertex = (e) => {
    if (state.dragVertex && state.dragVertex.side === side) {
      try { svg.releasePointerCapture(e.pointerId); } catch { /* ignore */ }
      state.dragVertex = null;
      setTimeout(() => { state.vertexJustDragged = false; }, 0);
    }
  };
  svg.addEventListener('pointerup', endVertex);
  svg.addEventListener('pointercancel', endVertex);
  svg.addEventListener('pointerleave', () => {
    if (!state.dragVertex) { state.hover = null; renderSvgs(); renderReadouts(); }
  });

  svg.addEventListener('click', (e) => {
    if (state.vertexJustDragged) return;
    if (e.target.closest?.('[data-notch-id],[data-vertex-index]')) return;
    const p = clientToSvg(svg, e.clientX, e.clientY);
    const d = distanceFromPoint(state.draft[side].points, p.x, p.y);
    state.pinned = { side, distance: d };
    state.hover = null;
    renderSvgs();
    renderReadouts();
  });
}

/* ---------------- 缺口跨边拖动配对 ---------------- */

function renderDragLayer() {
  const dn = state.dragNotch;
  if (!dn) { dragLayer.innerHTML = ''; return; }
  const src = document.querySelector(`[data-notch-side="${dn.fromSide}"][data-notch-id="${cssEsc(dn.fromId)}"]`);
  let x0 = dn.x, y0 = dn.y;
  if (src) {
    const r = src.getBoundingClientRect();
    x0 = r.left + r.width / 2; y0 = r.top + r.height / 2;
  }
  dragLayer.innerHTML =
    `<line class="drag-line" x1="${x0}" y1="${y0}" x2="${dn.x}" y2="${dn.y}"/>` +
    `<circle class="drag-dot" cx="${dn.x}" cy="${dn.y}" r="6"/>`;
}

function onNotchDragMove(e) {
  if (!state.dragNotch) return;
  state.dragNotch.x = e.clientX;
  state.dragNotch.y = e.clientY;
  renderDragLayer();
}

function onNotchDragUp(e) {
  window.removeEventListener('pointermove', onNotchDragMove);
  const dn = state.dragNotch;
  state.dragNotch = null;
  dragLayer.innerHTML = '';
  if (!dn) return;
  const targetEl = document.elementFromPoint(e.clientX, e.clientY)?.closest?.('[data-notch-id]');
  if (!targetEl) { toast('未放到缺口上，配对未改动'); return; }
  const targetSide = targetEl.dataset.notchSide;
  const targetId = targetEl.dataset.notchId;
  if (targetSide === dn.fromSide) { toast('缺口配对必须拖到另一侧（A ↔ B）的缺口'); return; }
  applyPairing(dn.fromSide, dn.fromId, targetSide, targetId);
}

function applyPairing(fromSide, fromId, toSide, toId) {
  const aId = fromSide === 'a' ? fromId : toId;
  const bId = fromSide === 'b' ? fromId : toId;
  const m = state.draft.matches;
  // 显式替换涉及这两个缺口的旧配对（唯一性由核心校验兜底）。
  state.draft.matches = m.filter((x) => x.a !== aId && x.b !== bId);
  state.draft.matches.push({ a: aId, b: bId });
  refreshCandidate();
  const ok = state.candidate.errors.length === 0;
  toast(ok ? `候选配对已更新：${aId} ↔ ${bId}（有效，待应用）` : `候选配对已更新但当前校验有问题，见右侧位置提示`);
}

/* ---------------- 应用 / 撤销 / 重做 / 重载 ---------------- */

function snapshotApplied() {
  return {
    seam: clone(state.applied.seam),
    plan: state.applied.plan,
    versionId: state.applied.versionId,
    seq: state.applied.seq,
    label: state.applied.label,
  };
}

async function applyCandidate() {
  if (!isDirty() || !state.candidate || state.candidate.errors.length > 0) return;
  state.history.push(snapshotApplied());
  state.redo = [];
  const seam = clone(state.draft);
  const plan = state.candidate;
  state.applied = { seam, plan, versionId: null, seq: null, label: '本地应用 · 保存中…' };
  state.draft = clone(seam);
  state.candidate = fitSeam(state.draft);
  renderAll();
  try {
    const data = await api('POST', '/api/versions', { seam, label: `工作台应用 #${state.history.length}` });
    const rec = data.version;
    state.applied.versionId = rec.id;
    state.applied.seq = rec.seq;
    state.applied.label = rec.label;
    state.server = await api('GET', '/api/state');
    renderAll();
    toast(`已应用并保存为服务端版本 v${rec.seq}`);
  } catch (e) {
    state.applied.label = '本地已应用 · 服务端保存失败';
    renderAll();
    toast(`已在本地应用，但服务端保存失败：${e.message}`, 'error');
  }
}

async function undo() {
  if (!state.history.length) return;
  state.redo.push(snapshotApplied());
  const prev = state.history.pop();
  state.applied = prev;
  state.draft = clone(prev.seam);
  state.candidate = fitSeam(state.draft);
  renderAll();
  if (prev.versionId) api('POST', '/api/restore', { id: prev.versionId }).catch(() => {});
  toast(`已撤销，回到 v${prev.seq ?? '?'}（${prev.label || ''}）`);
}

async function redo() {
  if (!state.redo.length) return;
  state.history.push(snapshotApplied());
  const next = state.redo.pop();
  state.applied = next;
  state.draft = clone(next.seam);
  state.candidate = fitSeam(state.draft);
  renderAll();
  if (next.versionId) api('POST', '/api/restore', { id: next.versionId }).catch(() => {});
  toast(`已重做，恢复 v${next.seq ?? '?'}`);
}

async function discardCandidate() {
  if (!isDirty()) return;
  state.draft = clone(state.applied.seam);
  state.pinned = null;
  state.hover = null;
  refreshCandidate();
  toast(`已放弃候选，恢复上次成功方案 v${state.applied.seq ?? '?'}`);
}

async function reloadFromServer() {
  try {
    const data = await api('GET', '/api/state');
    state.server = data;
    const cur = data.current;
    state.applied = { seam: clone(cur.seam), plan: cur.plan, versionId: cur.id, seq: cur.seq, label: cur.label };
    state.draft = clone(cur.seam);
    state.history = [];
    state.redo = [];
    state.pinned = null;
    state.hover = null;
    refreshCandidate();
    toast(`已重载服务端当前版本 v${cur.seq}`);
  } catch (e) {
    toast(`重载失败：${e.message}`, 'error');
  }
}

async function loadVersion(id) {
  try {
    const data = await api('GET', `/api/versions/${encodeURIComponent(id)}`);
    const rec = data.version;
    state.history.push(snapshotApplied());
    state.redo = [];
    state.applied = { seam: clone(rec.seam), plan: rec.plan, versionId: rec.id, seq: rec.seq, label: rec.label };
    state.draft = clone(rec.seam);
    state.pinned = null;
    refreshCandidate();
    api('POST', '/api/restore', { id }).catch(() => {});
    state.server = await api('GET', '/api/state');
    renderVersions();
    toast(`已载入版本 v${rec.seq}（可用撤销返回）`);
  } catch (e) {
    toast(`载入版本失败：${e.message}`, 'error');
  }
}

/* ---------------- 事件绑定 ---------------- */

function bindControls() {
  $('#btn-apply').addEventListener('click', applyCandidate);
  $('#btn-discard').addEventListener('click', discardCandidate);
  $('#btn-undo').addEventListener('click', undo);
  $('#btn-redo').addEventListener('click', redo);
  $('#btn-reload').addEventListener('click', reloadFromServer);

  $('#direction-select').addEventListener('change', (e) => {
    state.draft.direction = e.target.value;
    refreshCandidate();
  });

  // 分段比例/权重编辑（事件委托；只刷新反馈与计算列，不重建输入框以保持焦点）
  $('#segment-tbody').addEventListener('input', (e) => {
    const input = e.target.closest('input[data-seg-field]');
    if (!input) return;
    const i = Number(input.dataset.segI);
    const field = input.dataset.segField;
    const raw = input.value.trim();
    state.draft.b.segments[i][field] = raw === '' ? null : Number(raw);
    input.classList.toggle('invalid', raw === '' || !Number.isFinite(Number(raw)));
    refreshFeedback();
  });

  // 缺口 distance 编辑（同理不重建缺口编辑器）
  $('#notch-editor').addEventListener('input', (e) => {
    const input = e.target.closest('input[data-notch-dist-side]');
    if (!input) return;
    const side = input.dataset.notchDistSide;
    const id = input.dataset.notchDistId;
    const n = state.draft[side].notches.find((x) => x.id === id);
    if (!n) return;
    n.distance = input.value.trim() === '' ? null : Number(input.value);
    const L = polylineLength(state.draft[side].points);
    input.classList.toggle('invalid', !Number.isFinite(n.distance) || n.distance < -1e-9 || n.distance > L + 1e-9);
    refreshFeedback();
  });

  // 配对下拉改配 / 删除
  $('#match-list').addEventListener('change', (e) => {
    const sel = e.target.closest('select[data-match-field]');
    if (!sel) return;
    const i = Number(sel.dataset.matchIndex);
    const field = sel.dataset.matchField;
    state.draft.matches[i][field] = sel.value;
    refreshCandidate();
  });
  $('#match-list').addEventListener('click', (e) => {
    const btn = e.target.closest('[data-del-match]');
    if (!btn) return;
    const i = Number(btn.dataset.delMatch);
    state.draft.matches.splice(i, 1);
    refreshCandidate();
    toast('已删除配对（候选）；端点缺失/单调问题会在右侧提示');
  });
  $('#match-list').addEventListener('mouseover', (e) => {
    const row = e.target.closest('.match-row');
    if (!row) return;
    const i = Number(row.dataset.matchIndex);
    const m = state.draft.matches[i];
    if (!m) return;
    $$(`[data-notch-id="${cssEsc(m.a)}"]`, svgA).forEach((g) => g.classList.add('pair-focus'));
    $$(`[data-notch-id="${cssEsc(m.b)}"]`, svgB).forEach((g) => g.classList.add('pair-focus'));
    row.classList.add('focus');
  });
  $('#match-list').addEventListener('mouseout', (e) => {
    const row = e.target.closest('.match-row');
    if (!row) return;
    $$('.notch-handle.pair-focus').forEach((g) => g.classList.remove('pair-focus'));
    row.classList.remove('focus');
  });

  // 版本载入
  $('#version-list').addEventListener('click', (e) => {
    const row = e.target.closest('.version-row[data-version-id]');
    if (row) loadVersion(row.dataset.versionId);
  });

  // 键盘快捷键
  window.addEventListener('keydown', (e) => {
    const typing = /^(INPUT|SELECT|TEXTAREA)$/.test(document.activeElement?.tagName || '');
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'z' && !typing) {
      e.preventDefault();
      if (e.shiftKey) redo(); else undo();
    } else if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'y' && !typing) {
      e.preventDefault();
      redo();
    } else if (e.key === 'Escape') {
      state.pinned = null;
      state.hover = null;
      if (state.dragNotch) { state.dragNotch = null; dragLayer.innerHTML = ''; window.removeEventListener('pointermove', onNotchDragMove); }
      renderSvgs(); renderReadouts();
    }
  });

  bindSvgInteractions(svgA, 'a');
  bindSvgInteractions(svgB, 'b');
}

/* ---------------- 启动 ---------------- */

async function init() {
  bindControls();
  try {
    const data = await api('GET', '/api/state');
    state.server = data;
    const cur = data.current;
    state.applied = { seam: clone(cur.seam), plan: cur.plan, versionId: cur.id, seq: cur.seq, label: cur.label };
    state.draft = clone(cur.seam);
    state.candidate = fitSeam(state.draft);
    renderAll();
  } catch (e) {
    $('#status-banner').className = 'banner banner-error';
    $('#status-banner').textContent =
      `无法连接 Node 服务（${e.message}）。请在仓库根目录运行 node server.mjs，然后打开 http://127.0.0.1:3000/ 。`;
    $('#error-list').innerHTML = `<div class="error-item"><span class="code">SERVER</span>工作台需要 server.mjs 提供 /api/state 与静态资源。</div>`;
  }
}

init();
