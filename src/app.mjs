// 页面交互与 Canvas 渲染。所有几何均来自 src/ 下的纯数学模块，
// 本文件只负责：参数控制、Möbius 视点累积、点选/冻结、画正交圆弧与状态展示。

import { cabs } from './complex.mjs';
import {
  identity, translation, rotation, apply, compose, inverse,
} from './mobius.mjs';
import { geodesicCircle, arcPoints, interiorAngle } from './geometry.mjs';
import {
  classify, generateTiling, formatWord, faceCenter, faceVertices, pointInFace,
} from './tiling.mjs';
import { buildFrame, screenToDisk } from './render.mjs';

const canvas = document.getElementById('view');
const ctx = canvas.getContext('2d');

const els = {
  p: document.getElementById('pInput'),
  q: document.getElementById('qInput'),
  apply: document.getElementById('applyBtn'),
  badge: document.getElementById('pqBadge'),
  classify: document.getElementById('classify'),
  depth: document.getElementById('depthInput'),
  maxFaces: document.getElementById('maxFacesInput'),
  minPx: document.getElementById('minPxInput'),
  minPxLabel: document.getElementById('minPxLabel'),
  reset: document.getElementById('resetViewBtn'),
  frontier: document.getElementById('frontierToggle'),
  stats: document.getElementById('stats'),
  freezePanel: document.getElementById('freezePanel'),
  freezeBody: document.getElementById('freezeBody'),
  unfreeze: document.getElementById('unfreezeBtn'),
  selftestBtn: document.getElementById('selftestBtn'),
  selftest: document.getElementById('selftest'),
};

// ---------- 画布尺寸（DPR 适配） ----------
const CSS_SIZE = 760;
const dpr = Math.min(2, window.devicePixelRatio || 1);
canvas.width = CSS_SIZE * dpr;
canvas.height = CSS_SIZE * dpr;
canvas.style.width = `${CSS_SIZE}px`;
canvas.style.height = `${CSS_SIZE}px`;
ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
const CX = CSS_SIZE / 2;
const CY = CSS_SIZE / 2;
const RADIUS = CSS_SIZE / 2 - 14;

const toScreen = ([x, y]) => [CX + x * RADIUS, CY - y * RADIUS];

// ---------- 应用状态 ----------
let p = 5;
let q = 4;
let tiling = null;
let cls = null;
let viewG = identity(); // SU(1,1)：模型坐标 -> 当前圆盘坐标
let frame = null;
let selectedKey = null;
let frozen = false;
let hoverKey = null;
let rafPending = false;

// ---------- 镶嵌构建 ----------
function rebuild() {
  p = Number(els.p.value);
  q = Number(els.q.value);
  cls = classify(p, q);
  els.badge.textContent = `{${p},${q}}`;
  renderClassify();
  if (cls.kind !== 'hyperbolic') {
    tiling = null;
    frame = null;
    selectedKey = null;
    frozen = false;
    els.freezePanel.classList.remove('on');
    drawMessage(cls.title);
    els.stats.innerHTML = '<div class="muted">非双曲参数，不生成圆盘镶嵌。</div>';
    return;
  }
  tiling = generateTiling(p, q, {
    maxDepth: Number(els.depth.value),
    maxFaces: Number(els.maxFaces.value),
  });
  if (selectedKey && !tiling.faces.has(selectedKey)) {
    selectedKey = null;
    frozen = false;
    els.freezePanel.classList.remove('on');
  }
  scheduleFrame();
}

function renderClassify() {
  els.classify.className = cls.kind;
  els.classify.innerHTML =
    `<div class="title">${cls.title}</div><div class="detail">${cls.detail}</div>`;
}

function scheduleFrame() {
  if (rafPending) return;
  rafPending = true;
  requestAnimationFrame(() => {
    rafPending = false;
    renderAll();
  });
}

