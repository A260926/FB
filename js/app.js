/*!
 * 帆船社换舷策略板 —— 应用层（原生 JavaScript + SVG，无框架、无外部资源）
 * 依赖：js/core.js（window.TackCore）、tests/cases.js（window.TackCases，自检用）
 */
(function () {
  'use strict';
  const C = window.TackCore;
  const SVG_NS = 'http://www.w3.org/2000/svg';
  const $ = (id) => document.getElementById(id);

  /* ============================ 常量与坐标映射 ============================ */
  const VIEW_W = 1000;
  const VIEW_H = 720;
  const WORLD = { xmin: -240, ymin: -200, xmax: 1020, ymax: 1000 };
  const PAD = 40;
  const PLAN_COLOR = { A: '#2563eb', B: '#ea580c' };
  const PLAN_SOFT = { A: '#dbeafe', B: '#ffedd5' };
  const DRAFT_KEY = 'tackboard.draft.v1';
  const SAVED_KEY = 'tackboard.saved.v1';

  const view = (function () {
    const sx = (VIEW_W - 2 * PAD) / (WORLD.xmax - WORLD.xmin);
    const sy = (VIEW_H - 2 * PAD) / (WORLD.ymax - WORLD.ymin);
    const s = Math.min(sx, sy);
    return {
      s,
      ox: (VIEW_W - (WORLD.xmax - WORLD.xmin) * s) / 2,
      oy: (VIEW_H - (WORLD.ymax - WORLD.ymin) * s) / 2
    };
  })();

  function w2s(p) {
    return { x: view.ox + (p.x - WORLD.xmin) * view.s, y: view.oy + (WORLD.ymax - p.y) * view.s };
  }
  function clientToWorld(evt) {
    const svg = $('board');
    const ctm = svg.getScreenCTM ? svg.getScreenCTM() : null;
    if (ctm && window.DOMPoint) {
      const pt = new DOMPoint(evt.clientX, evt.clientY).matrixTransform(ctm.inverse());
      return { x: WORLD.xmin + (pt.x - view.ox) / view.s, y: WORLD.ymax - (pt.y - view.oy) / view.s };
    }
    const r = svg.getBoundingClientRect();
    const vx = ((evt.clientX - r.left) / r.width) * VIEW_W;
    const vy = ((evt.clientY - r.top) / r.height) * VIEW_H;
    return { x: WORLD.xmin + (vx - view.ox) / view.s, y: WORLD.ymax - (vy - view.oy) / view.s };
  }

  function escapeHtml(v) {
    return String(v == null ? '' : v).replace(/[&<>"']/g, (ch) => ({
      '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;'
    }[ch]));
  }

  /* ============================ 状态 ============================ */
  function paramsOf(s) {
    return {
      windFromDeg: s.windFromDeg,
      noGoHalfAngleDeg: s.noGoHalfAngleDeg,
      tackPenaltySeconds: s.tackPenaltySeconds,
      table: s.table
    };
  }

  function makeDefaultState() {
    const params = paramsOf({
      windFromDeg: 0,
      noGoHalfAngleDeg: 40,
      tackPenaltySeconds: 8,
      table: C.DEFAULT_TABLE
    });
    const scene = C.clone(C.DEFAULT_SCENE);
    const res = C.generateCandidates(scene, params);
    const aCand = res.candidates.find((c) => c.kind === 'symmetric' && c.order === 1) || res.candidates[0];
    const bCand =
      res.candidates.find((c) => c.kind === 'endpoint' && c.endpoint === 'B') ||
      res.candidates.find((c) => c.kind === 'symmetric' && c.order === -1) ||
      res.candidates[1];
    return {
      version: 1,
      windFromDeg: 0,
      noGoHalfAngleDeg: 40,
      tackPenaltySeconds: 8,
      table: C.clone(C.DEFAULT_TABLE),
      scene,
      activePlan: 'A',
      selected: null,
      drawMode: false,
      plans: {
        A: { name: '方案 A · 对称近舷（左舷先）', tacks: C.clone(aCand.tacks) },
        B: { name: '方案 B · 绕岸界端点 B', tacks: C.clone(bCand.tacks) }
      },
      saved: loadSavedRecords()
    };
  }

  function loadSavedRecords() {
    try {
      const arr = JSON.parse(localStorage.getItem(SAVED_KEY) || '[]');
      return Array.isArray(arr) ? arr : [];
    } catch (e) {
      return [];
    }
  }

  let state = null;
  let evals = { A: null, B: null };
  let candResult = { candidates: [], rejected: [], bestTackAngleDeg: 50 };

  function loadDraft() {
    try {
      const raw = localStorage.getItem(DRAFT_KEY);
      if (!raw) return null;
      const d = JSON.parse(raw);
      if (!d || !d.scene || !d.plans || !Array.isArray(d.table)) return null;
      const base = makeDefaultState();
      return {
        ...base,
        ...d,
        scene: d.scene || base.scene,
        plans: {
          A: Object.assign({ name: base.plans.A.name, tacks: [] }, d.plans.A),
          B: Object.assign({ name: base.plans.B.name, tacks: [] }, d.plans.B)
        },
        selected: null,
        drawMode: false,
        saved: loadSavedRecords()
      };
    } catch (e) {
      return null;
    }
  }

  let draftTimer = null;
  function saveDraftSoon() {
    clearTimeout(draftTimer);
    draftTimer = setTimeout(() => {
      try {
        const snap = {
          version: 1,
          windFromDeg: state.windFromDeg,
          noGoHalfAngleDeg: state.noGoHalfAngleDeg,
          tackPenaltySeconds: state.tackPenaltySeconds,
          table: state.table,
          scene: state.scene,
          activePlan: state.activePlan,
          plans: state.plans
        };
        localStorage.setItem(DRAFT_KEY, JSON.stringify(snap));
      } catch (e) { /* 存储不可用时静默 */ }
    }, 250);
  }
  function persistSaved() {
    try {
      localStorage.setItem(SAVED_KEY, JSON.stringify(state.saved));
    } catch (e) {
      toast('本机存档写入失败（浏览器存储不可用），可改用导出文件', true);
    }
  }

  /* ============================ Toast / 下载 ============================ */
  let toastTimer = null;
  function toast(msg, isErr) {
    const el = $('toast');
    el.textContent = msg;
    el.classList.toggle('err', !!isErr);
    el.hidden = false;
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => { el.hidden = true; }, 3200);
  }

  function downloadFile(filename, text, mime) {
    try {
      const blob = new Blob([text], { type: (mime || 'application/json') + ';charset=utf-8' });
      const url = URL.createObjectURL(blob);
      const a = document.createElement('a');
      a.href = url;
      a.download = filename;
      document.body.appendChild(a);
      a.click();
      a.remove();
      setTimeout(() => URL.revokeObjectURL(url), 4000);
      return true;
    } catch (e) {
      toast('导出失败：' + e.message, true);
      return false;
    }
  }
  function timestamp() {
    const d = new Date();
    const p = (n) => String(n).padStart(2, '0');
    return d.getFullYear() + p(d.getMonth() + 1) + p(d.getDate()) + '-' + p(d.getHours()) + p(d.getMinutes()) + p(d.getSeconds());
  }

  /* ============================ 派生计算 ============================ */
  function recompute() {
    const p = paramsOf(state);
    evals.A = C.evaluatePlan(state.plans.A, state.scene, p);
    evals.B = C.evaluatePlan(state.plans.B, state.scene, p);
    candResult = C.generateCandidates(state.scene, p);
    rebuildTimelines();
  }

  /* ============================ SVG 构建辅助 ============================ */
  function svgEl(name, attrs, parent) {
    const n = document.createElementNS(SVG_NS, name);
    if (attrs) {
      for (const k of Object.keys(attrs)) {
        const v = attrs[k];
        if (k === 'text') n.textContent = v == null ? '' : String(v);
        else if (v != null) n.setAttribute(k, v);
      }
    }
    if (parent) parent.appendChild(n);
    return n;
  }
  function clearLayer(id) {
    const g = $(id);
    while (g.firstChild) g.removeChild(g.firstChild);
    return g;
  }
  function starPath(cx, cy, rOut, rIn, points) {
    let d = '';
    for (let i = 0; i < points * 2; i++) {
      const r = i % 2 === 0 ? rOut : rIn;
      const a = -Math.PI / 2 + (i * Math.PI) / points;
      const x = cx + r * Math.cos(a);
      const y = cy + r * Math.sin(a);
      d += (i === 0 ? 'M' : 'L') + x.toFixed(2) + ' ' + y.toFixed(2) + ' ';
    }
    return d + 'Z';
  }

  /* ============================ 棋盘渲染 ============================ */
  function renderBoard() {
    renderGrid();
    renderCone();
    renderShore();
    renderRoutes();
    renderFx();
    renderMarkers();
    renderDrawPreview();
    renderCompass();
    renderBoat();
  }

  function renderGrid() {
    const g = clearLayer('gridLayer');
    // 绘图区边框
    const tl = w2s({ x: WORLD.xmin, y: WORLD.ymax });
    const br = w2s({ x: WORLD.xmax, y: WORLD.ymin });
    svgEl('rect', { x: tl.x, y: tl.y, width: br.x - tl.x, height: br.y - tl.y, fill: 'none', stroke: '#c9d6e6', 'stroke-width': 1.2 }, g);
    for (let x = Math.ceil(WORLD.xmin / 100) * 100; x <= WORLD.xmax; x += 100) {
      const a = w2s({ x, y: WORLD.ymin });
      const b = w2s({ x, y: WORLD.ymax });
      const major = x % 200 === 0;
      svgEl('line', { x1: a.x, y1: a.y, x2: b.x, y2: b.y, stroke: major ? '#d7e1ee' : '#e8eef6', 'stroke-width': major ? 1.1 : 0.8 }, g);
      if (major) {
        svgEl('text', { x: a.x, y: br.y + 15, 'text-anchor': 'middle', 'font-size': 10, fill: '#94a3b8', text: String(x) }, g);
      }
    }
    for (let y = Math.ceil(WORLD.ymin / 100) * 100; y <= WORLD.ymax; y += 100) {
      const a = w2s({ x: WORLD.xmin, y });
      const b = w2s({ x: WORLD.xmax, y });
      const major = y % 200 === 0;
      svgEl('line', { x1: a.x, y1: a.y, x2: b.x, y2: b.y, stroke: major ? '#d7e1ee' : '#e8eef6', 'stroke-width': major ? 1.1 : 0.8 }, g);
      if (major) {
        svgEl('text', { x: tl.x - 7, y: a.y + 3, 'text-anchor': 'end', 'font-size': 10, fill: '#94a3b8', text: String(y) }, g);
      }
    }
    // 比例尺：100 m（右下角留白，避开左下角图例）
    const barX = 852, barY = 700, barLen = 100 * view.s;
    svgEl('line', { x1: barX, y1: barY, x2: barX + barLen, y2: barY, stroke: '#475569', 'stroke-width': 3 }, g);
    svgEl('line', { x1: barX, y1: barY - 5, x2: barX, y2: barY + 5, stroke: '#475569', 'stroke-width': 2 }, g);
    svgEl('line', { x1: barX + barLen, y1: barY - 5, x2: barX + barLen, y2: barY + 5, stroke: '#475569', 'stroke-width': 2 }, g);
    svgEl('text', { x: barX + barLen / 2, y: barY - 8, 'text-anchor': 'middle', 'font-size': 11, fill: '#475569', 'font-weight': 700, text: '100 m' }, g);
    svgEl('text', { x: tl.x, y: 24, 'font-size': 11, fill: '#94a3b8', text: '坐标单位：米（x 东 / y 北）' }, g);
  }

  function renderCone() {
    const g = clearLayer('coneLayer');
    const S = state.scene.S;
    const phi = state.windFromDeg;
    const noGo = state.noGoHalfAngleDeg;
    const R = 780;
    const apex = w2s(S);
    const edge = (theta) => {
      const u = C.headingVector(theta);
      return w2s({ x: S.x + R * u.x, y: S.y + R * u.y });
    };
    // 扇形（采样多边形，避免 arc 扫向问题）
    const steps = 36;
    let d = 'M' + apex.x.toFixed(1) + ' ' + apex.y.toFixed(1);
    for (let i = 0; i <= steps; i++) {
      const theta = phi - noGo + (2 * noGo * i) / steps;
      const p = edge(theta);
      d += ' L' + p.x.toFixed(1) + ' ' + p.y.toFixed(1);
    }
    d += ' Z';
    svgEl('path', { d, fill: 'rgba(220,38,38,0.08)', stroke: 'rgba(220,38,38,0.45)', 'stroke-width': 1.4 }, g);
    for (const theta of [phi - noGo, phi + noGo]) {
      const p = edge(theta);
      svgEl('line', { x1: apex.x, y1: apex.y, x2: p.x, y2: p.y, stroke: '#dc2626', 'stroke-width': 1.4, 'stroke-dasharray': '7 6', opacity: 0.75 }, g);
    }
    const center = edge(phi);
    svgEl('line', { x1: apex.x, y1: apex.y, x2: center.x, y2: center.y, stroke: '#dc2626', 'stroke-width': 1.2, 'stroke-dasharray': '2 6', opacity: 0.4 }, g);
    const labelP = edge(phi);
    svgEl('text', {
      x: labelP.x, y: labelP.y - 6, 'text-anchor': 'middle', 'font-size': 12.5, 'font-weight': 800,
      fill: '#b91c1c', class: 'halo', text: '禁航区 ±' + noGo + '°'
    }, g);
  }

  function renderShore() {
    const g = clearLayer('shoreLayer');
    const A = w2s(state.scene.shore.A);
    const B = w2s(state.scene.shore.B);
    const dx = B.x - A.x, dy = B.y - A.y;
    const Ls = Math.hypot(dx, dy) || 1;
    const ux = dx / Ls, uy = dy / Ls;
    const nx = -uy, ny = ux; // 法向（用于岸线短划线）
    // 陆侧短划线
    for (let t = 16; t < Ls - 12; t += 27) {
      const cx = A.x + ux * t, cy = A.y + uy * t;
      svgEl('line', { x1: cx, y1: cy, x2: cx + nx * 10, y2: cy + ny * 10, stroke: '#8a6d3b', 'stroke-width': 1.6, opacity: 0.55, 'stroke-linecap': 'round' }, g);
    }
    svgEl('line', { x1: A.x, y1: A.y, x2: B.x, y2: B.y, stroke: '#e6cda0', 'stroke-width': 16, 'stroke-linecap': 'round' }, g);
    svgEl('line', { x1: A.x, y1: A.y, x2: B.x, y2: B.y, stroke: '#b0894f', 'stroke-width': 3.5, 'stroke-linecap': 'round' }, g);
    const mx = (A.x + B.x) / 2 + nx * 20;
    const my = (A.y + B.y) / 2 + ny * 20;
    svgEl('text', { x: mx, y: my, 'text-anchor': 'middle', 'font-size': 12.5, 'font-weight': 800, fill: '#6b4f1d', class: 'halo', text: '岸界（有限线段）' }, g);

    for (const ep of ['A', 'B']) {
      const p = ep === 'A' ? A : B;
      const grp = svgEl('g', { class: 'handle', 'data-drag': 'shore' + ep }, g);
      svgEl('rect', { x: p.x - 7, y: p.y - 7, width: 14, height: 14, rx: 3, fill: '#f7e7c4', stroke: '#7c5a2e', 'stroke-width': 2 }, grp);
      svgEl('circle', { cx: p.x, cy: p.y, r: 20, class: 'tack-hit', 'data-drag': 'shore' + ep }, grp);
      const lx = p.x + (ep === 'A' ? -12 : 12);
      const anchor = ep === 'A' ? 'end' : 'start';
      svgEl('text', { x: lx, y: p.y - 12, 'text-anchor': anchor, 'font-size': 12, 'font-weight': 800, fill: '#6b4f1d', class: 'halo', text: '岸端 ' + ep }, g);
    }
  }

  function currentPoseLeg(slot) {
    return pb.plan === slot && pb.pose ? pb.pose.legIndex : -1;
  }

  function renderRoutes() {
    const g = clearLayer('routeLayer');
    for (const slot of ['A', 'B']) {
      const ev = evals[slot];
      const color = PLAN_COLOR[slot];
      const pts = ev.points.map(w2s);
      const active = state.activePlan === slot;
      for (let i = 0; i < ev.legs.length; i++) {
        const leg = ev.legs[i];
        const p0 = pts[i], p1 = pts[i + 1];
        const isCurrent = currentPoseLeg(slot) === i;
        if (isCurrent) {
          svgEl('line', { x1: p0.x, y1: p0.y, x2: p1.x, y2: p1.y, stroke: '#facc15', 'stroke-width': 11, opacity: 0.4, 'stroke-linecap': 'round' }, g);
        }
        if (!leg.legal) {
          svgEl('line', { x1: p0.x, y1: p0.y, x2: p1.x, y2: p1.y, stroke: '#dc2626', 'stroke-width': 12, opacity: 0.12, 'stroke-linecap': 'round' }, g);
        }
        svgEl('line', {
          x1: p0.x, y1: p0.y, x2: p1.x, y2: p1.y,
          stroke: leg.legal ? color : '#dc2626',
          'stroke-width': leg.legal ? (active ? 4.8 : 3.8) : 5,
          'stroke-linecap': 'round',
          'stroke-dasharray': leg.legal ? null : '10 7',
          opacity: leg.legal ? (active ? 0.98 : 0.8) : 0.95
        }, g);
        // 透明加粗命中线（点击选方案 / 跳段）
        svgEl('line', {
          x1: p0.x, y1: p0.y, x2: p1.x, y2: p1.y, stroke: 'transparent', 'stroke-width': 20,
          'data-leg-slot': slot, 'data-leg-index': String(i), style: 'cursor:pointer'
        }, g);
        // 航向箭头（图标朝上，rotate(罗盘方位角) 即顺时针转到对应航向）
        if (leg.headingDeg != null) {
          const mx = (p0.x + p1.x) / 2;
          const my = (p0.y + p1.y) / 2;
          const ag = svgEl('g', { transform: 'translate(' + mx.toFixed(1) + ' ' + my.toFixed(1) + ') rotate(' + leg.headingDeg.toFixed(2) + ')' }, g);
          svgEl('path', { d: 'M0 -9 L-6.5 6 L0 3 L6.5 6 Z', fill: leg.legal ? color : '#dc2626', stroke: '#ffffff', 'stroke-width': 1.2 }, ag);
        }
      }
    }
  }

  function renderFx() {
    const g = clearLayer('fxLayer');
    for (const slot of ['A', 'B']) {
      for (const leg of evals[slot].legs) {
        const rel = leg.shore;
        if (rel.relation !== 'crossing' && rel.relation !== 'overlap' && rel.relation !== 'graze-endpoint') continue;
        const p = w2s(rel.point);
        if (rel.relation === 'graze-endpoint') {
          svgEl('circle', { cx: p.x, cy: p.y, r: 9, fill: '#fff7ed', stroke: '#d97706', 'stroke-width': 3 }, g);
          svgEl('circle', { cx: p.x, cy: p.y, r: 2.6, fill: '#d97706' }, g);
          svgEl('text', { x: p.x, y: p.y - 16, 'text-anchor': 'middle', 'font-size': 11.5, 'font-weight': 800, fill: '#92400e', class: 'halo', text: '擦端点 ' + rel.endpoint }, g);
        } else {
          svgEl('circle', { cx: p.x, cy: p.y, r: 13, fill: 'rgba(220,38,38,0.12)', stroke: '#dc2626', 'stroke-width': 2 }, g);
          svgEl('line', { x1: p.x - 8, y1: p.y - 8, x2: p.x + 8, y2: p.y + 8, stroke: '#dc2626', 'stroke-width': 3, 'stroke-linecap': 'round' }, g);
          svgEl('line', { x1: p.x + 8, y1: p.y - 8, x2: p.x - 8, y2: p.y + 8, stroke: '#dc2626', 'stroke-width': 3, 'stroke-linecap': 'round' }, g);
          svgEl('text', { x: p.x, y: p.y - 19, 'text-anchor': 'middle', 'font-size': 11.5, 'font-weight': 800, fill: '#b91c1b', class: 'halo', text: rel.relation === 'overlap' ? '与岸界重叠' : '穿越岸界' }, g);
        }
      }
    }
  }

  function renderMarkers() {
    const g = clearLayer('markerLayer');
    // 起点 S
    {
      const p = w2s(state.scene.S);
      const grp = svgEl('g', { class: 'handle', 'data-drag': 'S' }, g);
      svgEl('circle', { cx: p.x, cy: p.y, r: 12, fill: '#16a34a', stroke: '#ffffff', 'stroke-width': 3 }, grp);
      svgEl('text', { x: p.x, y: p.y + 0.5, 'text-anchor': 'middle', 'dominant-baseline': 'central', 'font-size': 12, 'font-weight': 900, fill: '#fff', text: '起' }, grp);
      svgEl('circle', { cx: p.x, cy: p.y, r: 21, class: 'tack-hit', 'data-drag': 'S' }, grp);
      svgEl('text', { x: p.x, y: p.y - 21, 'text-anchor': 'middle', 'font-size': 12.5, 'font-weight': 800, fill: '#14532d', class: 'halo', text: '起点 S（可拖）' }, g);
    }
    // 目标 T
    {
      const p = w2s(state.scene.T);
      const grp = svgEl('g', { class: 'handle', 'data-drag': 'T' }, g);
      svgEl('path', { d: starPath(p.x, p.y, 15, 6.5, 5), fill: '#ef4444', stroke: '#ffffff', 'stroke-width': 2.5 }, grp);
      svgEl('circle', { cx: p.x, cy: p.y, r: 22, class: 'tack-hit', 'data-drag': 'T' }, grp);
      svgEl('text', { x: p.x, y: p.y - 24, 'text-anchor': 'middle', 'font-size': 12.5, 'font-weight': 800, fill: '#7f1d1d', class: 'halo', text: '上风目标 T（可拖）' }, g);
    }
    // 方案换舷点
    for (const slot of ['A', 'B']) {
      const color = PLAN_COLOR[slot];
      const tacks = state.plans[slot].tacks;
      for (let j = 0; j < tacks.length; j++) {
        const p = w2s(tacks[j]);
        const selected = state.selected && state.selected.plan === slot && state.selected.index === j;
        const grp = svgEl('g', { class: 'handle', 'data-drag': 'tack', 'data-plan': slot, 'data-index': String(j) }, g);
        if (selected) {
          svgEl('path', { d: 'M0 -17 L17 0 L0 17 L-17 0 Z', transform: 'translate(' + p.x + ' ' + p.y + ')', fill: 'none', stroke: '#0f172a', 'stroke-width': 1.6, 'stroke-dasharray': '4 3', opacity: 0.8 }, grp);
        }
        svgEl('path', { d: 'M0 -12 L12 0 L0 12 L-12 0 Z', transform: 'translate(' + p.x + ' ' + p.y + ')', fill: color, stroke: '#ffffff', 'stroke-width': 2.6 }, grp);
        svgEl('circle', { cx: p.x, cy: p.y, r: 20, class: 'tack-hit', 'data-drag': 'tack', 'data-plan': slot, 'data-index': String(j) }, grp);
        svgEl('text', { x: p.x + 14, y: p.y - 13, 'text-anchor': 'start', 'font-size': 10.5, 'font-weight': 900, fill: color, class: 'halo', text: slot + '·' + (j + 1) }, g);
      }
    }
  }

  let drawPoints = [];
  function renderDrawPreview() {
    const g = clearLayer('drawLayer');
    if (!state.drawMode && drawPoints.length === 0) return;
    if (drawPoints.length > 1) {
      const sp = drawPoints.map(w2s);
      const d = sp.map((p, i) => (i === 0 ? 'M' : 'L') + p.x.toFixed(1) + ' ' + p.y.toFixed(1)).join(' ');
      svgEl('path', { d, fill: 'none', stroke: PLAN_COLOR[state.activePlan], 'stroke-width': 3.5, 'stroke-dasharray': '5 5', 'stroke-linecap': 'round' }, g);
      svgEl('circle', { cx: sp[0].x, cy: sp[0].y, r: 5, fill: PLAN_COLOR[state.activePlan] }, g);
    }
  }

  function renderCompass() {
    const g = clearLayer('compassLayer');
    const cx = 936, cy = 86;
    svgEl('circle', { cx, cy, r: 46, fill: 'rgba(255,255,255,0.94)', stroke: '#cbd5e1', 'stroke-width': 1.5 }, g);
    for (let i = 0; i < 12; i++) {
      const a = i * 30 * (Math.PI / 180);
      const r1 = i % 3 === 0 ? 38 : 41;
      const r2 = 44;
      svgEl('line', {
        x1: cx + Math.sin(a) * r1, y1: cy - Math.cos(a) * r1,
        x2: cx + Math.sin(a) * r2, y2: cy - Math.cos(a) * r2,
        stroke: '#94a3b8', 'stroke-width': i % 3 === 0 ? 2 : 1
      }, g);
    }
    svgEl('text', { x: cx, y: cy - 28, 'text-anchor': 'middle', 'font-size': 12, 'font-weight': 900, fill: '#0f2742', text: 'N' }, g);
    svgEl('text', { x: cx + 30, y: cy + 4, 'text-anchor': 'middle', 'font-size': 10, fill: '#64748b', text: 'E' }, g);
    svgEl('text', { x: cx, y: cy + 34, 'text-anchor': 'middle', 'font-size': 10, fill: '#64748b', text: 'S' }, g);
    svgEl('text', { x: cx - 30, y: cy + 4, 'text-anchor': 'middle', 'font-size': 10, fill: '#64748b', text: 'W' }, g);
    const arrow = svgEl('g', { transform: 'rotate(' + state.windFromDeg + ' ' + cx + ' ' + cy + ')' }, g);
    svgEl('line', { x1: cx, y1: cy + 16, x2: cx, y2: cy - 24, stroke: '#dc2626', 'stroke-width': 3, 'stroke-linecap': 'round' }, arrow);
    svgEl('path', { d: 'M' + cx + ' ' + (cy - 36) + ' L' + (cx - 7) + ' ' + (cy - 20) + ' L' + (cx + 7) + ' ' + (cy - 20) + ' Z', fill: '#dc2626' }, arrow);
    svgEl('circle', { cx, cy, r: 3.2, fill: '#0f2742' }, g);
    svgEl('text', {
      x: cx, y: cy + 62, 'text-anchor': 'middle', 'font-size': 11.5, 'font-weight': 800, fill: '#0f2742',
      class: 'halo', text: '风来向 ' + state.windFromDeg + '° · ' + C.compassLabel(state.windFromDeg)
    }, g);
  }

  /* ============================ 逐段推进（播放） ============================ */
  const pb = { plan: 'A', tau: 0, playing: false, rate: 30, raf: null, last: 0, timelines: {}, pose: null };

  function buildTimeline(slot) {
    const ev = evals[slot];
    const phases = [];
    let t = 0;
    ev.legs.forEach((leg, i) => {
      const dur = leg.timeSec == null ? 0 : leg.timeSec;
      phases.push({
        kind: 'leg', legIndex: i, start: t, end: t + dur, dur,
        from: leg.from, to: leg.to, heading: leg.headingDeg == null ? 0 : leg.headingDeg,
        legal: leg.legal, timeSec: leg.timeSec
      });
      t += dur;
      if (i < ev.legs.length - 1) {
        const loss = ev.tackPenaltySeconds;
        phases.push({
          kind: 'tack', vertexIndex: i + 1, start: t, end: t + loss, dur: loss,
          at: ev.points[i + 1], hFrom: leg.headingDeg == null ? 0 : leg.headingDeg,
          hTo: ev.legs[i + 1].headingDeg == null ? 0 : ev.legs[i + 1].headingDeg
        });
        t += loss;
      }
    });
    return { phases, total: t };
  }
  function rebuildTimelines() {
    pb.timelines = { A: buildTimeline('A'), B: buildTimeline('B') };
    const tl = pb.timelines[pb.plan];
    if (tl) pb.tau = Math.min(pb.tau, tl.total);
  }

  function poseAt(slot, tau) {
    const tl = pb.timelines[slot];
    if (!tl || !tl.phases.length) {
      return { x: state.scene.S.x, y: state.scene.S.y, heading: 0, legIndex: -1, kind: 'empty' };
    }
    for (const ph of tl.phases) {
      if (tau <= ph.end + 1e-9) {
        if (ph.kind === 'leg') {
          const f = ph.dur > 1e-9 ? C.clamp((tau - ph.start) / ph.dur, 0, 1) : 0;
          return {
            x: ph.from.x + (ph.to.x - ph.from.x) * f,
            y: ph.from.y + (ph.to.y - ph.from.y) * f,
            heading: ph.heading, kind: 'leg', legIndex: ph.legIndex, phase: ph, f
          };
        }
        const f = ph.dur > 1e-9 ? C.clamp((tau - ph.start) / ph.dur, 0, 1) : 1;
        const e = f * f * (3 - 2 * f);
        const h = ph.hFrom + C.wrapDeg(ph.hTo - ph.hFrom) * e;
        return { x: ph.at.x, y: ph.at.y, heading: h, kind: 'tack', legIndex: -1, phase: ph, f };
      }
    }
    const lastLeg = tl.phases.filter((p) => p.kind === 'leg').pop();
    const T = state.scene.T;
    return { x: T.x, y: T.y, heading: lastLeg ? lastLeg.heading : 0, kind: 'end', legIndex: evals[slot].legs.length - 1 };
  }

  function renderBoat() {
    const g = clearLayer('boatLayer');
    const pose = poseAt(pb.plan, pb.tau);
    pb.pose = pose;
    const p = w2s(pose);
    const grp = svgEl('g', { transform: 'translate(' + p.x.toFixed(1) + ' ' + p.y.toFixed(1) + ') rotate(' + pose.heading.toFixed(2) + ')' }, g);
    // 帆艇图标（船头朝本地 -y，故 rotate(罗盘方位角) 即对准航向）
    svgEl('path', { d: 'M -11 7 L 11 7 L 7 12.5 L -7 12.5 Z', fill: '#1f2937', stroke: '#0f172a', 'stroke-width': 1 }, grp);
    svgEl('line', { x1: 0, y1: -15, x2: 0, y2: 8, stroke: '#1f2937', 'stroke-width': 1.7 }, grp);
    svgEl('path', { d: 'M 1.5 -13 L 1.5 5 L 10.5 5 Z', fill: '#ffffff', stroke: '#334155', 'stroke-width': 1 }, grp);
    svgEl('path', { d: 'M -1.5 -11 L -1.5 5 L -9.5 5 Z', fill: '#dbeafe', stroke: '#334155', 'stroke-width': 0.9 }, grp);
    svgEl('path', { d: 'M 0 -15 L 7 -13 L 0 -11 Z', fill: '#dc2626' }, grp);
  }

  function updatePbReadout() {
    const el = $('pbReadout');
    const slot = pb.plan;
    const ev = evals[slot];
    const tl = pb.timelines[slot];
    const total = tl ? tl.total : 0;
    const pose = pb.pose || poseAt(slot, pb.tau);
    pb.pose = pose;
    const head = '方案 <b>' + slot + '</b> · 已推演 <b>' + C.formatClock(pb.tau) + '</b> / ' + C.formatClock(total);
    if (pose.kind === 'leg') {
      const leg = ev.legs[pose.legIndex];
      const sideCN = leg.tackSide === 'port' ? '左舷受风' : leg.tackSide === 'starboard' ? '右舷受风' : '—';
      el.innerHTML = head +
        ' &nbsp;|&nbsp; 第 ' + (pose.legIndex + 1) + '/' + ev.legs.length + ' 段' +
        (leg.legal ? '' : ' <b style="color:#b91c1b">⚠ 失效航段</b>') +
        ' · 航向 ' + Math.round(leg.headingDeg) + '° · 相对风角 ' + C.round(leg.relAngleDeg, 1) + '°（' + sideCN + '）' +
        ' · 船速 ' + C.round(leg.speedMs, 2) + ' m/s · 段长 ' + C.round(leg.lengthM, 0) + ' m · 段用时 ' +
        (leg.timeSec == null ? '不可算' : C.formatClock(leg.timeSec));
    } else if (pose.kind === 'tack') {
      el.innerHTML = head + ' &nbsp;|&nbsp; <b style="color:#92400e">换舷机动中</b>：第 ' + pose.phase.vertexIndex +
        ' 个换舷点，固定损失 ' + ev.tackPenaltySeconds + ' 秒（航向由 ' + Math.round(pose.phase.hFrom) + '° 转至 ' + Math.round(pose.phase.hTo) + '°）';
    } else if (pose.kind === 'end') {
      el.innerHTML = head + ' &nbsp;|&nbsp; <b style="color:#166534">推演完成</b>：总时间 ' + C.formatClock(ev.totalTimeSec) +
        (ev.valid ? '（含 ' + ev.tackCount + ' 次换舷损失 ' + ev.tackLossSec + ' s）' : '（方案含失效航段，正式时间不可行）');
    } else {
      el.innerHTML = head + ' · 该方案没有航段';
    }
    const scrub = $('pbScrub');
    scrub.max = String(Math.max(1, total));
    scrub.value = String(Math.min(pb.tau, scrub.max));
  }

  function refreshPlaybackView() {
    pb.pose = poseAt(pb.plan, pb.tau);
    renderBoat();
    updatePbReadout();
    const expectedLeg = pb.pose.kind === 'leg' ? pb.pose.legIndex : -1;
    if (expectedLeg !== pb._renderedLeg || pb.plan !== pb._renderedPlan) {
      pb._renderedLeg = expectedLeg;
      pb._renderedPlan = pb.plan;
      renderBoard();
      renderCompare();
    }
  }

  function setPlaying(on) {
    pb.playing = on;
    const btn = $('btnPbPlay');
    btn.classList.toggle('playing', on);
    btn.textContent = on ? '⏸ 暂停' : '▶ 播放';
    btn.setAttribute('aria-pressed', String(on));
    if (on) {
      const tl = pb.timelines[pb.plan];
      if (pb.tau >= tl.total - 1e-6) pb.tau = 0;
      pb.last = performance.now();
      cancelAnimationFrame(pb.raf);
      const loop = (ts) => {
        if (!pb.playing) return;
        const dt = Math.min(0.1, (ts - pb.last) / 1000);
        pb.last = ts;
        pb.tau += dt * pb.rate;
        const tl2 = pb.timelines[pb.plan];
        if (pb.tau >= tl2.total) {
          pb.tau = tl2.total;
          refreshPlaybackView();
          setPlaying(false);
          return;
        }
        refreshPlaybackView();
        pb.raf = requestAnimationFrame(loop);
      };
      pb.raf = requestAnimationFrame(loop);
    } else {
      cancelAnimationFrame(pb.raf);
    }
  }

  function stepToLeg(direction) {
    setPlaying(false);
    const tl = pb.timelines[pb.plan];
    const legPhases = tl.phases.filter((p) => p.kind === 'leg');
    const cur = pb.pose || poseAt(pb.plan, pb.tau);
    let target;
    if (direction > 0) {
      target = legPhases.find((p) => p.start > pb.tau + 0.05) || legPhases[legPhases.length - 1];
    } else {
      const before = legPhases.filter((p) => p.start <= pb.tau + 0.05);
      target = before.length ? before[before.length - 1] : legPhases[0];
    }
    if (target) {
      pb.tau = target.start + 1e-6;
      pb.pose = poseAt(pb.plan, pb.tau);
      refreshPlaybackView();
      renderBoard();
      renderCompare();
    }
  }

  function jumpToLeg(slot, legIndex) {
    setActivePlan(slot, true);
    pb.plan = slot;
    const tl = pb.timelines[slot];
    const ph = tl.phases.find((p) => p.kind === 'leg' && p.legIndex === legIndex);
    if (ph) pb.tau = ph.start + 1e-6;
    pb.pose = poseAt(slot, pb.tau);
    pb._renderedLeg = -999;
    refreshPlaybackView();
    renderBoard();
    renderCompare();
  }

  /* ============================ 对照面板 ============================ */
  function renderCompare() {
    const root = $('comparePanel');
    const bothValid = evals.A.valid && evals.B.valid;
    let faster = null;
    if (bothValid) {
      const d = evals.A.totalTimeSec - evals.B.totalTimeSec;
      if (Math.abs(d) > 1e-9) faster = d < 0 ? 'A' : 'B';
    }
    root.innerHTML = ['A', 'B'].map((slot) => {
      const ev = evals[slot];
      const p = state.plans[slot];
      const color = PLAN_COLOR[slot];
      const active = state.activePlan === slot;
      let pill = '';
      if (!ev.valid) {
        pill = '<span class="verdict-pill invalid">含失效航段</span>';
      } else if (faster === slot) {
        const other = slot === 'A' ? 'B' : 'A';
        const d = Math.abs(ev.totalTimeSec - evals[other].totalTimeSec);
        pill = '<span class="verdict-pill faster">🏆 比方案 ' + other + ' 快 ' + C.formatDurationCN(d) + '</span>';
      } else if (faster) {
        const other = slot === 'A' ? 'B' : 'A';
        const d = Math.abs(ev.totalTimeSec - evals[other].totalTimeSec);
        pill = '<span class="verdict-pill slower">比方案 ' + other + ' 慢 ' + C.formatDurationCN(d) + '</span>';
      } else {
        pill = '<span class="verdict-pill slower">时间相同</span>';
      }
      const timeMain = ev.valid
        ? '<div class="time-main">' + C.formatClock(ev.totalTimeSec) + '</div>'
        : '<div class="time-main invalid">不可行 · 含失效段</div>';
      const timeSub = ev.valid
        ? '<span class="time-sub">' + C.round(ev.totalTimeSec, 1) + ' 秒 · 帆航 ' + C.formatClock(ev.sailTimeSec) + '</span>'
        : '<span class="time-sub">按表临时估算 ' + C.formatClock(ev.provisionalTimeSec) + '（仅供课堂参考）</span>';

      const rows = ev.legs.map((l, i) => {
        const cur = pb.plan === slot && pb.pose && pb.pose.kind === 'leg' && pb.pose.legIndex === i;
        let badge;
        if (l.shore.relation === 'graze-endpoint') {
          badge = '<span class="leg-badge graze" title="' + escapeHtml(l.shore.detail) + '">擦端点</span>';
        } else if (!l.legal) {
          badge = '<span class="leg-badge bad" title="' + escapeHtml(l.reasons.join('；')) + '">失效</span>';
        } else if (l.atBoundary) {
          badge = '<span class="leg-badge graze" title="相对风角恰为禁航边界，临界可航">临界</span>';
        } else {
          badge = '<span class="leg-badge ok">合法</span>';
        }
        const rowCls = (l.legal ? '' : 'leg-bad ') + (l.shore.relation === 'graze-endpoint' ? 'leg-graze ' : '') + (cur ? 'current-leg' : '');
        return '<tr class="' + rowCls.trim() + '">' +
          '<td><button class="leg-jump" data-jump-leg="' + i + '" data-plan="' + slot + '" title="逐段推进到第 ' + (i + 1) + ' 段">第' + (i + 1) + '段</button></td>' +
          '<td>' + (l.headingDeg == null ? '—' : Math.round(l.headingDeg)) + '°</td>' +
          '<td>' + (l.relAngleDeg == null ? '—' : C.round(l.relAngleDeg, 1)) + '°</td>' +
          '<td>' + C.round(l.speedMs, 2) + '</td>' +
          '<td>' + C.round(l.lengthM, 0) + '</td>' +
          '<td>' + (l.timeSec == null ? '—' : C.formatClock(l.timeSec)) + '</td>' +
          '<td>' + badge + '</td>' +
        '</tr>';
      }).join('');

      const issues = ev.problems.slice(0, 4).map((x) => '<li>' + escapeHtml(x) + '</li>').join('');
      const warns = ev.warnings.slice(0, 3).map((x) => '<li>' + escapeHtml(x) + '</li>').join('');

      return '<div class="plan-card slot-' + slot + (active ? ' active-slot-' + slot : '') + '" data-slot="' + slot + '">' +
        '<div class="plan-head">' +
          '<span class="plan-dot ' + slot + '" style="background:' + color + '"></span>' +
          '<input class="plan-name" data-bind-plan-name="' + slot + '" value="' + escapeHtml(p.name) + '" aria-label="方案 ' + slot + ' 名称">' +
          '<span class="slot-tag ' + slot + '">方案 ' + slot + '</span>' +
        '</div>' +
        '<div class="time-line">' + timeMain + pill + '</div>' +
        '<div class="time-line">' + timeSub + '</div>' +
        '<div class="stat-row">' +
          '<span class="stat">航程 <b>' + C.round(ev.totalDistanceM, 0) + ' m</b></span>' +
          '<span class="stat">换舷 <b>' + ev.tackCount + '</b> 次</span>' +
          '<span class="stat">损失 <b>' + ev.tackLossSec + ' s</b></span>' +
          '<span class="stat">风 <b>' + state.windFromDeg + '°</b></span>' +
        '</div>' +
        '<div class="leg-table-wrap"><table class="leg-table"><thead><tr>' +
          '<th>段</th><th>航向</th><th>相对角</th><th>速m/s</th><th>长m</th><th>用时</th><th>判定</th>' +
        '</tr></thead><tbody>' + rows + '</tbody></table></div>' +
        (issues ? '<ul class="issue-list">' + issues + '</ul>' : '') +
        (warns ? '<ul class="warn-list">' + warns + '</ul>' : '') +
        '<div class="plan-actions">' +
          '<button class="btn mini" type="button" data-save-plan="' + slot + '">💾 保存方案</button>' +
          '<button class="btn mini" type="button" data-export-plan="' + slot + '">⬇ 计算依据 JSON</button>' +
        '</div>' +
      '</div>';
    }).join('');
  }

  /* ============================ 候选面板 ============================ */
  function renderCandidates() {
    const root = $('candidatePanel');
    const { candidates, rejected, bestTackAngleDeg } = candResult;
    let html = '<p class="hint compact">表选最佳迎风舷角 β* = <b>' + bestTackAngleDeg + '°</b>（最大化 v(θ)·cosθ）。点击“装入”会替换对应方案的换舷点，可继续拖拽微调。</p>';
    if (!candidates.length) {
      html += '<div class="cand-empty">当前风、船速表与岸界下没有合法候选。<br>请放宽禁航角、调整船速表或拖动岸界/目标。</div>';
    } else {
      html += candidates.map((c) => {
        const ev = c.evaluation;
        const legSummary = ev.legs.map((l, i) => {
          const side = l.tackSide === 'port' ? '左' : l.tackSide === 'starboard' ? '右' : '—';
          return '<li>段' + (i + 1) + '：航向 ' + (l.headingDeg == null ? '—' : Math.round(l.headingDeg)) + '° / 相对 ' +
            C.round(l.relAngleDeg, 1) + '°（' + side + '舷）· ' + C.round(l.speedMs, 2) + ' m/s · ' +
            (l.timeSec == null ? '不可算' : C.formatClock(l.timeSec)) +
            (l.shore.relation === 'graze-endpoint' ? ' · <span style="color:#92400e">擦端点' + l.shore.endpoint + '</span>' : '') +
            (l.legal ? '' : ' · <span style="color:#b91c1b">失效</span>') + '</li>';
        }).join('');
        return '<div class="cand-card' + (c.rank === 1 ? ' best' : '') + '">' +
          '<div class="cand-head"><span class="cand-rank">' + c.rank + '</span>' +
          '<span class="cand-name">' + escapeHtml(c.name) + '</span>' +
          '<span class="cand-time">' + C.formatClock(ev.totalTimeSec) + '</span></div>' +
          '<div class="cand-meta">航程 ' + C.round(ev.totalDistanceM, 0) + ' m · 换舷 ' + ev.tackCount + ' 次（损失 ' + ev.tackLossSec + ' s）' +
          ' · 总 ' + C.round(ev.totalTimeSec, 1) + ' s</div>' +
          '<ul class="cand-legs">' + legSummary + '</ul>' +
          '<div class="cand-actions">' +
            '<button class="btn mini" type="button" data-apply-cand="' + c.id + '" data-slot="A">装入方案 A</button>' +
            '<button class="btn mini" type="button" data-apply-cand="' + c.id + '" data-slot="B">装入方案 B</button>' +
          '</div>' +
        '</div>';
      }).join('');
    }
    if (rejected.length) {
      html += '<details class="rejected-box"><summary>不可行候选（' + rejected.length + '）及原因</summary>' +
        rejected.map((c) => '<div class="rejected-item"><b>' + escapeHtml(c.name) + '</b>：' +
          escapeHtml(c.evaluation.problems.slice(0, 2).join('；') || '未知原因') + '</div>').join('') +
        '</details>';
    }
    root.innerHTML = html;
  }

  /* ============================ 存档面板 ============================ */
  function renderArchive() {
    const root = $('archivePanel');
    if (!state.saved.length) {
      root.innerHTML = '<div class="archive-empty">还没有存档。<br>用顶部“💾 保存两个方案与依据”或卡片上的“保存方案”。<br>工作区会自动暂存在本机浏览器。</div>';
      return;
    }
    root.innerHTML = state.saved.slice().reverse().map((rec) => {
      const date = new Date(rec.createdAt);
      const dateStr = isNaN(date) ? '' : date.toLocaleString('zh-CN', { month: '2-digit', day: '2-digit', hour: '2-digit', minute: '2-digit' });
      const kindClass = rec.kind === 'comparison' ? '' : 'plan';
      const kindText = rec.kind === 'comparison' ? 'A+B 对照' : '方案 ' + rec.slot;
      const verdict = rec.kind === 'comparison' && rec.comparison ? escapeHtml(rec.comparison.verdict) : '';
      return '<div class="archive-record" data-record="' + rec.id + '">' +
        '<div class="ar-head"><span class="ar-kind ' + kindClass + '">' + kindText + '</span>' +
        '<span class="ar-label">' + escapeHtml(rec.label || '未命名存档') + '</span>' +
        '<span class="ar-date">' + dateStr + '</span></div>' +
        (verdict ? '<div class="ar-verdict">' + verdict + '</div>' : '') +
        '<div class="ar-actions">' +
          '<button class="btn mini" type="button" data-load-record="' + rec.id + '">载入</button>' +
          '<button class="btn mini" type="button" data-export-record="' + rec.id + '">导出 JSON</button>' +
          (rec.kind === 'comparison' ? '<button class="btn mini" type="button" data-export-md-record="' + rec.id + '">导出报告 MD</button>' : '') +
          '<button class="btn mini danger" type="button" data-delete-record="' + rec.id + '">删除</button>' +
        '</div>' +
      '</div>';
    }).join('');
  }

  /* ============================ 保存 / 导出动作 ============================ */
  function workspaceSnapshot() {
    return {
      version: 1,
      windFromDeg: state.windFromDeg,
      noGoHalfAngleDeg: state.noGoHalfAngleDeg,
      tackPenaltySeconds: state.tackPenaltySeconds,
      table: C.clone(state.table),
      scene: C.clone(state.scene),
      activePlan: state.activePlan,
      plans: C.clone(state.plans)
    };
  }

  function saveBoth() {
    recompute();
    const cmp = C.buildComparisonBasis({ state, evA: evals.A, evB: evals.B });
    const rec = {
      id: 'rec-' + Date.now() + '-' + Math.floor(Math.random() * 1e4),
      kind: 'comparison',
      createdAt: new Date().toISOString(),
      label: 'A/B 对照 · 风来向 ' + state.windFromDeg + '°（' + C.compassLabel(state.windFromDeg) + '）',
      verdict: cmp.verdict,
      comparison: cmp,
      snapshot: workspaceSnapshot()
    };
    state.saved.push(rec);
    persistSaved();
    renderArchive();
    const md = C.renderComparisonMarkdown(cmp);
    const ok = downloadFile('换舷策略-A-B两方案计算依据-' + timestamp() + '.md', md, 'text/markdown');
    toast(ok ? '已保存两个方案及计算依据到方案库，并下载 Markdown 报告' : '已存入方案库；报告下载被浏览器拦截，可在存档中导出', !ok);
  }

  function savePlan(slot) {
    recompute();
    const basis = C.buildPlanBasis({
      slot, name: state.plans[slot].name, plan: state.plans[slot],
      scene: state.scene, params: paramsOf(state), evaluation: evals[slot]
    });
    const rec = {
      id: 'rec-' + Date.now() + '-' + Math.floor(Math.random() * 1e4),
      kind: 'plan', slot,
      createdAt: new Date().toISOString(),
      label: '方案 ' + slot + ' · ' + state.plans[slot].name,
      basis
    };
    state.saved.push(rec);
    persistSaved();
    renderArchive();
    const ok = downloadFile('换舷策略-方案' + slot + '-计算依据-' + timestamp() + '.json', JSON.stringify(basis, null, 2), 'application/json');
    toast(ok ? '方案 ' + slot + ' 的计算依据已保存并导出 JSON' : '方案 ' + slot + ' 已存入方案库（导出失败）', !ok);
  }

  function exportPlan(slot) {
    recompute();
    const basis = C.buildPlanBasis({
      slot, name: state.plans[slot].name, plan: state.plans[slot],
      scene: state.scene, params: paramsOf(state), evaluation: evals[slot]
    });
    downloadFile('换舷策略-方案' + slot + '-计算依据-' + timestamp() + '.json', JSON.stringify(basis, null, 2), 'application/json');
  }

  function exportReport() {
    recompute();
    const cmp = C.buildComparisonBasis({ state, evA: evals.A, evB: evals.B });
    downloadFile('换舷策略-A-B对照报告-' + timestamp() + '.md', C.renderComparisonMarkdown(cmp), 'text/markdown');
    toast('已导出 A/B 对照与逐段计算依据（Markdown）');
  }

  function loadRecord(id) {
    const rec = state.saved.find((r) => r.id === id);
    if (!rec) return;
    if (rec.kind === 'comparison' && rec.snapshot) {
      const snap = rec.snapshot;
      const saved = state.saved;
      state = Object.assign(makeDefaultState(), snap, { saved });
      syncAllControls();
      renderTableEditor();
      recompute();
      pb.plan = state.activePlan; pb.tau = 0; setPlaying(false);
      renderAll();
      saveDraftSoon();
      toast('已载入对照存档：' + (rec.label || ''));
    } else if (rec.kind === 'plan' && rec.basis) {
      const b = rec.basis;
      state.plans[rec.slot] = { name: b.name || ('方案 ' + rec.slot), tacks: (b.route.tacks || []).map((p) => ({ x: p.x, y: p.y })) };
      setActivePlan(rec.slot, true);
      recompute();
      pb.plan = rec.slot; pb.tau = 0; setPlaying(false);
      renderAll();
      saveDraftSoon();
      toast('已把存档方案载入方案 ' + rec.slot);
    }
  }

  function deleteRecord(id) {
    state.saved = state.saved.filter((r) => r.id !== id);
    persistSaved();
    renderArchive();
    toast('已删除该存档');
  }

  function exportRecord(id) {
    const rec = state.saved.find((r) => r.id === id);
    if (!rec) return;
    if (rec.kind === 'comparison') {
      downloadFile('换舷策略-对照依据-' + timestamp() + '.json', JSON.stringify(rec.comparison, null, 2));
    } else {
      downloadFile('换舷策略-方案' + rec.slot + '-依据-' + timestamp() + '.json', JSON.stringify(rec.basis, null, 2));
    }
  }
  function exportRecordMd(id) {
    const rec = state.saved.find((r) => r.id === id);
    if (rec && rec.comparison) {
      downloadFile('换舷策略-对照报告-' + timestamp() + '.md', C.renderComparisonMarkdown(rec.comparison), 'text/markdown');
    }
  }

  /* ============================ 自检弹窗 ============================ */
  function browserCheck() {
    return {
      eq(a, b, msg) { if (!Object.is(a, b)) throw new Error((msg || 'eq') + ' | expected=' + JSON.stringify(b) + ' actual=' + JSON.stringify(a)); },
      approx(a, b, eps, msg) {
        const e = typeof eps === 'number' ? eps : 1e-6;
        if (typeof a !== 'number' || typeof b !== 'number' || Math.abs(a - b) > e) throw new Error((msg || 'approx') + ' | expected≈' + b + '±' + e + ' actual=' + a);
      },
      ok(v, msg) { if (!v) throw new Error(msg || 'expected truthy'); },
      deepEq(a, b, msg) { if (JSON.stringify(a) !== JSON.stringify(b)) throw new Error(msg || 'deepEq'); }
    };
  }
  function runSelfTest() {
    const modal = $('testModal');
    const summary = $('testSummary');
    const results = $('testResults');
    results.innerHTML = '';
    summary.className = 'test-summary';
    summary.textContent = '正在运行…';
    modal.hidden = false;
    // 让弹窗先绘制
    setTimeout(() => {
      const cases = window.TackCases.buildCases(C);
      const check = browserCheck();
      let pass = 0, fail = 0;
      for (const tc of cases) {
        const row = document.createElement('div');
        row.className = 'case';
        const name = document.createElement('div');
        name.className = 't-name';
        row.appendChild(name);
        try {
          tc.run(check);
          pass++;
          row.style.borderColor = '#86efac';
          name.textContent = '✓ ' + tc.name;
        } catch (err) {
          fail++;
          row.style.borderColor = '#fca5a5';
          const e = document.createElement('div');
          e.className = 't-err';
          e.textContent = '✕ ' + ((err && err.message) || String(err));
          row.appendChild(e);
          name.textContent = '✕ ' + tc.name;
        }
        results.appendChild(row);
      }
      summary.className = 'test-summary ' + (fail ? 'fail' : 'pass');
      summary.textContent = (fail ? 'FAIL · ' : 'PASS · ') + pass + '/' + cases.length + ' 组用例通过' + (fail ? '，' + fail + ' 组失败（详见 tests/run.js）' : ' — ALL_CORE_TESTS_PASS');
      document.title = (fail ? 'FAIL ' : 'PASS ') + pass + '/' + cases.length + ' · 换舷策略板';
    }, 30);
  }

  /* ============================ 场景预设 ============================ */
  const SCENARIOS = {
    default: () => makeDefaultState(),
    crossZero: () => {
      const s = makeDefaultState();
      s.windFromDeg = 350;
      const res = C.generateCandidates(s.scene, paramsOf(s));
      const a = res.candidates.find((c) => c.kind === 'symmetric' && c.order === 1);
      if (a) s.plans.A = { name: '方案 A · 跨零风 350° 对称（左舷先）', tacks: C.clone(a.tacks) };
      return s;
    },
    tangent: () => {
      const s = makeDefaultState();
      s.windFromDeg = 0;
      s.scene = {
        S: { x: 100, y: 250 },
        T: { x: 100, y: 850 },
        shore: { A: { x: 405, y: 500 }, B: { x: 700, y: 500 } }
      };
      s.plans.B = { name: '方案 B · 精确擦岸端 A（相切）', tacks: [{ x: 405, y: 500 }] };
      const res = C.generateCandidates(s.scene, paramsOf(s));
      const a = res.candidates.find((c) => c.kind === 'symmetric' && c.order === 1);
      if (a) s.plans.A = { name: '方案 A · 对称近舷（掠过岸端外侧）', tacks: C.clone(a.tacks) };
      return s;
    },
    deadAhead: () => {
      const s = makeDefaultState();
      s.scene.T = { x: 150, y: 760 }; // S=(150,180)，目标恰在正北风轴上
      const res = C.generateCandidates(s.scene, paramsOf(s));
      const a = res.candidates.find((c) => c.kind === 'symmetric' && c.order === 1);
      const b = res.candidates.find((c) => c.kind === 'endpoint' && c.endpoint === 'B');
      if (a) s.plans.A = { name: '方案 A · 正对风之字（左舷先）', tacks: C.clone(a.tacks) };
      if (b) s.plans.B = { name: '方案 B · 绕岸端 B', tacks: C.clone(b.tacks) };
      return s;
    }
  };

  function loadScenario(name) {
    const builder = SCENARIOS[name];
    if (!builder) return;
    const saved = state ? state.saved : loadSavedRecords();
    state = builder();
    state.saved = saved;
    state.selected = null;
    state.drawMode = false;
    drawPoints = [];
    syncAllControls();
    renderTableEditor();
    recompute();
    pb.plan = state.activePlan;
    pb.tau = 0;
    setPlaying(false);
    renderAll();
    saveDraftSoon();
    const names = { default: '默认课堂场景', crossZero: '角度跨零场景（风 350°，路线保留/重判）', tangent: '岸界端点相切场景', deadAhead: '目标正对风场景' };
    toast('已载入：' + (names[name] || name));
  }

  /* ============================ 控件同步与表格编辑 ============================ */
  function syncAllControls() {
    $('windRange').value = String(state.windFromDeg);
    $('windNumber').value = String(state.windFromDeg);
    $('windName').textContent = C.compassLabel(state.windFromDeg) + '风 ' + state.windFromDeg + '°';
    $('noGoRange').value = String(state.noGoHalfAngleDeg);
    $('noGoNumber').value = String(state.noGoHalfAngleDeg);
    $('noGoValue').textContent = '±' + state.noGoHalfAngleDeg + '°';
    $('tackLossNumber').value = String(state.tackPenaltySeconds);
    document.querySelectorAll('[data-coord]').forEach((inp) => {
      const path = inp.dataset.coord.split('.');
      let v = state;
      for (const k of path) v = v[k];
      inp.value = String(C.round(v, 1));
    });
    syncPlanTabs();
    syncDrawButton();
    $('btnDeleteTack').disabled = !state.selected;
    $('pbRate').value = String(pb.rate);
  }

  function syncPlanTabs() {
    document.querySelectorAll('[data-active-plan]').forEach((b) => {
      b.classList.toggle('active', b.dataset.activePlan === state.activePlan);
    });
  }
  function syncDrawButton() {
    const btn = $('btnDraw');
    btn.classList.toggle('active', state.drawMode);
    btn.textContent = state.drawMode ? '● 手绘中（Esc 取消）' : '✏️ 手绘路线';
    $('drawHint').hidden = !state.drawMode;
  }

  function renderTableEditor() {
    const body = $('tableBody');
    body.innerHTML = state.table.map((r, i) =>
      '<tr data-idx="' + i + '">' +
      '<td><input type="number" step="1" min="0" max="180" data-field="angleDeg" data-row="' + i + '" value="' + C.round(Number(r.angleDeg) || 0, 2) + '" aria-label="相对风角"></td>' +
      '<td><input type="number" step="0.1" min="0" data-field="speedMs" data-row="' + i + '" value="' + C.round(Number(r.speedMs) || 0, 2) + '" aria-label="船速"></td>' +
      '<td><button class="row-del" type="button" data-del-row="' + i + '" title="删除该表行">✕</button></td>' +
      '</tr>').join('');
    updateTableHint();
  }
  function updateTableHint() {
    const t = C.normalizeTable(state.table);
    const hint = $('tableHint');
    if (!t.length) { hint.textContent = '表为空：请至少添加两行。'; return; }
    hint.textContent = '当前 ' + t.length + ' 行，角度覆盖 ' + t[0].angleDeg + '°–' + t[t.length - 1].angleDeg +
      '°；查询角超出范围时钳到端点。本表优选迎风舷角 β* = ' + candResult.bestTackAngleDeg + '°。';
  }

  function setActivePlan(slot, fromJump) {
    if (!state.plans[slot]) return;
    state.activePlan = slot;
    if (!fromJump) {
      pb.plan = slot;
      pb.tau = 0;
      setPlaying(false);
      pb.pose = poseAt(slot, 0);
    }
    syncPlanTabs();
    syncDrawButton();
    renderBoard();
    renderCompare();
    updatePbReadout();
    saveDraftSoon();
  }

  function renderAll() {
    renderBoard();
    renderCompare();
    renderCandidates();
    renderArchive();
    updateTableHint();
  }

  /* ============================ 指针拖拽 / 手绘 ============================ */
  const svg = $('board');
  let drag = null;

  function onPointerDown(e) {
    if (e.button != null && e.button !== 0) return;
    const handle = e.target.closest ? e.target.closest('[data-drag]') : null;

    if (state.drawMode) {
      e.preventDefault();
      drawPoints = [clientToWorld(e)];
      drag = { kind: 'draw', pointerId: e.pointerId };
      renderDrawPreview();
      return;
    }
    if (handle) {
      e.preventDefault();
      const kind = handle.dataset.drag;
      drag = { kind, pointerId: e.pointerId };
      if (kind === 'tack') {
        drag.plan = handle.dataset.plan;
        drag.index = Number(handle.dataset.index);
        state.activePlan = drag.plan;
        state.selected = { plan: drag.plan, index: drag.index };
        syncPlanTabs();
        $('btnDeleteTack').disabled = false;
        renderBoard();
        renderCompare();
      }
      try { svg.setPointerCapture(e.pointerId); } catch (err) { /* 某些环境不支持 */ }
    } else {
      // 点空白处取消选中
      if (state.selected) {
        state.selected = null;
        $('btnDeleteTack').disabled = true;
        renderBoard();
      }
    }
  }

  function onPointerMove(e) {
    if (!drag) return;
    const w = clientToWorld(e);
    if (drag.kind === 'draw') {
      const last = drawPoints[drawPoints.length - 1];
      if (!last || C.dist(last, w) >= 8) {
        drawPoints.push({ x: C.round(w.x, 1), y: C.round(w.y, 1) });
        renderDrawPreview();
      }
      return;
    }
    const r1 = (v) => C.round(v, 1);
    if (drag.kind === 'S') state.scene.S = { x: r1(w.x), y: r1(w.y) };
    else if (drag.kind === 'T') state.scene.T = { x: r1(w.x), y: r1(w.y) };
    else if (drag.kind === 'shoreA') state.scene.shore.A = { x: r1(w.x), y: r1(w.y) };
    else if (drag.kind === 'shoreB') state.scene.shore.B = { x: r1(w.x), y: r1(w.y) };
    else if (drag.kind === 'tack') state.plans[drag.plan].tacks[drag.index] = { x: r1(w.x), y: r1(w.y) };
    syncCoordInputsOnly();
    recompute();
    pb.pose = poseAt(pb.plan, pb.tau);
    renderBoard();
    renderCompare();
    if (drag.kind !== 'tack') renderCandidates();
    saveDraftSoon();
  }

  function onPointerUp() {
    if (!drag) return;
    const wasDraw = drag.kind === 'draw';
    drag = null;
    if (wasDraw) finishDraw();
    else saveDraftSoon();
  }

  function syncCoordInputsOnly() {
    document.querySelectorAll('[data-coord]').forEach((inp) => {
      const path = inp.dataset.coord.split('.');
      let v = state;
      for (const k of path) v = v[k];
      if (document.activeElement !== inp) inp.value = String(C.round(v, 1));
    });
  }

  function finishDraw() {
    const pts = drawPoints.slice();
    drawPoints = [];
    clearLayer('drawLayer');
    if (pts.length < 2) {
      state.drawMode = false;
      syncDrawButton();
      toast('手绘点太少，请按住鼠标拖出一条路线', true);
      return;
    }
    let simplified = C.simplifyPoints(pts, 18);
    // 去掉与共享起点/目标重合的首尾采样（路线框架已含 S 与 T）
    if (simplified.length && C.dist(simplified[0], state.scene.S) < 90) simplified.shift();
    if (simplified.length && C.dist(simplified[simplified.length - 1], state.scene.T) < 90) simplified.pop();
    const slot = state.activePlan;
    state.plans[slot].tacks = simplified;
    state.plans[slot].name = '方案 ' + slot + ' · 手绘路线（' + simplified.length + ' 个换舷点）';
    state.drawMode = false;
    state.selected = null;
    syncDrawButton();
    $('btnDeleteTack').disabled = true;
    recompute();
    pb.plan = slot; pb.tau = 0; setPlaying(false);
    renderAll();
    saveDraftSoon();
    const ev = evals[slot];
    toast('手绘路线已保留为方案 ' + slot + '（' + simplified.length + ' 个换舷点）；' +
      (ev.valid ? '全部航段合法，预计 ' + C.formatClock(ev.totalTimeSec) : '已标出失效航段与原因，可重算候选'));
  }

  function addTackAtMidpoint() {
    const slot = state.activePlan;
    const ev = evals[slot];
    let bestI = 0, bestLen = -1;
    ev.legs.forEach((l, i) => { if (l.lengthM > bestLen) { bestLen = l.lengthM; bestI = i; } });
    const A = ev.points[bestI], B = ev.points[bestI + 1];
    const mid = { x: C.round((A.x + B.x) / 2, 1), y: C.round((A.y + B.y) / 2, 1) };
    state.plans[slot].tacks.splice(bestI, 0, mid);
    state.selected = { plan: slot, index: bestI };
    $('btnDeleteTack').disabled = false;
    recompute();
    renderAll();
    saveDraftSoon();
    toast('已在最长航段中点插入换舷点，可拖动微调');
  }

  function deleteSelectedTack() {
    const sel = state.selected;
    if (!sel) return;
    const tacks = state.plans[sel.plan].tacks;
    if (sel.index >= 0 && sel.index < tacks.length) tacks.splice(sel.index, 1);
    state.selected = null;
    $('btnDeleteTack').disabled = true;
    recompute();
    renderAll();
    saveDraftSoon();
  }

  /* ============================ 事件绑定 ============================ */
  function bindEvents() {
    // 风 / 禁航 / 损失
    $('windRange').addEventListener('input', (e) => {
      state.windFromDeg = Number(e.target.value);
      $('windNumber').value = String(state.windFromDeg);
      $('windName').textContent = C.compassLabel(state.windFromDeg) + '风 ' + state.windFromDeg + '°';
      onEnvChanged();
    });
    $('windNumber').addEventListener('change', (e) => {
      let v = clampNum(Number(e.target.value), 0, 360, 0);
      state.windFromDeg = v;
      $('windRange').value = String(v);
      $('windNumber').value = String(v);
      $('windName').textContent = C.compassLabel(v) + '风 ' + v + '°';
      onEnvChanged();
    });
    $('noGoRange').addEventListener('input', (e) => {
      state.noGoHalfAngleDeg = Number(e.target.value);
      $('noGoNumber').value = String(state.noGoHalfAngleDeg);
      $('noGoValue').textContent = '±' + state.noGoHalfAngleDeg + '°';
      onEnvChanged();
    });
    $('noGoNumber').addEventListener('change', (e) => {
      const v = clampNum(Number(e.target.value), 20, 60, 40);
      state.noGoHalfAngleDeg = v;
      $('noGoRange').value = String(v);
      $('noGoNumber').value = String(v);
      $('noGoValue').textContent = '±' + v + '°';
      onEnvChanged();
    });
    $('tackLossNumber').addEventListener('change', (e) => {
      state.tackPenaltySeconds = clampNum(Number(e.target.value), 0, 120, 8);
      e.target.value = String(state.tackPenaltySeconds);
      onEnvChanged();
    });

    // 坐标输入
    document.querySelectorAll('[data-coord]').forEach((inp) => {
      inp.addEventListener('change', () => {
        const path = inp.dataset.coord.split('.');
        const v = clampNum(Number(inp.value), -2000, 3000, 0);
        let obj = state;
        for (let i = 0; i < path.length - 1; i++) obj = obj[path[i]];
        obj[path[path.length - 1]] = C.round(v, 1);
        inp.value = String(C.round(v, 1));
        recompute();
        renderAll();
        saveDraftSoon();
      });
    });

    // 极坐标表（事件委托到 tbody）
    $('tableBody').addEventListener('input', (e) => {
      const inp = e.target.closest('input[data-field]');
      if (!inp) return;
      const i = Number(inp.dataset.row);
      const field = inp.dataset.field;
      const val = Number(inp.value);
      state.table[i][field] = Number.isFinite(val) ? val : 0;
      recompute();
      renderBoard();
      renderCompare();
      renderCandidates();
      updateTableHint();
      saveDraftSoon();
    });
    $('tableBody').addEventListener('click', (e) => {
      const del = e.target.closest('[data-del-row]');
      if (!del) return;
      const i = Number(del.dataset.delRow);
      if (state.table.length <= 2) { toast('至少保留两行表数据', true); return; }
      state.table.splice(i, 1);
      renderTableEditor();
      recompute();
      renderAll();
      saveDraftSoon();
    });
    $('btnAddRow').addEventListener('click', () => {
      const t = C.normalizeTable(state.table);
      const maxA = t.length ? t[t.length - 1].angleDeg : 180;
      const angle = Math.min(180, maxA + 10);
      state.table.push({ angleDeg: angle, speedMs: 3.2 });
      renderTableEditor();
      recompute();
      renderAll();
      saveDraftSoon();
    });
    document.querySelectorAll('[data-table-preset]').forEach((b) => {
      b.addEventListener('click', () => {
        if (b.dataset.tablePreset === 'default') {
          state.table = C.clone(C.DEFAULT_TABLE);
        } else {
          state.table = [
            { angleDeg: 0, speedMs: 0 },
            { angleDeg: 40, speedMs: 2.2 },
            { angleDeg: 55, speedMs: 3.0 },
            { angleDeg: 90, speedMs: 3.6 },
            { angleDeg: 130, speedMs: 3.2 },
            { angleDeg: 180, speedMs: 2.6 }
          ];
        }
        renderTableEditor();
        recompute();
        renderAll();
        saveDraftSoon();
        toast('已载入' + (b.dataset.tablePreset === 'default' ? '默认教学极坐标表' : '稀疏测试表'));
      });
    });

    // 场景预设
    document.querySelectorAll('[data-scenario]').forEach((b) => {
      b.addEventListener('click', () => loadScenario(b.dataset.scenario));
    });

    // 方案切换 / 编辑工具
    document.querySelectorAll('[data-active-plan]').forEach((b) => {
      b.addEventListener('click', () => setActivePlan(b.dataset.activePlan));
    });
    $('btnAddTack').addEventListener('click', addTackAtMidpoint);
    $('btnDeleteTack').addEventListener('click', deleteSelectedTack);
    $('btnDraw').addEventListener('click', () => {
      state.drawMode = !state.drawMode;
      drawPoints = [];
      syncDrawButton();
      if (state.drawMode) toast('手绘模式：在图上按住左键拖出路线，松开完成');
    });

    // SVG 指针
    svg.addEventListener('pointerdown', onPointerDown);
    window.addEventListener('pointermove', onPointerMove);
    window.addEventListener('pointerup', onPointerUp);
    window.addEventListener('pointercancel', onPointerUp);
    svg.addEventListener('dblclick', (e) => {
      if (state.drawMode) return;
      const tackHandle = e.target.closest && e.target.closest('[data-drag="tack"]');
      if (tackHandle) {
        state.selected = { plan: tackHandle.dataset.plan, index: Number(tackHandle.dataset.index) };
        deleteSelectedTack();
        toast('已删除该换舷点（双击删除）');
        return;
      }
      const leg = e.target.closest && e.target.closest('[data-leg-slot]');
      const slot = leg ? leg.dataset.legSlot : state.activePlan;
      const w = clientToWorld(e);
      const tacks = state.plans[slot].tacks;
      // 插入到最近的航段位置：直接追加后由评估顺序处理？为保持顺序，按到各顶点弦的位置插入
      insertTackByLocation(slot, w);
      state.activePlan = slot;
      syncPlanTabs();
      recompute();
      renderAll();
      saveDraftSoon();
      toast('已在双击位置添加换舷点');
    });

    // 播放控制
    $('btnPbPlay').addEventListener('click', () => setPlaying(!pb.playing));
    $('btnPbReset').addEventListener('click', () => { setPlaying(false); pb.tau = 0; pb.pose = poseAt(pb.plan, 0); refreshPlaybackView(); renderBoard(); renderCompare(); });
    $('btnPbStep').addEventListener('click', () => stepToLeg(1));
    $('btnPbPrev').addEventListener('click', () => stepToLeg(-1));
    $('pbRate').addEventListener('change', (e) => { pb.rate = Number(e.target.value) || 30; });
    $('pbScrub').addEventListener('input', (e) => {
      setPlaying(false);
      pb.tau = Number(e.target.value);
      pb.pose = poseAt(pb.plan, pb.tau);
      refreshPlaybackView();
      renderBoard();
      renderCompare();
    });

    // 顶栏动作
    $('btnSaveBoth').addEventListener('click', saveBoth);
    $('btnExportReport').addEventListener('click', exportReport);
    $('btnReset').addEventListener('click', () => loadScenario('default'));
    $('btnSelfTest').addEventListener('click', runSelfTest);
    $('btnRecompute').addEventListener('click', () => {
      recompute();
      renderAll();
      saveDraftSoon();
      toast('已按当前风向、船速表与岸界重新计算合法候选；学员手绘 A/B 路线保持不变');
    });
    $('btnCloseTest').addEventListener('click', () => { $('testModal').hidden = true; });
    $('testModal').addEventListener('click', (e) => { if (e.target === $('testModal')) $('testModal').hidden = true; });

    // 文档级事件委托：动态面板按钮 / 方案名
    document.addEventListener('click', (e) => {
      const apply = e.target.closest('[data-apply-cand]');
      if (apply) {
        const cand = candResult.candidates.find((c) => c.id === apply.dataset.applyCand);
        const slot = apply.dataset.slot;
        if (cand) {
          state.plans[slot] = { name: cand.name.replace(/ · /g, ' · ') + '（已装入 ' + slot + '）', tacks: C.clone(cand.tacks) };
          setActivePlan(slot, true);
          pb.plan = slot; pb.tau = 0; setPlaying(false);
          recompute();
          renderAll();
          saveDraftSoon();
          toast('候选已装入方案 ' + slot + '，可拖动换舷点微调');
        }
        return;
      }
      const savePlanBtn = e.target.closest('[data-save-plan]');
      if (savePlanBtn) { savePlan(savePlanBtn.dataset.savePlan); return; }
      const exportPlanBtn = e.target.closest('[data-export-plan]');
      if (exportPlanBtn) { exportPlan(exportPlanBtn.dataset.exportPlan); return; }
      const loadRec = e.target.closest('[data-load-record]');
      if (loadRec) { loadRecord(loadRec.dataset.loadRecord); return; }
      const expRec = e.target.closest('[data-export-record]');
      if (expRec) { exportRecord(expRec.dataset.exportRecord); return; }
      const expMd = e.target.closest('[data-export-md-record]');
      if (expMd) { exportRecordMd(expMd.dataset.exportMdRecord); return; }
      const delRec = e.target.closest('[data-delete-record]');
      if (delRec) { deleteRecord(delRec.dataset.deleteRecord); return; }
      const jump = e.target.closest('[data-jump-leg]');
      if (jump) { jumpToLeg(jump.dataset.plan, Number(jump.dataset.jumpLeg)); return; }
      const card = e.target.closest('.plan-card');
      if (card && !e.target.closest('button,input,a')) {
        setActivePlan(card.dataset.slot);
      }
    });
    document.addEventListener('input', (e) => {
      const nameInput = e.target.closest('[data-bind-plan-name]');
      if (nameInput) {
        state.plans[nameInput.dataset.bindPlanName].name = nameInput.value;
        saveDraftSoon();
      }
    });

    // 键盘
    window.addEventListener('keydown', (e) => {
      const tag = (document.activeElement && document.activeElement.tagName) || '';
      const typing = tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT';
      if (e.key === 'Escape') {
        if (!$('testModal').hidden) { $('testModal').hidden = true; return; }
        if (state.drawMode) { state.drawMode = false; drawPoints = []; syncDrawButton(); clearLayer('drawLayer'); return; }
        if (state.selected) { state.selected = null; $('btnDeleteTack').disabled = true; renderBoard(); }
      }
      if (!typing && (e.key === 'Delete' || e.key === 'Backspace') && state.selected) {
        e.preventDefault();
        deleteSelectedTack();
      }
    });
  }

  function clampNum(v, lo, hi, fallback) {
    if (!Number.isFinite(v)) return fallback;
    return C.clamp(v, lo, hi);
  }

  /** 双击加点：按世界坐标投影到折线，插入到对应换舷序列位置。 */
  function insertTackByLocation(slot, w) {
    const ev = evals[slot];
    let best = { i: 0, d: Infinity };
    ev.legs.forEach((l, i) => {
      const a = l.from, b = l.to;
      const dx = b.x - a.x, dy = b.y - a.y;
      const l2 = dx * dx + dy * dy || 1;
      let t = ((w.x - a.x) * dx + (w.y - a.y) * dy) / l2;
      t = C.clamp(t, 0, 1);
      const q = { x: a.x + t * dx, y: a.y + t * dy };
      const d = C.dist(w, q);
      if (d < best.d) best = { i, d };
    });
    state.plans[slot].tacks.splice(best.i, 0, { x: C.round(w.x, 1), y: C.round(w.y, 1) });
    state.selected = { plan: slot, index: best.i };
    $('btnDeleteTack').disabled = false;
  }

  function onEnvChanged() {
    recompute();
    pb.pose = poseAt(pb.plan, pb.tau);
    renderAll();
    saveDraftSoon();
  }

  /* ============================ 启动 ============================ */
  function init() {
    state = loadDraft() || makeDefaultState();
    pb.plan = state.activePlan || 'A';
    bindEvents();
    renderTableEditor();
    syncAllControls();
    recompute();
    pb.pose = poseAt(pb.plan, 0);
    renderAll();
    refreshPlaybackView();
    // 便于无头冒烟 / 自动化检查
    window.TackBoard = {
      state: () => state,
      evals: () => evals,
      candidates: () => candResult,
      runSelfTest,
      loadScenario,
      saveBoth
    };
    // ?selftest=1 时自动打开自检（供无头浏览器验证）
    try {
      if (new URLSearchParams(window.location.search).has('selftest')) {
        setTimeout(runSelfTest, 120);
      }
    } catch (e) { /* ignore */ }
  }

  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', init);
  else init();
})();
