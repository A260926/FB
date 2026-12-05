/*
 * CutLab 工作台应用层：SVG 渲染 + 编辑交互 + 面板接线。
 * 所有领域计算来自 window.CutLab（js/cutlab-core.js，可独立测试）。
 * 本应用只呈现教学路径，不包含任何机器控制逻辑。
 */
(function () {
  'use strict';
  const C = window.CutLab;
  if (!C) {
    document.body.innerHTML = '<p style="padding:2rem;font-family:sans-serif">核心库 js/cutlab-core.js 未加载。</p>';
    return;
  }

  const $ = (sel, root) => (root || document).querySelector(sel);
  const $$ = (sel, root) => Array.from((root || document).querySelectorAll(sel));
  const clamp = C.clamp;

  /* ---------------- 状态 ---------------- */
  const state = {
    doc: null,
    plan: null,
    planError: null,
    tool: 'select',
    tab: 'issues',
    selectedContourId: null,
    selectedBridgeId: null,
    selectedHandle: null,
    view: { k: 5, tx: 120, ty: 320 }, // screen = k*world + (tx,ty)；sy = -k*wy + ty
    size: { w: 900, h: 640 },
    showKerf: true,
    showLabels: true,
    showArrows: true,
    showGrid: true,
    reversed: false,
    spaceDown: false,
    drag: null,
    rubber: null,
    preview: { active: false, playing: false, step: 0, t: 0, speed: 1, last: 0, raf: 0 },
    toastTimer: 0,
  };

  const svg = $('#svg');
  const canvasWrap = $('#canvasWrap');
  const jsonArea = $('#jsonArea');
  const jsonError = $('#jsonError');

  /* ---------------- 通用 UI ---------------- */
  function esc(s) {
    return String(s == null ? '' : s).replace(/[&<>"']/g, (ch) => ({
      '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;',
    }[ch]));
  }
  function toast(msg) {
    const el = $('#toast');
    el.textContent = msg;
    el.hidden = false;
    clearTimeout(state.toastTimer);
    state.toastTimer = setTimeout(() => { el.hidden = true; }, 2600);
  }
  function roleCN(role) {
    return role === 'outer' ? '外边界' : role === 'hole' ? '孔洞' : '双层嵌套轮廓';
  }
  function contourName(id) {
    const n = state.plan && state.plan.nodeById[id];
    if (n) return n.name;
    const c = state.doc && state.doc.contours.find((x) => x.id === id);
    return c ? c.name : id;
  }

  /* ---------------- 相机 ---------------- */
  function resize() {
    const w = canvasWrap.clientWidth;
    const h = canvasWrap.clientHeight;
    if (w > 10 && h > 10 && (w !== state.size.w || h !== state.size.h)) {
      state.size.w = w;
      state.size.h = h;
      renderCanvas();
    }
  }
  function pointerPx(e) {
    const r = svg.getBoundingClientRect();
    return { px: e.clientX - r.left, py: e.clientY - r.top };
  }
  function screenToWorld(px, py) {
    const { k, tx, ty } = state.view;
    return { x: (px - tx) / k, y: -(py - ty) / k };
  }
  function proj(p) {
    return { x: state.view.k * p.x + state.view.tx, y: -state.view.k * p.y + state.view.ty };
  }
  function zoomAt(px, py, factor) {
    const v = state.view;
    const wx = (px - v.tx) / v.k;
    const wy = -(py - v.ty) / v.k;
    v.k = clamp(v.k * factor, 0.15, 240);
    v.tx = px - v.k * wx;
    v.ty = py + v.k * wy;
  }
  function viewForBounds(b, padPx) {
    const W = state.size.w, H = state.size.h;
    const pad = padPx == null ? 64 : padPx;
    const k = Math.min((W - 2 * pad) / Math.max(b.w, 1e-6), (H - 2 * pad) / Math.max(b.h, 1e-6));
    return {
      k: clamp(k, 0.15, 240),
      tx: W / 2 - k * (b.x + b.w / 2),
      ty: H / 2 + k * (b.y + b.h / 2),
    };
  }
  function applyView(v) { state.view = v; renderCanvas(); }
  function fitAll() {
    if (!state.doc) return;
    applyView(viewForBounds(C.documentBounds(state.doc, 6), 70));
  }
  function flyToBounds(b) {
    const target = viewForBounds(b, 90);
    const from = { ...state.view };
    const t0 = performance.now();
    const dur = 380;
    cancelAnimationFrame(state._flyRaf);
    const frame = (now) => {
      const u = clamp((now - t0) / dur, 0, 1);
      const e = 1 - Math.pow(1 - u, 3);
      state.view.k = from.k + (target.k - from.k) * e;
      state.view.tx = from.tx + (target.tx - from.tx) * e;
      state.view.ty = from.ty + (target.ty - from.ty) * e;
      renderCanvas();
      if (u < 1) state._flyRaf = requestAnimationFrame(frame);
    };
    state._flyRaf = requestAnimationFrame(frame);
  }
  function locateContour(id) {
    const c = state.doc.contours.find((x) => x.id === id);
    if (!c) return;
    state.selectedContourId = id;
    state.selectedBridgeId = null;
    state.selectedHandle = null;
    flyToBounds(C.documentBounds({ contours: [c] }, 8));
    renderTabs();
  }

  /* ---------------- 规划刷新 ---------------- */
  function recompute() {
    try {
      state.plan = C.buildPlan(state.doc);
      state.planError = null;
    } catch (err) {
      state.planError = err.message; // 保留上一份可用规划，画布不塌
      console.error('[CutLab] plan failed:', err);
    }
    renderCanvas();
    renderTabs();
    updateBadge();
    renderTransport();
  }
  function resetPreview() {
    const p = state.preview;
    p.active = false; p.playing = false; p.step = 0; p.t = 0;
    if (p.raf) cancelAnimationFrame(p.raf);
    p.raf = 0;
  }

  /* ================= 画布渲染 ================= */
  function niceStep(raw) {
    const pow = Math.pow(10, Math.floor(Math.log10(raw)));
    const n = raw / pow;
    const m = n < 1.5 ? 1 : n < 3.5 ? 2 : n < 7.5 ? 5 : 10;
    return m * pow;
  }

  function gridHtml() {
    if (!state.showGrid) return '';
    const { w: W, h: H } = state.size;
    const tl = screenToWorld(0, 0);
    const br = screenToWorld(W, H);
    const x0 = Math.min(tl.x, br.x), x1 = Math.max(tl.x, br.x);
    const y0 = Math.min(tl.y, br.y), y1 = Math.max(tl.y, br.y);
    const step = niceStep(44 / state.view.k);
    const major = step * 5;
    const wMinor = 1 / state.view.k;
    let out = '';
    for (let x = Math.ceil(x0 / step) * step; x <= x1; x += step) {
      const isMajor = Math.abs(x / major - Math.round(x / major)) < 1e-6;
      const isAxis = Math.abs(x) < step * 0.5;
      out += `<line x1="${C.fmt(x)}" y1="${C.fmt(y0)}" x2="${C.fmt(x)}" y2="${C.fmt(y1)}" ` +
        `stroke="${isAxis ? '#b6bfd0' : isMajor ? '#d3d9e6' : '#e7eaf2'}" stroke-width="${isAxis ? 1.5 * wMinor : (isMajor ? 1.3 : 1) * wMinor}"/>`;
    }
    for (let y = Math.ceil(y0 / step) * step; y <= y1; y += step) {
      const isMajor = Math.abs(y / major - Math.round(y / major)) < 1e-6;
      const isAxis = Math.abs(y) < step * 0.5;
      out += `<line x1="${C.fmt(x0)}" y1="${C.fmt(y)}" x2="${C.fmt(x1)}" y2="${C.fmt(y)}" ` +
        `stroke="${isAxis ? '#b6bfd0' : isMajor ? '#d3d9e6' : '#e7eaf2'}" stroke-width="${isAxis ? 1.5 * wMinor : (isMajor ? 1.3 : 1) * wMinor}"/>`;
    }
    return out;
  }

  function currentStepId() {
    const p = state.preview;
    if (!p.active || !state.plan) return null;
    return state.plan.order[p.step] || null;
  }
  function nodeHasError(n) {
    return n.issues.some((iid) => {
      const iss = state.plan.issues.find((x) => x.id === iid);
      return iss && iss.severity === 'error';
    });
  }

  function renderCanvas() {
    if (!state.doc) return;
    const W = state.size.w, H = state.size.h;
    svg.setAttribute('viewBox', `0 0 ${W} ${H}`);
    svg.classList.toggle('tool-bridge', state.tool === 'bridge');
    svg.classList.toggle('tool-zoom', state.tool === 'zoom');
    svg.classList.toggle('panning', !!state.drag && state.drag.kind === 'pan');

    if (!state.plan) {
      svg.innerHTML = `<rect width="${W}" height="${H}" fill="#f7f8fb"/>` +
        `<text x="${W / 2}" y="${H / 2}" text-anchor="middle" font-size="15" fill="#dc2626" font-family="sans-serif">` +
        `当前几何无法计算：${esc(state.planError || '未知错误')}（可在“数据 / JSON”页修改）</text>`;
      return;
    }
    const plan = state.plan;
    const v = state.view;
    const activeId = currentStepId();
    const dimOf = (id) => (activeId && activeId !== id ? 0.32 : 1);

    let html = `<g id="world" transform="matrix(${v.k} 0 0 ${-v.k} ${v.tx} ${v.ty})">`;
    html += gridHtml();

    /* 材料填充：按深度升序绘制，偶数层木色、奇数层镂空色，嵌套岛自然覆盖 */
    html += '<g id="fills">';
    const byDepth = plan.nodes.slice().sort((a, b) => a.depth - b.depth || a.index - b.index);
    for (const n of byDepth) {
      const d = C.contourToSvgD(n.rawSegments);
      const fill = n.depth % 2 === 0 ? '#f3e4c6' : '#e8edf5';
      html += `<path d="${d}" fill="${fill}" fill-opacity="0.95" data-contour-id="${n.id}" opacity="${dimOf(n.id)}"/>`;
    }
    html += '</g>';

    /* 切缝带（宽度 = kerf，世界单位）+ 留桥材料段 */
    html += '<g id="kerf-layer">';
    if (state.showKerf) {
      for (const n of plan.nodes) {
        if (!n.view) continue;
        const bad = nodeHasError(n);
        const band = bad ? '#ef4444' : '#f59e0b';
        const op = bad ? 0.2 : 0.3;
        for (const run of n.view.runs.cutRuns) {
          if (run.length < 2) continue;
          html += `<path d="${C.polylineToSvgD(run)}" fill="none" stroke="${band}" stroke-opacity="${op}" ` +
            `stroke-width="${Math.max(plan.kerf, 1e-6)}" stroke-linejoin="round" stroke-linecap="butt" ` +
            `data-contour-id="${n.id}" opacity="${dimOf(n.id)}"/>`;
        }
        const ow = 1.7 / v.k; // 约 1.7px 的描边外扩（世界单位）
        n.bridges.forEach((b, bi) => {
          const run = n.view.runs.bridgeRuns[bi];
          if (!run || run.length < 2) return;
          const d = C.polylineToSvgD(run);
          const sel = state.selectedBridgeId === b.id;
          html += `<path d="${d}" fill="none" stroke="#92400e" stroke-opacity="0.9" ` +
            `stroke-width="${plan.kerf + 2 * ow}" stroke-linecap="round" data-bridge-id="${b.id}"/>`;
          html += `<path d="${d}" fill="none" stroke="${sel ? '#fde68a' : '#fbbf24'}" stroke-opacity="0.98" ` +
            `stroke-width="${Math.max(plan.kerf, 1e-6)}" stroke-linecap="butt" data-bridge-id="${b.id}"/>`;
          html += `<path d="${d}" class="hit-bridge" stroke-width="${Math.max(15 / v.k, plan.kerf + 4 * ow)}" data-bridge-id="${b.id}"/>`;
        });
      }
    }
    html += '</g>';

    /* 刀路中心线（扣除留桥区间）+ 方向箭头 */
    html += '<g id="path-layer">';
    for (const n of plan.nodes) {
      if (!n.view) continue;
      const bad = nodeHasError(n);
      const color = bad ? '#dc2626' : '#0f766e';
      for (const run of n.view.runs.cutRuns) {
        if (run.length < 2) continue;
        html += `<path d="${C.polylineToSvgD(run)}" fill="none" stroke="${color}" stroke-width="1.8" ` +
          `vector-effect="non-scaling-stroke" stroke-dasharray="7 4" stroke-linecap="round" opacity="${dimOf(n.id)}" ` +
          `data-contour-id="${n.id}"/>`;
        if (state.showArrows && run.length >= 3) {
          const mid = Math.floor(run.length / 2);
          const a = run[Math.max(0, mid - 1)];
          const b = run[Math.min(run.length - 1, mid + 1)];
          const tx = b.x - a.x, ty = b.y - a.y;
          const tl = Math.hypot(tx, ty) || 1;
          const dx = tx / tl, dy = ty / tl;
          const nx = -dy, ny = dx;
          const s = 2.4; // 箭头尺寸（mm，随缩放）
          const cxp = run[mid].x, cyp = run[mid].y;
          const tip = { x: cxp + dx * s, y: cyp + dy * s };
          const bc = { x: cxp - dx * s * 0.8, y: cyp - dy * s * 0.8 };
          const p1 = { x: bc.x + nx * s * 0.6, y: bc.y + ny * s * 0.6 };
          const p2 = { x: bc.x - nx * s * 0.6, y: bc.y - ny * s * 0.6 };
          html += `<polygon points="${C.fmt(tip.x)},${C.fmt(tip.y)} ${C.fmt(p1.x)},${C.fmt(p1.y)} ${C.fmt(p2.x)},${C.fmt(p2.y)}" ` +
            `fill="${color}" opacity="${0.9 * dimOf(n.id)}"/>`;
        }
      }
    }
    html += '</g>';

    /* 原始轮廓（标称几何，编辑对象） */
    html += '<g id="original-layer">';
    for (const n of plan.nodes) {
      const d = C.contourToSvgD(n.rawSegments);
      const roleColor = n.role === 'outer' ? '#1d4ed8' : n.role === 'hole' ? '#dc2626' : '#7c3aed';
      const selected = state.selectedContourId === n.id;
      const bad = nodeHasError(n);
      if (bad) {
        html += `<path d="${d}" fill="none" stroke="#dc2626" stroke-width="7" vector-effect="non-scaling-stroke" ` +
          `stroke-opacity="0.22" class="err-pulse" data-contour-id="${n.id}"/>`;
      }
      html += `<path d="${d}" fill="none" stroke="${roleColor}" stroke-width="${selected ? 3.2 : 2.1}" ` +
        `vector-effect="non-scaling-stroke" stroke-linejoin="round" opacity="${dimOf(n.id)}" data-contour-id="${n.id}"/>`;
      html += `<path d="${d}" class="hit-area" stroke-width="${16 / v.k}" data-contour-id="${n.id}"/>`;
    }
    html += '</g>';

    /* 问题定位标记 */
    html += '<g id="issue-layer">';
    for (const iss of plan.issues) {
      if (!iss.point) continue;
      const color = iss.severity === 'error' ? '#dc2626' : '#d97706';
      html += `<g data-issue-id="${iss.id}" data-contour-id="${esc(iss.contourIds[0] || '')}">` +
        `<circle cx="${C.fmt(iss.point.x)}" cy="${C.fmt(iss.point.y)}" r="2.6" fill="${color}" stroke="#fff" stroke-width="0.4"/>` +
        `<text x="${C.fmt(iss.point.x)}" y="${C.fmt(iss.point.y + 1.15)}" text-anchor="middle" font-size="3.1" font-weight="700" fill="#fff">!</text></g>`;
    }
    html += '</g>';

    /* 预演已走轨迹 */
    if (state.preview.active && activeId) {
      const n = plan.nodeById[activeId];
      if (n && n.view) {
        const info = n.view.info;
        const L = info.L;
        const t = state.preview.t;
        const sNow = state.reversed ? L * (1 - t) : L * t;
        const run = state.reversed ? C.runBetween(info, sNow, L) : C.runBetween(info, 0, sNow);
        if (run.length >= 2) {
          html += `<path d="${C.polylineToSvgD(run)}" fill="none" stroke="#16a34a" stroke-width="3.4" ` +
            `vector-effect="non-scaling-stroke" stroke-linecap="round" stroke-linejoin="round" opacity="0.95"/>`;
        }
      }
    }
    html += '</g>'; // /world

    /* 屏幕空间覆盖层：标签、手柄、切刀、框选 */
    html += '<g id="screen">';
    if (state.showLabels) {
      for (const n of plan.nodes) {
        const cx = n.samples.reduce((a, p) => a + p.x, 0) / n.samples.length;
        const cy = n.samples.reduce((a, p) => a + p.y, 0) / n.samples.length;
        const sp = proj({ x: cx, y: cy });
        const roleColor = n.role === 'outer' ? '#1d4ed8' : n.role === 'hole' ? '#dc2626' : '#7c3aed';
        // 同心嵌套轮廓的质心重合：按层级在屏幕上纵向错开标签，避免叠字
        const labelY = sp.y - 8 - n.depth * 16;
        html += `<text class="svg-label" x="${sp.x.toFixed(1)}" y="${labelY.toFixed(1)}" text-anchor="middle" fill="${roleColor}" data-contour-id="${n.id}">${esc(n.name)}</text>`;
        for (const b of n.bridges) {
          const bp = proj(b.place.point);
          html += `<text class="svg-label-small" x="${bp.x.toFixed(1)}" y="${(bp.y - 13).toFixed(1)}" text-anchor="middle" fill="#b45309">桥 ${esc(b.id)}·${C.fmt(b.len, 1)}mm</text>`;
        }
      }
    }
    // 留桥拖动手柄（所有桥都可拖）
    for (const n of plan.nodes) {
      for (const b of n.bridges) {
        const sp = proj(b.place.point);
        const sel = state.selectedBridgeId === b.id;
        html += `<circle class="handle-bridge${sel ? ' selected' : ''}" cx="${sp.x.toFixed(1)}" cy="${sp.y.toFixed(1)}" r="${sel ? 7 : 5.5}" data-bridge-id="${b.id}"/>`;
      }
    }
    // 选中轮廓的编辑手柄
    const selC = state.doc.contours.find((c) => c.id === state.selectedContourId);
    if (selC) {
      selC.segments.forEach((s, i) => {
        const p = C.segStart(s);
        const sp = proj(p);
        const hs = state.selectedHandle && state.selectedHandle.type === 'vertex' && state.selectedHandle.index === i;
        html += `<rect class="handle-vertex${hs ? ' selected' : ''}" x="${(sp.x - 5).toFixed(1)}" y="${(sp.y - 5).toFixed(1)}" width="10" height="10" rx="2" data-handle="vertex" data-contour="${esc(selC.id)}" data-index="${i}"/>`;
      });
      selC.segments.forEach((s, i) => {
        if (s.kind !== 'arc') return;
        const cp = proj(s.c);
        html += `<circle class="handle-arc" cx="${cp.x.toFixed(1)}" cy="${cp.y.toFixed(1)}" r="4.6" data-handle="arc-center" data-contour="${esc(selC.id)}" data-seg="${i}"/>`;
        const mp = proj(C.segPoint(s, 0.5));
        html += `<circle class="handle-arc" cx="${mp.x.toFixed(1)}" cy="${mp.y.toFixed(1)}" r="4" data-handle="arc-radius" data-contour="${esc(selC.id)}" data-seg="${i}"/>`;
      });
    }
    // 预演切刀
    if (state.preview.active && activeId) {
      const n = plan.nodeById[activeId];
      if (n && n.view) {
        const info = n.view.info, L = info.L;
        const t = state.preview.t;
        const sNow = state.reversed ? L * (1 - t) : L * t;
        const wp = C.pointAtPolylineS(info, sNow).point;
        const sp = proj(wp);
        let onBridge = false;
        for (const b of n.bridges) {
          const d = Math.abs(((sNow - b.offS + L / 2) % L + L) % L - L / 2);
          if (d < b.len / 2) onBridge = true;
        }
        html += `<g class="cutter${onBridge ? ' cutter-bridge' : ''}" transform="translate(${sp.x.toFixed(1)},${sp.y.toFixed(1)})">` +
          `<circle class="cutter-ring" r="11"/><circle class="cutter-dot" r="4"/>` +
          `<line x1="-16" y1="0" x2="-8" y2="0" stroke="#e11d48" stroke-width="1.6"/>` +
          `<line x1="8" y1="0" x2="16" y2="0" stroke="#e11d48" stroke-width="1.6"/>` +
          `<line x1="0" y1="-16" x2="0" y2="-8" stroke="#e11d48" stroke-width="1.6"/>` +
          `<line x1="0" y1="8" x2="0" y2="16" stroke="#e11d48" stroke-width="1.6"/></g>`;
      }
    }
    // 框选矩形
    if (state.rubber) {
      const r = state.rubber;
      html += `<rect class="rubber-rect" x="${Math.min(r.x0, r.x1)}" y="${Math.min(r.y0, r.y1)}" ` +
        `width="${Math.abs(r.x1 - r.x0)}" height="${Math.abs(r.y1 - r.y0)}"/>`;
    }
    html += '</g>';
    svg.innerHTML = html;
  }

  /* ================= 右侧面板 ================= */
  function updateBadge() {
    const badge = $('#issueBadge');
    if (!state.plan) { badge.textContent = '!'; badge.classList.remove('zero'); return; }
    const n = state.plan.issues.length;
    badge.textContent = String(n);
    badge.classList.toggle('zero', n === 0);
  }

  function renderIssuesPane() {
    const pane = $('#pane-issues');
    if (!state.plan) {
      pane.innerHTML = `<div class="issue-card error"><div class="issue-title">规划失败</div><div class="issue-msg">${esc(state.planError || '')}</div></div>`;
      return;
    }
    const p = state.plan;
    let html = `<div class="summary-row">
      <div class="stat-pill"><b>${p.stats.contourCount}</b><span>轮廓</span></div>
      <div class="stat-pill"><b>${p.stats.bridgeCount}</b><span>留桥</span></div>
      <div class="stat-pill err"><b>${p.stats.errorCount}</b><span>错误</span></div>
      <div class="stat-pill warn"><b>${p.stats.warningCount}</b><span>警告</span></div>
    </div>`;
    if (state.planError) {
      html += `<div class="issue-card warning"><div class="issue-title">本次编辑触发了解析保护</div><div class="issue-msg">${esc(state.planError)}（画布保留上一份结果；把顶点拖离退化位置即可恢复，或在数据页修正）</div></div>`;
    }
    if (p.issues.length === 0) {
      html += `<div class="success-card"><span class="big">✓</span><div>
        <strong>校验通过</strong>
        <p>所有轮廓均闭合、包含层级明确；切缝补偿未出现窄槽消失或自交；留桥区间互不碰撞。可切换到“顺序预演”查看 深层 → 孔洞 → 外边界 的切割顺序。</p></div></div>`;
    } else {
      const sorted = p.issues.slice().sort((a, b) => (a.severity === b.severity ? 0 : a.severity === 'error' ? -1 : 1));
      for (const iss of sorted) {
        const icon = iss.severity === 'error' ? '⛔' : '⚠';
        html += `<div class="issue-card ${iss.severity}" data-issue-locate="${iss.id}">
          <div class="issue-head"><span class="issue-icon">${icon}</span><span class="issue-title">${esc(iss.title)}</span><span class="issue-kind">${esc(iss.kind)}</span></div>
          <div class="issue-msg">${esc(iss.message)}</div>
          <div class="issue-actions">
            ${iss.contourIds.map((id) => {
              const n = p.nodeById[id];
              const rc = n ? n.role : 'outer';
              return `<button class="chip role-${rc}" type="button" data-locate-contour="${esc(id)}">${esc(n ? n.name : id)}（${roleCN(rc)}）</button>`;
            }).join('')}
            <button class="btn issue-locate" type="button" data-locate-contour="${esc(iss.contourIds[0] || '')}">定位并回到编辑</button>
          </div></div>`;
      }
    }
    html += `<p class="hint">问题只针对“补偿后的刀路与留桥区间”，原始几何始终保留在画布与数据页中；点击“定位并回到编辑”后可直接拖动顶点、改圆弧或调整 JSON。</p>`;
    pane.innerHTML = html;
  }

  function bridgeRow(b, n) {
    const coll = b.collision ? ' <span title="留桥区间相撞" style="color:#dc2626">⚠相撞</span>' : '';
    return `<div class="bridge-row">
      <span class="bid">🌉 ${esc(b.id)}</span>${coll}
      <span>长</span><input type="number" min="0.5" step="0.5" value="${C.fmt(b.len, 1)}" data-bridge-len="${esc(b.id)}" aria-label="留桥长度">
      <span>mm</span>
      <button class="icon-btn" type="button" data-locate-bridge="${esc(b.id)}" title="定位留桥">◎</button>
      <button class="icon-btn" type="button" data-delete-bridge="${esc(b.id)}" title="删除留桥">🗑</button>
    </div>`;
  }

  function renderTreePane() {
    const pane = $('#pane-tree');
    if (!state.plan) { pane.innerHTML = '<p class="hint">规划不可用。</p>'; return; }
    const p = state.plan;
    const row = (n, depth) => {
      const err = nodeHasError(n);
      const warn = n.issues.some((iid) => p.issues.find((x) => x.id === iid && x.severity === 'warning'));
      const status = err ? '<span class="tree-status" style="color:#dc2626" title="存在错误">⛔</span>'
        : warn ? '<span class="tree-status" style="color:#d97706" title="存在警告">⚠</span>'
        : '<span class="tree-status" style="color:#16a34a" title="通过">✓</span>';
      const sel = state.selectedContourId === n.id ? ' selected' : '';
      return `<div class="tree-node">
        <div class="tree-row${sel}" data-select-contour="${esc(n.id)}" role="button" tabindex="0">
          <span class="tree-indent" style="width:${depth * 12}px"></span>
          <span class="role-dot ${n.role}"></span>
          <span class="tree-name">${esc(n.name)}</span>
          <span class="tree-meta">L ${C.fmt(n.perimeter, 0)} · ${n.bridges.length}桥 · ${roleCN(n.role)}</span>
          ${status}
          <button class="icon-btn" type="button" data-delete-contour="${esc(n.id)}" title="删除该轮廓及其留桥">🗑</button>
        </div>
        ${n.bridges.length ? `<div class="bridge-list">${n.bridges.map((b) => bridgeRow(b, n)).join('')}</div>` : ''}
        ${n.childIds.length ? `<div class="tree-children">${n.childIds.map((id) => row(p.nodeById[id], depth + 1)).join('')}</div>` : ''}
      </div>`;
    };
    const roots = p.nodes.filter((n) => !n.parentId).sort((a, b) => a.index - b.index);
    let html = `<p class="hint" style="margin:0 0 4px">包含层级由点在多边形内的包含关系计算（与顺逆时针无关）。点击行聚焦；留桥长度可直接改。</p>`;
    html += roots.map((n) => row(n, 0)).join('');
    pane.innerHTML = html;
  }

  function renderOrderPane() {
    const pane = $('#pane-order');
    if (!state.plan) { pane.innerHTML = '<p class="hint">规划不可用。</p>'; return; }
    const p = state.plan;
    const activeId = currentStepId();
    let html = `<div class="order-rule">🧭 <strong>切割顺序（安全规则）</strong>：按包含树后序遍历 —— 先切最深层嵌套轮廓，再切孔洞，最后切承载它们的外边界，避免工件在切外边时提前脱落。<br>“反转走刀方向”只反转单条路径的行进方向，<strong>不改变</strong>此顺序，留桥仍在同一材料位置。</div>`;
    html += `<div class="legend">
      <span><i class="sw-outer" style="background:#1d4ed8"></i>外边界</span>
      <span><i class="sw-hole" style="background:#dc2626"></i>孔洞</span>
      <span><i class="sw-band"></i>切缝带(kerf)</span>
      <span><i class="sw-path" style="background:#0f766e"></i>刀路中心线</span>
      <span><i class="sw-bridge"></i>留桥材料</span>
    </div>`;
    p.order.forEach((id, idx) => {
      const n = p.nodeById[id];
      const cls = state.preview.active
        ? (idx === state.preview.step ? ' active' : idx < state.preview.step ? ' done' : '')
        : (activeId === id ? ' active' : '');
      const bad = nodeHasError(n);
      html += `<button class="order-step${cls}" type="button" data-step="${idx}">
        <span class="order-num">${idx + 1}</span>
        <span class="order-body">
          <span class="order-title">${esc(n.name)}
            <span class="chip role-${n.role}">${roleCN(n.role)} · L${n.depth}</span>
            ${bad ? '<span style="color:#dc2626;font-size:12px">⛔ 校验未过</span>' : ''}
          </span>
          <span class="order-meta">绘制方向 ${n.authoredCCW ? '逆时针' : '顺时针'} → 规范 CCW；补偿 ${n.side === -1 ? '向外侧 d=' + C.fmt(p.d, 2) + 'mm' : '向孔内 d=' + C.fmt(p.d, 2) + 'mm'}；刀路周长 ${C.fmt(n.view ? n.view.info.L : n.perimeter, 1)}mm；留桥 ${n.bridges.length} 座</span>
        </span>
        <span class="order-state">${state.preview.active && idx < state.preview.step ? '✓' : ''}</span>
      </button>`;
    });
    html += `<p class="hint">用画布底部运输条播放 / 单步 / 拖动进度；速度在运输条右侧选择。预演中绿色轨迹为已走刀路，红色十字为切刀，落在琥珀色区间时表示经过留桥（不切割）。</p>`;
    pane.innerHTML = html;
  }

  function renderTabs() {
    renderIssuesPane();
    renderTreePane();
    renderOrderPane();
  }

  function switchTab(name) {
    state.tab = name;
    $$('.tab').forEach((t) => t.classList.toggle('active', t.dataset.tab === name));
    $('#pane-issues').hidden = name !== 'issues';
    $('#pane-tree').hidden = name !== 'tree';
    $('#pane-order').hidden = name !== 'order';
    $('#pane-data').hidden = name !== 'data';
    if (name === 'data' && document.activeElement !== jsonArea) syncJsonArea();
  }
  function syncJsonArea() {
    if (state.doc) jsonArea.value = JSON.stringify(state.doc, null, 2);
  }

  /* ---------------- 运输条 / 预演 ---------------- */
  function renderTransport() {
    const playBtn = $('#btnPlay');
    playBtn.textContent = state.preview.playing ? '⏸' : '▶';
    $('#playRange').value = String(Math.round(state.preview.t * 1000));
    $('#reverseToggle').checked = state.reversed;
    $('#speedSelect').value = String(state.preview.speed);
    const label = $('#playLabel');
    if (!state.preview.active || !state.plan) {
      label.textContent = '未开始预演';
    } else {
      const id = state.plan.order[state.preview.step];
      const n = state.plan.nodeById[id];
      label.textContent = `第 ${state.preview.step + 1}/${state.plan.order.length} 步 · ${n ? n.name : ''} · ${Math.round(state.preview.t * 100)}%`;
    }
  }
  function ensurePlayLoop() {
    if (state.preview.raf) return;
    state.preview.last = performance.now();
    const frame = (now) => {
      const p = state.preview;
      if (!p.playing) { p.raf = 0; return; }
      const dt = Math.min(0.05, (now - p.last) / 1000);
      p.last = now;
      const plan = state.plan;
      if (plan) {
        const id = plan.order[p.step];
        const n = plan.nodeById[id];
        const L = n && n.view ? n.view.info.L : 100;
        const dur = Math.max(0.5, L / (30 * p.speed)); // 教学进给 30 mm/s
        p.t += dt / dur;
        if (p.t >= 1) {
          if (p.step < plan.order.length - 1) { p.step++; p.t = 0; }
          else { p.t = 1; p.playing = false; toast('顺序预演完成：深层 → 孔洞 → 外边界'); }
        }
      }
      renderCanvas();
      renderTransport();
      p.raf = requestAnimationFrame(frame);
    };
    state.preview.raf = requestAnimationFrame(frame);
  }
  function togglePlay() {
    if (!state.plan) return;
    const p = state.preview;
    p.active = true;
    if (!p.playing && p.t >= 1) { p.step = 0; p.t = 0; }
    p.playing = !p.playing;
    if (p.playing) ensurePlayLoop();
    renderCanvas(); renderTransport(); renderOrderPane();
  }
  function stepPreview(delta) {
    if (!state.plan) return;
    const p = state.preview;
    p.active = true; p.playing = false;
    p.step = clamp(p.step + delta, 0, state.plan.order.length - 1);
    p.t = 0;
    renderCanvas(); renderTransport(); renderOrderPane();
  }
  function seekPreview(v) {
    const p = state.preview;
    p.active = true; p.playing = false;
    p.t = clamp(v / 1000, 0, 1);
    renderCanvas(); renderTransport(); renderOrderPane();
  }
  function selectStep(idx) {
    const p = state.preview;
    p.active = true; p.playing = false; p.step = idx; p.t = 0;
    renderCanvas(); renderTransport(); renderOrderPane();
  }

  /* ---------------- 编辑操作 ---------------- */
  function setTool(tool) {
    state.tool = tool;
    $$('.tool-btn').forEach((b) => b.classList.toggle('active', b.dataset.tool === tool));
    const chip = $('#toolChip');
    const hint = $('#toolHint');
    if (tool === 'select') {
      chip.textContent = '选择 / 拖动';
      hint.textContent = '拖动顶点 / 圆弧中心(紫) / 半径手柄改几何；拖动轮廓本体平移；双击边插入顶点；选中顶点或留桥后按 Delete 删除。';
    } else if (tool === 'bridge') {
      chip.textContent = '放置留桥：点击轮廓边';
      hint.textContent = '在任意轮廓边上点击（12px 内吸附）即可放置留桥；随后自动回到选择工具，可拖动桥体或在右侧改长度。';
    } else {
      chip.textContent = '框选放大';
      hint.textContent = '在画布上按住拖出矩形放大该区域；单击则放大 1.6 倍。滚轮缩放、空白拖动平移始终可用。';
    }
    renderCanvas();
  }
  function placeBridgeAt(w) {
    let best = null;
    for (const c of state.doc.contours) {
      const r = C.closestPointOnContour(c.segments, w);
      if (!best || r.dist < best.r.dist) best = { c, r };
    }
    const threshold = 12 / state.view.k;
    if (!best || best.r.dist > threshold) {
      toast('请点击靠近轮廓边的位置（约 12px 内）');
      return;
    }
    const id = 'b' + Date.now().toString(36) + Math.floor(Math.random() * 1e3).toString(36);
    state.doc.bridges.push({
      id, contourId: best.c.id,
      x: best.r.point.x, y: best.r.point.y,
      len: Number(state.doc.defaultBridgeLength) || 4,
    });
    state.selectedContourId = best.c.id;
    state.selectedBridgeId = id;
    state.selectedHandle = null;
    setTool('select');
    recompute();
    toast(`已在「${best.c.name}」放置留桥 ${id}，可拖动或调整长度`);
  }
  function moveVertex(c, i, w) {
    const n = c.segments.length;
    const cur = c.segments[i];
    const prev = c.segments[(i - 1 + n) % n];
    let common = null;
    if (cur.kind === 'arc') {
      const ang = Math.atan2(w.y - cur.c.y, w.x - cur.c.x);
      cur.a0 = ang; // 起点沿圆滑动（半径/角跨度不变）
      common = { x: cur.c.x + cur.r * Math.cos(ang), y: cur.c.y + cur.r * Math.sin(ang) };
    }
    if (prev.kind === 'arc') {
      const ang = Math.atan2(w.y - prev.c.y, w.x - prev.c.x);
      if (prev.da >= 0) prev.da = Math.max(C.normAngle(ang - prev.a0), 1e-3);
      else prev.da = -Math.max(C.normAngle(prev.a0 - ang), 1e-3);
      common = C.segEnd(prev);
    }
    const jp = common || w;
    if (cur.kind === 'line') cur.a = { x: jp.x, y: jp.y };
    if (prev.kind === 'line') prev.b = { x: jp.x, y: jp.y };
  }
  function syncArcNeighbors(c, segIdx) {
    const n = c.segments.length;
    const s = c.segments[segIdx];
    if (!s || s.kind !== 'arc') return;
    const start = C.segStart(s), end = C.segEnd(s);
    const prev = c.segments[(segIdx - 1 + n) % n];
    const next = c.segments[(segIdx + 1) % n];
    if (prev.kind === 'line') prev.b = { x: start.x, y: start.y };
    if (next.kind === 'line') next.a = { x: end.x, y: end.y };
  }
  function insertVertex(c, i, t) {
    const s = c.segments[i];
    const p = C.segPoint(s, t);
    if (s.kind === 'line') {
      c.segments.splice(i, 1,
        C.normalizeSegment({ kind: 'line', a: { ...s.a }, b: p }),
        C.normalizeSegment({ kind: 'line', a: p, b: { ...s.b } }));
    } else {
      const d1 = s.da * t, d2 = s.da * (1 - t);
      c.segments.splice(i, 1,
        { kind: 'arc', c: { ...s.c }, r: s.r, a0: s.a0, da: d1 },
        { kind: 'arc', c: { ...s.c }, r: s.r, a0: s.a0 + d1, da: d2 });
    }
  }
  function deleteVertex(cid, i) {
    const c = state.doc.contours.find((x) => x.id === cid);
    if (!c) return;
    const n = c.segments.length;
    if (n <= 3) { toast('每个轮廓至少需要 3 段'); return; }
    const prev = c.segments[(i - 1 + n) % n];
    const cur = c.segments[i];
    if (prev.kind !== 'line' || cur.kind !== 'line') {
      toast('圆弧相邻顶点暂不支持合并删除，请在“数据 / JSON”中编辑圆弧');
      return;
    }
    const merged = C.normalizeSegment({ kind: 'line', a: { ...prev.a }, b: { ...cur.b } });
    const pi = (i - 1 + n) % n;
    c.segments[pi] = merged;
    c.segments.splice(i === 0 ? 0 : i, 1);
    state.selectedHandle = null;
    recompute();
    toast('已删除顶点并合并相邻直线段');
  }
  function deleteBridge(id) {
    state.doc.bridges = state.doc.bridges.filter((b) => b.id !== id);
    if (state.selectedBridgeId === id) state.selectedBridgeId = null;
    recompute();
    toast('已删除留桥 ' + id);
  }
  function deleteContour(id) {
    const c = state.doc.contours.find((x) => x.id === id);
    if (!c) return;
    if (!window.confirm(`删除轮廓「${c.name}」及其全部留桥？`)) return;
    state.doc.contours = state.doc.contours.filter((x) => x.id !== id);
    state.doc.bridges = state.doc.bridges.filter((b) => b.contourId !== id);
    if (state.selectedContourId === id) state.selectedContourId = null;
    resetPreview();
    recompute();
    fitAll();
    toast('已删除轮廓 ' + id);
  }

  /* ---------------- 画布指针交互 ---------------- */
  function onPointerDown(e) {
    if (e.button === 2) return;
    const { px, py } = pointerPx(e);
    const w = screenToWorld(px, py);
    const target = e.target;
    const closest = (sel) => (target && target.closest ? target.closest(sel) : null);
    const handleEl = closest('[data-handle]');
    const bridgeEl = closest('[data-bridge-id]');
    const contourEl = closest('[data-contour-id]');

    if (state.tool === 'zoom' && e.button === 0) {
      state.rubber = { x0: px, y0: py, x1: px, y1: py };
      state.drag = { kind: 'rubber' };
      renderCanvas();
      return;
    }
    if (e.button === 1 || state.spaceDown || (e.button === 0 && !handleEl && !bridgeEl && !contourEl && state.tool === 'select')) {
      state.drag = { kind: 'pan', startPx: { x: px, y: py }, view0: { ...state.view }, moved: false };
      e.preventDefault();
      return;
    }
    if (state.tool === 'bridge' && e.button === 0) {
      placeBridgeAt(w);
      return;
    }
    if (e.button !== 0) return;

    if (handleEl) {
      const type = handleEl.dataset.handle;
      const cid = handleEl.dataset.contour;
      state.selectedContourId = cid;
      state.selectedBridgeId = null;
      state.selectedHandle = {
        type, contourId: cid,
        index: Number(handleEl.dataset.index),
        seg: Number(handleEl.dataset.seg),
      };
      state.drag = { kind: 'handle', ...state.selectedHandle, lastW: w };
      renderCanvas(); renderTabs();
      e.preventDefault();
      return;
    }
    if (bridgeEl) {
      const bid = bridgeEl.dataset.bridgeId;
      const b = state.doc.bridges.find((x) => x.id === bid);
      state.selectedBridgeId = bid;
      state.selectedContourId = b ? b.contourId : null;
      state.selectedHandle = null;
      state.drag = { kind: 'bridge', id: bid, lastW: w };
      renderCanvas(); renderTabs();
      e.preventDefault();
      return;
    }
    if (contourEl) {
      state.selectedContourId = contourEl.dataset.contourId;
      state.selectedBridgeId = null;
      state.selectedHandle = null;
      state.drag = { kind: 'contour-move', contourId: state.selectedContourId, lastW: w };
      renderCanvas(); renderTabs();
    }
  }

  function onPointerMove(e) {
    const { px, py } = pointerPx(e);
    const w = screenToWorld(px, py);
    const coords = $('#coords');
    coords.textContent = `x ${C.fmt(w.x, 2)} · y ${C.fmt(w.y, 2)} mm · ${Math.round(state.view.k / (96 / 25.4) * 100)}%`;

    const d = state.drag;
    if (!d) {
      if (state.rubber) { state.rubber.x1 = px; state.rubber.y1 = py; renderCanvas(); }
      return;
    }
    if (d.kind === 'pan') {
      const dx = px - d.startPx.x, dy = py - d.startPx.y;
      if (Math.abs(dx) + Math.abs(dy) > 2) d.moved = true;
      state.view.tx = d.view0.tx + dx;
      state.view.ty = d.view0.ty + dy;
      renderCanvas();
    } else if (d.kind === 'rubber') {
      state.rubber.x1 = px; state.rubber.y1 = py;
      renderCanvas();
    } else if (d.kind === 'handle') {
      const c = state.doc.contours.find((x) => x.id === d.contourId);
      if (c) {
        if (d.type === 'vertex') moveVertex(c, d.index, w);
        else if (d.type === 'arc-center') {
          const s = c.segments[d.seg];
          if (s && s.kind === 'arc') { s.c.x += w.x - d.lastW.x; s.c.y += w.y - d.lastW.y; syncArcNeighbors(c, d.seg); d.lastW = w; }
        } else if (d.type === 'arc-radius') {
          const s = c.segments[d.seg];
          if (s && s.kind === 'arc') { s.r = Math.max(0.5, C.dist(w, s.c)); syncArcNeighbors(c, d.seg); }
        }
        recompute();
      }
    } else if (d.kind === 'bridge') {
      const b = state.doc.bridges.find((x) => x.id === d.id);
      const c = state.doc.contours.find((x) => x.id === (b && b.contourId));
      if (b && c) {
        const snap = C.closestPointOnContour(c.segments, w);
        b.x = snap.point.x; b.y = snap.point.y;
        recompute();
      }
    } else if (d.kind === 'contour-move') {
      const c = state.doc.contours.find((x) => x.id === d.contourId);
      if (c) {
        const dx = w.x - d.lastW.x, dy = w.y - d.lastW.y;
        for (const s of c.segments) {
          if (s.kind === 'line') { s.a.x += dx; s.a.y += dy; s.b.x += dx; s.b.y += dy; }
          else { s.c.x += dx; s.c.y += dy; }
        }
        for (const b of state.doc.bridges) {
          if (b.contourId === c.id) { b.x += dx; b.y += dy; }
        }
        d.lastW = w;
        recompute();
      }
    }
  }

  function onPointerUp(e) {
    const d = state.drag;
    state.drag = null;
    svg.classList.remove('panning');
    if (d && d.kind === 'rubber') {
      const r = state.rubber;
      state.rubber = null;
      if (r && Math.abs(r.x1 - r.x0) + Math.abs(r.y1 - r.y0) > 8) {
        const w0 = screenToWorld(Math.min(r.x0, r.x1), Math.min(r.y0, r.y1));
        const w1 = screenToWorld(Math.max(r.x0, r.x1), Math.max(r.y0, r.y1));
        applyView(viewForBounds({ x: Math.min(w0.x, w1.x), y: Math.min(w0.y, w1.y), w: Math.abs(w1.x - w0.x), h: Math.abs(w1.y - w0.y) }, 24));
      } else {
        const { px, py } = pointerPx(e);
        zoomAt(px, py, 1.6);
        renderCanvas();
      }
    } else if (d && d.kind === 'pan' && !d.moved) {
      state.selectedContourId = null;
      state.selectedBridgeId = null;
      state.selectedHandle = null;
      renderCanvas(); renderTabs();
    } else if (d && d.kind !== 'pan') {
      renderTabs();
    }
  }

  function onWheel(e) {
    e.preventDefault();
    const { px, py } = pointerPx(e);
    zoomAt(px, py, Math.exp(-e.deltaY * 0.0015));
    renderCanvas();
  }

  function onDblClick(e) {
    if (state.tool !== 'select') return;
    const w = screenToWorld(pointerPx(e).px, pointerPx(e).py);
    let best = null;
    for (const c of state.doc.contours) {
      c.segments.forEach((s, i) => {
        const r = C.closestPointOnSegment(s, w);
        if (!best || r.dist < best.r.dist) best = { c, i, r };
      });
    }
    if (!best || best.r.dist > 12 / state.view.k) {
      toast('请双击轮廓边以插入顶点');
      return;
    }
    insertVertex(best.c, best.i, best.r.t);
    state.selectedContourId = best.c.id;
    recompute();
    toast('已插入顶点，拖动方形手柄即可改形');
  }

  /* ---------------- 示例 / JSON / 导出 ---------------- */
  function loadPreset(id) {
    const p = C.PRESETS.find((x) => x.id === id);
    if (!p) return;
    state.doc = JSON.parse(JSON.stringify(p.doc));
    state.selectedContourId = state.doc.contours[0] ? state.doc.contours[0].id : null;
    state.selectedBridgeId = null;
    state.selectedHandle = null;
    resetPreview();
    $('#kerfRange').value = String(state.doc.kerf);
    $('#kerfNumber').value = String(state.doc.kerf);
    $('#bridgeLenInput').value = String(state.doc.defaultBridgeLength || 4);
    $('#presetDesc').textContent = p.description;
    recompute();
    fitAll();
    syncJsonArea();
  }
  function applyJsonText(text) {
    const doc = C.parseDocument(text);
    state.doc = doc;
    state.selectedContourId = doc.contours[0] ? doc.contours[0].id : null;
    state.selectedBridgeId = null;
    state.selectedHandle = null;
    resetPreview();
    $('#kerfRange').value = String(clamp(doc.kerf, 0.1, 20));
    $('#kerfNumber').value = String(doc.kerf);
    $('#bridgeLenInput').value = String(doc.defaultBridgeLength || 4);
    jsonError.hidden = true;
    recompute();
    fitAll();
    switchTab('issues');
    toast('JSON 已应用：' + doc.contours.length + ' 个轮廓、' + doc.bridges.length + ' 座留桥');
  }
  function download(filename, text, mime) {
    const blob = new Blob([text], { type: mime || 'text/plain;charset=utf-8' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url; a.download = filename;
    document.body.appendChild(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 3000);
  }

  /* ---------------- 事件接线 ---------------- */
  function bindEvents() {
    // 工具
    $$('.tool-btn').forEach((b) => b.addEventListener('click', () => setTool(b.dataset.tool)));
    $('#presetSelect').addEventListener('change', (e) => loadPreset(e.target.value));

    // 参数
    $('#kerfRange').addEventListener('input', (e) => {
      state.doc.kerf = parseFloat(e.target.value);
      $('#kerfNumber').value = String(state.doc.kerf);
      recompute();
    });
    $('#kerfNumber').addEventListener('input', (e) => {
      const v = parseFloat(e.target.value);
      if (Number.isFinite(v) && v >= 0) {
        state.doc.kerf = v;
        $('#kerfRange').value = String(clamp(v, 0.1, 20));
        recompute();
      }
    });
    $('#bridgeLenInput').addEventListener('input', (e) => {
      const v = parseFloat(e.target.value);
      if (Number.isFinite(v) && v > 0) state.doc.defaultBridgeLength = v;
    });
    $('#toggleKerfBand').addEventListener('change', (e) => { state.showKerf = e.target.checked; renderCanvas(); });
    $('#toggleLabels').addEventListener('change', (e) => { state.showLabels = e.target.checked; renderCanvas(); });
    $('#toggleArrows').addEventListener('change', (e) => { state.showArrows = e.target.checked; renderCanvas(); });
    $('#toggleGrid').addEventListener('change', (e) => { state.showGrid = e.target.checked; renderCanvas(); });

    // 视图
    $('#btnZoomIn').addEventListener('click', () => { zoomAt(state.size.w / 2, state.size.h / 2, 1.25); renderCanvas(); });
    $('#btnZoomOut').addEventListener('click', () => { zoomAt(state.size.w / 2, state.size.h / 2, 1 / 1.25); renderCanvas(); });
    $('#btnFit').addEventListener('click', fitAll);
    $('#btnActual').addEventListener('click', () => {
      const b = C.documentBounds(state.doc, 0);
      const k = 96 / 25.4; // 1mm = 3.7795px（CSS 96dpi）
      state.view.k = k;
      state.view.tx = state.size.w / 2 - k * (b.x + b.w / 2);
      state.view.ty = state.size.h / 2 + k * (b.y + b.h / 2);
      renderCanvas();
      toast('实际尺寸：1 mm ≈ 3.78 px');
    });

    // 标签页
    $('#tabs').addEventListener('click', (e) => {
      const t = e.target.closest('.tab');
      if (t) switchTab(t.dataset.tab);
    });
    $('.tab-body').addEventListener('click', (e) => {
      const loc = e.target.closest('[data-locate-contour]');
      if (loc) { if (loc.dataset.locateContour) locateContour(loc.dataset.locateContour); return; }
      const issueCard = e.target.closest('.issue-card');
      if (issueCard && issueCard.dataset.issueLocate) {
        const iss = state.plan && state.plan.issues.find((x) => x.id === issueCard.dataset.issueLocate);
        if (iss && iss.contourIds[0]) locateContour(iss.contourIds[0]);
        return;
      }
      const delB = e.target.closest('[data-delete-bridge]');
      if (delB) { deleteBridge(delB.dataset.deleteBridge); return; }
      const delC = e.target.closest('[data-delete-contour]');
      if (delC) { deleteContour(delC.dataset.deleteContour); return; }
      const locB = e.target.closest('[data-locate-bridge]');
      if (locB) {
        const b = state.doc.bridges.find((x) => x.id === locB.dataset.locateBridge);
        if (b) { state.selectedBridgeId = b.id; locateContour(b.contourId); renderCanvas(); }
        return;
      }
      const stepEl = e.target.closest('[data-step]');
      if (stepEl) { selectStep(Number(stepEl.dataset.step)); return; }
      if (e.target.closest('input,button,select,textarea,a')) return;
      const sel = e.target.closest('[data-select-contour]');
      if (sel) selectContourRow(sel.dataset.selectContour);
    });
    $('.tab-body').addEventListener('input', (e) => {
      const inp = e.target.closest('[data-bridge-len]');
      if (!inp || !state.plan) return;
      const b = state.doc.bridges.find((x) => x.id === inp.dataset.bridgeLen);
      const v = parseFloat(inp.value);
      if (b && Number.isFinite(v) && v > 0) {
        b.len = v;
        state.plan = C.buildPlan(state.doc);
        renderCanvas(); updateBadge();
      }
    });
    $('.tab-body').addEventListener('change', (e) => {
      if (e.target.closest('[data-bridge-len]')) recompute();
    });

    // JSON
    $('#btnApplyJson').addEventListener('click', () => {
      try { applyJsonText(jsonArea.value); }
      catch (err) { jsonError.textContent = '应用失败：' + err.message; jsonError.hidden = false; }
    });
    $('#btnRefreshJson').addEventListener('click', () => { syncJsonArea(); jsonError.hidden = true; });
    $('#jsonFile').addEventListener('change', (e) => {
      const file = e.target.files && e.target.files[0];
      if (!file) return;
      const reader = new FileReader();
      reader.onload = () => { jsonArea.value = String(reader.result || ''); try { applyJsonText(jsonArea.value); } catch (err) { jsonError.textContent = '文件解析失败：' + err.message; jsonError.hidden = false; switchTab('data'); } };
      reader.readAsText(file);
      e.target.value = '';
    });
    $('#schemaExample').textContent =
      '{\n' +
      '  "kerf": 2.0,                 // 切缝宽度 mm；补偿量 = kerf/2\n' +
      '  "defaultBridgeLength": 4,    // 新留桥默认沿边长度\n' +
      '  "contours": [\n' +
      '    { "id": "outer", "name": "外边界", "segments": [\n' +
      '      { "kind": "line", "a": {"x":0,"y":0}, "b": {"x":100,"y":0} },\n' +
      '      { "kind": "arc", "c": {"x":100,"y":20}, "r": 20,\n' +
      '        "a0": -90, "a1": 0, "angleUnit": "deg", "sweep": 1 }\n' +
      '    ]},\n' +
      '    { "id": "hole", "bounds": [20,20,80,80] }   // 或用 bounds 矩形\n' +
      '  ],\n' +
      '  "bridges": [\n' +
      '    { "id": "b1", "contourId": "outer", "x": 50, "y": 0, "len": 4 }\n' +
      '  ]\n' +
      '}\n' +
      '圆弧也可用内部形式 { "kind":"arc", "c":{x,y}, "r":r, "a0":弧度, "da":带符号跨度 }。\n' +
      '轮廓方向任意；内外由包含层级判定。';

    // 导出
    $('#btnExportJson').addEventListener('click', () => {
      if (!state.plan) return;
      const tp = C.buildTeachingPath(state.plan, { reversed: state.reversed });
      download('cutlab-teaching-path.json', JSON.stringify(tp, null, 2), 'application/json;charset=utf-8');
      toast('已导出教学路径 JSON（含免责声明，非机器指令）');
    });
    $('#btnCopyList').addEventListener('click', async () => {
      if (!state.plan) return;
      const text = C.buildTeachingText(state.plan, { reversed: state.reversed });
      try {
        await navigator.clipboard.writeText(text);
        toast('路径清单已复制到剪贴板');
      } catch (_) {
        const ta = document.createElement('textarea');
        ta.value = text;
        document.body.appendChild(ta);
        ta.select();
        try { document.execCommand('copy'); toast('路径清单已复制到剪贴板'); }
        catch (__) { toast('复制失败，请使用“导出教学路径 JSON”'); }
        ta.remove();
      }
    });
    $('#btnExportSvg').addEventListener('click', () => {
      const clone = svg.cloneNode(true);
      clone.querySelectorAll('.handle-vertex,.handle-arc,.handle-bridge,.cutter,.rubber-rect').forEach((n) => n.remove());
      clone.setAttribute('xmlns', 'http://www.w3.org/2000/svg');
      const data = new XMLSerializer().serializeToString(clone);
      download('cutlab-preview.svg', '<?xml version="1.0" encoding="UTF-8"?>\n' + data, 'image/svg+xml;charset=utf-8');
      toast('已导出当前画布 SVG（不含编辑手柄）');
    });

    // 运输条
    $('#btnPlay').addEventListener('click', togglePlay);
    $('#btnStepBack').addEventListener('click', () => stepPreview(-1));
    $('#btnStepFwd').addEventListener('click', () => stepPreview(1));
    $('#playRange').addEventListener('input', (e) => seekPreview(Number(e.target.value)));
    $('#speedSelect').addEventListener('change', (e) => { state.preview.speed = Number(e.target.value); renderTransport(); });
    $('#reverseToggle').addEventListener('change', (e) => {
      state.reversed = e.target.checked;
      renderCanvas(); renderOrderPane();
      toast(state.reversed ? '已反转走刀方向：留桥仍锚定同一材料位置' : '已恢复正向走刀');
    });

    // 画布指针 / 滚轮 / 双击
    svg.addEventListener('pointerdown', onPointerDown);
    window.addEventListener('pointermove', onPointerMove);
    window.addEventListener('pointerup', onPointerUp);
    window.addEventListener('pointercancel', onPointerUp);
    svg.addEventListener('wheel', onWheel, { passive: false });
    svg.addEventListener('dblclick', onDblClick);
    svg.addEventListener('contextmenu', (e) => e.preventDefault());

    // 键盘快捷键
    window.addEventListener('keydown', (e) => {
      const tag = (e.target.tagName || '').toLowerCase();
      const typing = tag === 'input' || tag === 'textarea' || tag === 'select' || e.target.isContentEditable;
      if (e.code === 'Space' && !typing) { state.spaceDown = true; e.preventDefault(); return; }
      if (typing) return;
      const k = e.key.toLowerCase();
      if (k === 'v') setTool('select');
      else if (k === 'b') setTool('bridge');
      else if (k === 'z') setTool('zoom');
      else if (e.key === 'Escape') {
        state.selectedContourId = null; state.selectedBridgeId = null; state.selectedHandle = null;
        setTool('select'); resetPreview(); renderAll();
      } else if (e.key === 'Delete' || e.key === 'Backspace') {
        if (state.selectedBridgeId) deleteBridge(state.selectedBridgeId);
        else if (state.selectedHandle && state.selectedHandle.type === 'vertex') deleteVertex(state.selectedHandle.contourId, state.selectedHandle.index);
      }
    });
    window.addEventListener('keyup', (e) => { if (e.code === 'Space') state.spaceDown = false; });

    // 尺寸变化
    const ro = new ResizeObserver(resize);
    ro.observe(canvasWrap);
  }

  function selectContourRow(id) {
    state.selectedContourId = id;
    state.selectedBridgeId = null;
    state.selectedHandle = null;
    locateContour(id); // 内含 renderTabs
    renderCanvas();
  }
  function renderAll() { renderCanvas(); renderTabs(); updateBadge(); renderTransport(); }

  /* ---------------- 启动 ---------------- */
  bindEvents();
  resize();
  const initial = C.PRESETS[0];
  $('#presetSelect').value = initial.id;
  loadPreset(initial.id);
  // 首次布局后再 fit 一次，确保字体/滚动条稳定
  requestAnimationFrame(() => fitAll());
})();