function renderAll() {
  if (!tiling) return;
  frame = buildFrame(tiling, { g: viewG }, {
    radiusPx: RADIUS,
    minScreenPx: Number(els.minPx.value),
    maxFaces: Number(els.maxFaces.value),
  });
  drawFrame();
  renderStats();
  if (frozen) renderFreezeBody();
}

// ---------- 绘制 ----------
function drawMessage(text) {
  ctx.clearRect(0, 0, CSS_SIZE, CSS_SIZE);
  ctx.beginPath();
  ctx.arc(CX, CY, RADIUS, 0, Math.PI * 2);
  ctx.fillStyle = '#101a30';
  ctx.fill();
  ctx.strokeStyle = '#2c3a58';
  ctx.lineWidth = 1.5;
  ctx.stroke();
  ctx.fillStyle = '#9fb0cc';
  ctx.font = '16px system-ui';
  ctx.textAlign = 'center';
  wrapText(text, CX, CY - 30, RADIUS * 1.6, 24);
}

function wrapText(text, x, y, maxWidth, lineHeight) {
  const words = text.split('');
  let line = '';
  let yy = y;
  for (const ch of words) {
    const test = line + ch;
    if (ctx.measureText(test).width > maxWidth && line) {
      ctx.fillText(line, x, yy);
      line = ch;
      yy += lineHeight;
    } else {
      line = test;
    }
  }
  ctx.fillText(line, x, yy);
}

function traceArc(u, v) {
  const [su0, sv0] = [toScreen(u), toScreen(v)];
  const chord = Math.hypot(su0[0] - sv0[0], su0[1] - sv0[1]);
  const segments = Math.max(3, Math.min(28, Math.round(chord / 14)));
  const pts = arcPoints(u, v, segments);
  ctx.moveTo(...toScreen(pts[0]));
  for (let k = 1; k < pts.length; k++) ctx.lineTo(...toScreen(pts[k]));
}

function drawFrame() {
  ctx.clearRect(0, 0, CSS_SIZE, CSS_SIZE);

  // 圆盘背景
  ctx.beginPath();
  ctx.arc(CX, CY, RADIUS, 0, Math.PI * 2);
  ctx.fillStyle = '#101a30';
  ctx.fill();

  // 面填充
  for (const f of frame.faces) {
    const isSel = f.key === selectedKey;
    const hue = (f.depth * 47) % 360;
    ctx.beginPath();
    ctx.moveTo(...toScreen(f.verts[0]));
    for (let k = 1; k < f.verts.length; k++) ctx.lineTo(...toScreen(f.verts[k]));
    ctx.closePath();
    ctx.fillStyle = isSel
      ? 'rgba(255, 196, 84, 0.55)'
      : f.key === hoverKey
        ? 'rgba(90, 176, 255, 0.40)'
        : `hsla(${hue}, 45%, 58%, 0.20)`;
    ctx.fill();
  }

  // 裁剪到圆盘内部，保证所有圆弧不画到盘外
  ctx.save();
  ctx.beginPath();
  ctx.arc(CX, CY, RADIUS, 0, Math.PI * 2);
  ctx.clip();

  // 边：全部为测地圆弧（过圆心的弧在 arcPoints 内退化为直径直线段）
  ctx.lineWidth = 1;
  ctx.strokeStyle = 'rgba(190, 210, 245, 0.55)';
  for (const f of frame.faces) {
    if (f.key === selectedKey) continue;
    ctx.beginPath();
    for (let k = 0; k < f.verts.length; k++) {
      traceArc(f.verts[k], f.verts[(k + 1) % f.verts.length]);
    }
    ctx.stroke();
  }

  // 细化前沿：橙色描边 + 中心标记
  if (els.frontier.checked) {
    ctx.strokeStyle = 'rgba(255, 150, 60, 0.9)';
    ctx.lineWidth = 1.6;
    for (const f of frame.faces) {
      if (!f.frontier) continue;
      ctx.beginPath();
      for (let k = 0; k < f.verts.length; k++) {
        traceArc(f.verts[k], f.verts[(k + 1) % f.verts.length]);
      }
      ctx.stroke();
      const [sx, sy] = toScreen(f.center);
      ctx.beginPath();
      ctx.arc(sx, sy, 2.2, 0, Math.PI * 2);
      ctx.fillStyle = 'rgba(255, 150, 60, 0.95)';
      ctx.fill();
    }
  }

  // 选中面高亮（若因尺寸裁剪不在帧内，单独用视图等距算出其顶点——身份不变）
  if (selectedKey) {
    const selFace = tiling.faces.get(selectedKey);
    const verts = frame.included.has(selectedKey)
      ? frame.faces.find((f) => f.key === selectedKey).verts
      : faceVertices(selFace, tiling.base).map((z) => apply(viewG, z));
    ctx.beginPath();
    for (let k = 0; k < verts.length; k++) traceArc(verts[k], verts[(k + 1) % verts.length]);
    ctx.strokeStyle = '#ffd166';
    ctx.lineWidth = 2.6;
    ctx.stroke();
    const c = apply(viewG, faceCenter(selFace));
    const [sx, sy] = toScreen(c);
    ctx.beginPath();
    ctx.arc(sx, sy, 4, 0, Math.PI * 2);
    ctx.strokeStyle = '#ffd166';
    ctx.lineWidth = 2;
    ctx.stroke();
  }
  ctx.restore();

  // 边界圆
  ctx.beginPath();
  ctx.arc(CX, CY, RADIUS, 0, Math.PI * 2);
  ctx.strokeStyle = '#7fa0d8';
  ctx.lineWidth = 2;
  ctx.stroke();

  // 视点标记：v = g^{-1}(0)
  const vp = apply(inverse(viewG), [0, 0]);
  const [vx, vy] = toScreen(vp);
  ctx.strokeStyle = '#4ade80';
  ctx.lineWidth = 1.8;
  ctx.beginPath();
  ctx.moveTo(vx - 7, vy); ctx.lineTo(vx + 7, vy);
  ctx.moveTo(vx, vy - 7); ctx.lineTo(vx, vy + 7);
  ctx.stroke();

  // 细化范围文字
  const [d0, d1] = frame.stats.depthRange;
  ctx.fillStyle = 'rgba(232, 237, 247, 0.85)';
  ctx.font = '12px ui-monospace, Menlo, monospace';
  ctx.textAlign = 'left';
  ctx.fillText(`细化深度范围 ${d0}–${d1} · 前沿 ${frame.stats.prunedFrontier} 块`, 16, 24);
}

// ---------- 统计面板 ----------
function renderStats() {
  const s = frame.stats;
  const vp = apply(inverse(viewG), [0, 0]);
  els.stats.innerHTML = `
    <div class="stat"><span class="muted">已生成面（去重后）</span><b>${s.generated}</b></div>
    <div class="stat"><span class="muted">本帧绘制（投影尺寸筛选）</span><b>${s.visible}</b></div>
    <div class="stat"><span class="muted">尺寸过小未展开</span><b>${s.sizeCulled}</b></div>
    <div class="stat"><span class="muted">重复反射路径消除</span><b>${s.dedupCount} / ${s.dedupTotal}</b></div>
    <div class="stat"><span class="muted">群词深度范围</span><b>${s.depthRange[0]}–${s.depthRange[1]}</b></div>
    <div class="stat"><span class="muted">视点 |v|</span><b>${cabs(vp).toFixed(4)}</b></div>
    <div class="hint">所有顶点严格位于开圆盘内：Möbius 等距保证，不做坐标夹取。</div>
  `;
}

// ---------- 点选 ----------
function pickAt(diskPt) {
  if (!frame || !diskPt) return null;
  for (const f of frame.faces) {
    if (pointInFace(diskPt, f.verts, f.center)) return f.key;
  }
  return null;
}

// ---------- 冻结面板 ----------
function renderFreezeBody() {
  const face = tiling.faces.get(selectedKey);
  if (!face) return;
  const paths = tiling.dedupLog.filter((e) => e.key === selectedKey);
  const firstWord = face.word;
  const rows = paths
    .map((e) => {
      const isDup = e.duplicateOf !== null;
      return `<div class="${isDup ? 'dup' : ''}">${isDup ? '↳ 重复消除：' : '路径：'}${formatWord(e.word)}</div>`;
    })
    .join('');
  const center = faceCenter(face);
  els.freezeBody.innerHTML = `
    <div class="stat"><span class="muted">面序号 / 深度</span><b>#${face.seq} / ${face.depth}</b></div>
    <div class="stat"><span class="muted">规范身份键（轨道点）</span><b>${selectedKey}</b></div>
    <div class="stat"><span class="muted">模型空间中心</span><b>(${center[0].toFixed(5)}, ${center[1].toFixed(5)})</b></div>
    <div class="stat"><span class="muted">首次到达词</span><b>${formatWord(firstWord)}</b></div>
    <div class="hint" style="margin:6px 0">到达该面的全部反射路径（橙色为被消除的重复词）：</div>
    <div class="wordlist">${rows}</div>
  `;
}

// ---------- 指针交互 ----------
let dragging = false;
let downDisk = null;
let downG = null;
let downXY = null;
let moved = false;

function eventDisk(ev) {
  const rect = canvas.getBoundingClientRect();
  return screenToDisk(
    (ev.clientX - rect.left) * (CSS_SIZE / rect.width),
    (ev.clientY - rect.top) * (CSS_SIZE / rect.height),
    CX, CY, RADIUS,
  );
}

canvas.addEventListener('pointerdown', (ev) => {
  if (!tiling) return;
  canvas.setPointerCapture(ev.pointerId);
  canvas.classList.add('dragging');
  dragging = true;
  moved = false;
  downDisk = eventDisk(ev);
  downXY = [ev.clientX, ev.clientY];
  downG = viewG;
});

canvas.addEventListener('pointermove', (ev) => {
  if (!tiling) return;
  if (!dragging) {
    hoverKey = pickAt(eventDisk(ev));
    canvas.style.cursor = hoverKey ? 'pointer' : 'grab';
    scheduleFrame();
    return;
  }
  const b = eventDisk(ev);
  if (Math.hypot(ev.clientX - downXY[0], ev.clientY - downXY[1]) > 4) moved = true;
  if (!downDisk || !b) return;
  // 纯 Möbius 拖拽：g' = T_b ∘ T_a^{-1} ∘ g，把抓取点 a 精确搬到 b。
  // 全程是保持圆盘的 SU(1,1) 等距，绝不做屏幕像素平移。
  const move = compose(translation(b), inverse(translation(downDisk)));
  viewG = compose(move, downG);
  scheduleFrame();
});

canvas.addEventListener('pointerup', (ev) => {
  canvas.classList.remove('dragging');
  if (!tiling) return;
  const wasDragging = dragging;
  dragging = false;
  if (wasDragging && !moved) {
    // 单击：点选并冻结
    const hit = pickAt(eventDisk(ev));
    if (hit) {
      selectedKey = hit;
      frozen = true;
      els.freezePanel.classList.add('on');
      renderFreezeBody();
      scheduleFrame();
    }
  }
});

canvas.addEventListener('pointerleave', () => {
  hoverKey = null;
  if (!dragging) scheduleFrame();
});

// 滚轮：绕屏幕中心旋转视角（仍是 SU(1,1) 等距）
canvas.addEventListener('wheel', (ev) => {
  if (!tiling) return;
  ev.preventDefault();
  const ang = -Math.sign(ev.deltaY) * 0.12;
  viewG = compose(rotation(ang), viewG);
  scheduleFrame();
}, { passive: false });

// ---------- 控件 ----------
els.apply.addEventListener('click', rebuild);
els.p.addEventListener('change', rebuild);
els.q.addEventListener('change', rebuild);
[els.p, els.q].forEach((el) => el.addEventListener('keydown', (ev) => {
  if (ev.key === 'Enter') rebuild();
}));
document.querySelectorAll('.preset').forEach((btn) => {
  btn.addEventListener('click', () => {
    els.p.value = btn.dataset.p;
    els.q.value = btn.dataset.q;
    rebuild();
  });
});
els.reset.addEventListener('click', () => {
  viewG = identity();
  scheduleFrame();
});
els.minPx.addEventListener('input', () => {
  els.minPxLabel.textContent = `${els.minPx.value} px`;
  scheduleFrame();
});
els.frontier.addEventListener('change', scheduleFrame);
els.depth.addEventListener('change', rebuild);
els.maxFaces.addEventListener('change', rebuild);
els.unfreeze.addEventListener('click', () => {
  frozen = false;
  selectedKey = null;
  els.freezePanel.classList.remove('on');
  scheduleFrame();
});

// ---------- 页面内几何自检 ----------
els.selftestBtn.addEventListener('click', () => {
  const errs = [];
  const check = (cond, msg) => { if (!cond) errs.push(msg); };
  try {
    for (const [pp, qq] of [[5, 4], [7, 3]]) {
      const c = classify(pp, qq);
      check(c.kind === 'hyperbolic', `{${pp},${qq}} 应判为双曲`);
      const t = generateTiling(pp, qq, { maxDepth: 6, maxFaces: 2000 });
      // 1) 边界正交
      for (const e of t.edges) {
        if (e.geo.center !== null) {
          const residual = Math.abs(e.geo.center[0] ** 2 + e.geo.center[1] ** 2 - e.geo.radius ** 2 - 1);
          check(residual < 1e-10, `{${pp},${qq}} 存在与边界不正交的边 (残差 ${residual})`);
        }
      }
      // 2) Möbius 保角：随机等距后内角仍为 2π/q
      const g = compose(translation([0.55, -0.3]), rotation(0.8));
      for (let k = 0; k < pp; k++) {
        const w = apply(g, t.base[k]);
        const mk = (e) => {
          const u = apply(g, e.u);
          const v = apply(g, e.v);
          return { u, v, geo: geodesicCircle(u, v) };
        };
        const ang = interiorAngle(w, mk(t.edges[(k - 1 + pp) % pp]), mk(t.edges[k]));
        check(Math.abs(ang - 2 * Math.PI / qq) < 1e-8,
          `{${pp},${qq}} 顶点 ${k} Möbius 后角度漂移 ${Math.abs(ang - 2 * Math.PI / qq)}`);
      }
      // 3) 面身份稳定：换视点后点选中心仍是同一键
      const g2 = compose(translation([-0.6, 0.5]), rotation(0.4));
      for (const key of t.order.slice(0, 30)) {
        const face = t.faces.get(key);
        const verts = faceVertices(face, t.base).map((z) => apply(g2, z));
        const center = apply(g2, faceCenter(face));
        let hit = null;
        for (const k2 of t.order.slice(0, 200)) {
          const f2 = t.faces.get(k2);
          const v2 = faceVertices(f2, t.base).map((z) => apply(g2, z));
          const c2 = apply(g2, faceCenter(f2));
          if (pointInFace(center, v2, c2)) { hit = k2; break; }
        }
        check(hit === key, `{${pp},${qq}} 面身份在视点移动后跳变`);
      }
      check(t.dedupLog.some((e) => e.duplicateOf !== null), `{${pp},${qq}} 未检测到重复消除`);
    }
    if (errs.length === 0) {
      els.selftest.className = 'ok';
      els.selftest.textContent = '✔ 全部通过：边界正交、Möbius 保角、面身份稳定、去重生效。';
    } else {
      els.selftest.className = 'fail';
      els.selftest.innerHTML = errs.map((e) => `✖ ${e}`).join('<br>');
    }
  } catch (err) {
    els.selftest.className = 'fail';
    els.selftest.textContent = `✖ 自检异常：${err.message}`;
  }
});

// 初始化
rebuild();
