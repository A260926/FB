/*!
 * 德式赤道仪过中天翻转演示 —— 页面交互与 SVG 渲染
 * 依赖：js/astro.js（window.Astro）、js/checks.js（window.AstroChecks）
 * 纯原生 JS，无构建步骤、无网络请求；可直接 file:// 打开 index.html。
 */
(function () {
  'use strict';

  const A = window.Astro;
  const Checks = window.AstroChecks;
  const $ = (id) => document.getElementById(id);
  const esc = (s) => String(s == null ? '' : s).replace(/[&<>"']/g, (c) =>
    ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
  const clamp = A.clamp;

  // ---------------- 全局状态 ----------------
  const eq = A.TEACHING_PRESETS.equator;
  const state = {
    phi: eq.latitudeDeg,
    lst: eq.lstDeg,     // 未取模恒星时（度），播放/步进可连续增长
    ra: eq.raDeg,       // 赤经（度）
    dec: eq.decDeg,     // 赤纬（度）
    gamma: eq.gammaDeg,
    fovW: eq.fovWidthDeg,
    fovH: eq.fovHeightDeg,
    branch: 'A',        // 'A' | 'B'
    playing: false,
    flip: null,         // 翻转动画上下文
    animPose: null,     // 翻转插值中的姿态（仅渲染用）
    show: false,        // 一键演出进行中
    trail: [eq.lstDeg - eq.raDeg], // 已推进的 H 采样（未取模）
    tour: -1,
  };
  const rollTrack = { prevRaw: null, unw: 0 };
  let playRaf = 0, playLast = 0, flipRaf = 0;

  function resetRoll() { rollTrack.prevRaw = null; rollTrack.unw = 0; }
  function seedTrail() { state.trail = [state.lst - state.ra]; }
  function recordTrail() {
    const h = state.lst - state.ra;
    const last = state.trail[state.trail.length - 1];
    if (last === undefined || Math.abs(h - last) > 1e-7) {
      state.trail.push(h);
      if (state.trail.length > 900) state.trail.shift();
    }
  }

  // ---------------- 投影常量（3D 斜投影） ----------------
  const M3 = { W: 640, H: 600, CX: 320, CY: 477, S: 56 };
  function proj3(p) {
    return [
      M3.CX + M3.S * (0.95 * p.E - 0.55 * p.N),
      M3.CY + M3.S * (0.18 * p.E - 0.42 * p.N - p.U),
    ];
  }
  const f1 = (n) => (Math.round(n * 10) / 10).toString();

  function sideName(xt) {
    if (Math.abs(xt.E) < 0.06) return '鞍座近子午面';
    return xt.E > 0 ? '鞍座在东侧 E' : '鞍座在西侧 W';
  }

  // ---------------- 当前视图求解 ----------------
  function currentView() {
    const res = A.evaluateState({
      latitudeDeg: state.phi, lstDeg: state.lst, raDeg: state.ra,
      decDeg: state.dec, branch: state.branch,
    });
    const pose = state.animPose || res.pose;
    const cam = A.cameraFrame(pose, state.gamma);
    return { res, pose, cam, animating: !!state.animPose };
  }

  function updateRollTrack(v) {
    const { pose, cam } = v;
    const kp = A.v3.unit(A.v3.sub(pose.K, A.v3.scale(cam.f, A.v3.dot(pose.K, cam.f))));
    const raw = Math.atan2(A.v3.dot(kp, cam.right), A.v3.dot(kp, cam.up)) * A.R2D;
    if (rollTrack.prevRaw === null) {
      rollTrack.unw = raw;
    } else {
      rollTrack.unw = A.unwrapNext(rollTrack.unw, raw);
    }
    rollTrack.prevRaw = raw;
  }

  // ============================================================
  //  SVG ① ：3D 支架模型
  // ============================================================
  function buildMountSVG(v) {
    const { res, pose, cam, animating } = v;
    const d = A.MODEL_DIMS;
    const pts = A.modelPoints(pose, d);
    const P = (p) => proj3(p);
    const ptStr = (p) => P(p).map(f1).join(',');
    const line3 = (a, b, attrs) => {
      const [x1, y1] = P(a), [x2, y2] = P(b);
      return `<line x1="${f1(x1)}" y1="${f1(y1)}" x2="${f1(x2)}" y2="${f1(y2)}" ${attrs}/>`;
    };
    const poly3 = (arr, attrs) =>
      `<polygon points="${arr.map(ptStr).join(' ')}" ${attrs}/>`;
    const circ3 = (p, rPx, attrs) => {
      const [x, y] = P(p);
      return `<circle cx="${f1(x)}" cy="${f1(y)}" r="${rPx}" ${attrs}/>`;
    };
    const txt3 = (p, txt, attrs = '', dx = 0, dy = 0) => {
      const [x, y] = P(p);
      const fsAttr = /font-size=/.test(attrs) ? '' : ' font-size="13"';
      return `<text x="${f1(x + dx)}" y="${f1(y + dy)}" class="svg-label tlabel"${fsAttr} style="paint-order:stroke;stroke:rgba(255,255,255,0.92);stroke-width:3px;stroke-linejoin:round" ${attrs}>${esc(txt)}</text>`;
    };
    const arcPath3 = (center, radius, t0, t1, axisA, axisB, attrs = 'fill="none" stroke-width="2" stroke-linecap="round"') => {
      // 圆心 center；弧上点 = center + radius*(cos t·axisA + sin t·axisB)
      const steps = 28; let path = '';
      for (let i = 0; i <= steps; i++) {
        const t = t0 + (t1 - t0) * (i / steps);
        const p = A.v3.add(center, A.v3.scale(A.v3.add(A.v3.scale(axisA, Math.cos(t)), A.v3.scale(axisB, Math.sin(t))), radius));
        const [x, y] = P(p);
        path += (i === 0 ? 'M' : 'L') + f1(x) + ' ' + f1(y) + ' ';
      }
      return `<path d="${path}" ${attrs}/>`;
    };
    // 世界向量在屏幕上的位移（投影为仿射，可直接线性换算）
    const screenVec = (v) => [
      M3.S * (0.95 * v.E - 0.55 * v.N),
      M3.S * (0.18 * v.E - 0.42 * v.N - v.U),
    ];
    // 沿某轴方向把标签放在箭头/端点外侧，锚点随方向自动选择
    const axisLabel = (p, vec, text, color, dist = 15, size = 12.5) => {
      const [px, py] = P(p);
      const [vx, vy] = screenVec(vec);
      const ln = Math.hypot(vx, vy) || 1;
      const ux = vx / ln, uy = vy / ln;
      const lx = px + ux * dist, ly = py + uy * dist;
      const anchor = ux > 0.25 ? 'start' : ux < -0.25 ? 'end' : 'middle';
      return `<text x="${f1(lx)}" y="${f1(ly + 4)}" text-anchor="${anchor}" class="svg-label tlabel" font-size="${size}" font-weight="700" fill="${color}" style="paint-order:stroke;stroke:rgba(255,255,255,0.92);stroke-width:3px;stroke-linejoin:round">${esc(text)}</text>`;
    };
    // 在 p 处沿 vec 的屏幕垂直方向放标签，并选择远离 awayFrom 点的一侧
    const sideLabel = (p, vec, text, color, awayFrom, dist = 19, size = 13) => {
      const [px, py] = P(p);
      const [vx, vy] = screenVec(vec);
      const ln = Math.hypot(vx, vy) || 1;
      let qx = -vy / ln, qy = vx / ln;
      const [ax, ay] = P(awayFrom);
      if (qx * (px - ax) + qy * (py - ay) < 0) { qx = -qx; qy = -qy; }
      const lx = px + qx * dist, ly = py + qy * dist;
      const anchor = qx > 0.25 ? 'start' : qx < -0.25 ? 'end' : 'middle';
      return `<text x="${f1(lx)}" y="${f1(ly + 4)}" text-anchor="${anchor}" class="svg-label tlabel" font-size="${size}" font-weight="700" fill="${color}" style="paint-order:stroke;stroke:rgba(255,255,255,0.92);stroke-width:3px;stroke-linejoin:round">${esc(text)}</text>`;
    };

    let s = '';
    s += `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${M3.W} ${M3.H}" role="img" aria-label="德式赤道仪简化三维模型">`;
    s += `<defs>
      <marker id="mkAmber" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto"><path d="M0,0 L10,5 L0,10 Z" fill="#f59e0b"/></marker>
      <marker id="mkRed" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto"><path d="M0,0 L10,5 L0,10 Z" fill="#ef4444"/></marker>
      <marker id="mkGreen" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto"><path d="M0,0 L10,5 L0,10 Z" fill="#059669"/></marker>
      <marker id="mkBlue" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto"><path d="M0,0 L10,5 L0,10 Z" fill="#2f6fed"/></marker>
      <marker id="mkPurple" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto"><path d="M0,0 L10,5 L0,10 Z" fill="#7c3aed"/></marker>
      <linearGradient id="mountBg" x1="0" y1="0" x2="0" y2="1">
        <stop offset="0" stop-color="#f8faff"/><stop offset="1" stop-color="#edf1f8"/>
      </linearGradient>
    </defs>`;
    s += `<rect x="0" y="0" width="${M3.W}" height="${M3.H}" fill="url(#mountBg)"/>`;

    // ---- 地面圆盘与网格 ----
    const disk = [];
    for (let i = 0; i < 72; i++) {
      const t = (i / 72) * Math.PI * 2;
      disk.push({ E: d.groundRadius * Math.cos(t), N: d.groundRadius * Math.sin(t), U: 0 });
    }
    s += poly3(disk, 'fill="#e7edf7" stroke="#c3cde0" stroke-width="1.5"');
    for (const r of [1, 2, 3]) {
      const ring = [];
      for (let i = 0; i < 48; i++) {
        const t = (i / 48) * Math.PI * 2;
        ring.push({ E: r * Math.cos(t), N: r * Math.sin(t), U: 0 });
      }
      s += poly3(ring, 'fill="none" stroke="#d3dcec" stroke-width="1"');
    }
    for (let k = 0; k < 12; k++) {
      const t = (k / 12) * Math.PI * 2;
      s += line3({ E: 0, N: 0, U: 0 }, { E: d.groundRadius * Math.cos(t), N: d.groundRadius * Math.sin(t), U: 0 },
        'stroke="#dbe2ef" stroke-width="1"');
    }
    // 方位标签
    s += txt3({ E: 4.25, N: 0, U: 0 }, '东 E', 'fill="#46536c" font-weight="700" text-anchor="start"', 8, 5);
    s += txt3({ E: -4.25, N: 0, U: 0 }, '西 W', 'fill="#46536c" font-weight="700" text-anchor="end"', -8, 5);
    s += txt3({ E: 0, N: 4.25, U: 0 }, '北 N', 'fill="#1d4fd7" font-weight="700" text-anchor="middle"', 0, 16);
    s += txt3({ E: 0, N: -4.25, U: 0 }, '南 S', 'fill="#46536c" font-weight="700" text-anchor="middle"', 0, -6);

    // ---- 三脚架与墩 ----
    const feet = [{ E: 0.85, N: 0.35, U: 0 }, { E: -0.75, N: 0.55, U: 0 }, { E: -0.1, N: -0.9, U: 0 }];
    for (const f of feet) {
      s += line3(pts.P, f, 'stroke="#6b768c" stroke-width="7" stroke-linecap="round"');
      s += circ3(f, 5, 'fill="#4b5563"');
    }
    s += line3({ E: 0, N: 0, U: 0 }, pts.P, 'stroke="#525d73" stroke-width="13" stroke-linecap="round"');
    s += circ3({ E: 0, N: 0, U: 0 }, 10, 'fill="#525d73" opacity="0.55"');

    // ---- 纬度 φ 弧线（画在地面原点：水平北方向 → 与极轴平行的 K 方向） ----
    const northHoriz = { E: 0, N: 1, U: 0 };
    const groundO = { E: 0, N: 0, U: 0 };
    s += arcPath3(groundO, 1.0, 0, A.rad(state.phi), northHoriz, { E: 0, N: 0, U: 1 },
      'fill="none" stroke="#f59e0b" stroke-width="2.6" stroke-linecap="round"');
    const phiMid = A.rad(state.phi / 2);
    const phiLabelPos = A.v3.add(groundO, A.v3.scale(A.v3.add(
      A.v3.scale(northHoriz, Math.cos(phiMid)), A.v3.scale({ E: 0, N: 0, U: 1 }, Math.sin(phiMid))), 1.32));
    s += txt3(phiLabelPos, `φ=${state.phi.toFixed(0)}°`, 'fill="#b45309" font-weight="700" text-anchor="middle"', 0, 4);

    // ---- 极轴（RA 轴）P→C，外加指向北天极的虚线延长 ----
    const poleTip = A.v3.add(pts.C, A.v3.scale(pose.K, 1.35));
    s += line3(pts.P, pts.C, 'stroke="#2f6fed" stroke-width="13" stroke-linecap="round"');
    s += line3(pts.C, poleTip, 'stroke="#2f6fed" stroke-width="3" stroke-dasharray="7 6" opacity="0.85"');
    s += circ3(poleTip, 6, 'fill="#34d399" stroke="#065f46" stroke-width="1.5"');
    const poleLabelPos = A.v3.add(poleTip, A.v3.scale(pose.K, 0.28));
    s += txt3(poleLabelPos, '北天极 K', 'fill="#047857" font-weight="700" text-anchor="middle"', 0, -10);
    const raMid = A.v3.add(pts.P, A.v3.scale(A.v3.sub(pts.C, pts.P), 0.55));
    s += txt3(raMid, 'RA 极轴', 'fill="#1d4fd7" font-weight="700" text-anchor="middle"', -56, 16);

    // ---- DEC 轴（穿过 C，沿 xt）；C 用 hub 内字母标注 ----
    const decA = A.v3.sub(pts.C, A.v3.scale(pose.xt, d.decHalf));
    const decB = A.v3.add(pts.C, A.v3.scale(pose.xt, d.decHalf));
    s += line3(decA, decB, 'stroke="#7c3aed" stroke-width="9" stroke-linecap="round"');
    s += circ3(pts.C, 11, 'fill="#1f2937" stroke="#ffffff" stroke-width="2.5"');
    {
      const [cx, cy] = P(pts.C);
      s += `<text x="${f1(cx)}" y="${f1(cy + 0.5)}" text-anchor="middle" dominant-baseline="central" font-size="12" font-weight="800" fill="#ffffff" class="svg-label">C</text>`;
    }
    const decTagPos = A.v3.sub(pts.C, A.v3.scale(pose.xt, 0.72));
    s += txt3(decTagPos, 'DEC 轴', 'fill="#6d28d9" font-weight="700" text-anchor="middle"', 0, 22);

    // ---- 重锤杆与重锤（−xt 侧） ----
    s += line3(pts.cwA, pts.cwB, 'stroke="#374151" stroke-width="6" stroke-linecap="round"');
    pts.weights.forEach((w) => {
      s += circ3(w, d.weightRadius * M3.S * 0.92, 'fill="#4b5563" stroke="#111827" stroke-width="2"');
      s += circ3(w, d.weightRadius * M3.S * 0.35, 'fill="#9ca3af"');
    });
    s += txt3(pts.weights[1], '重锤', 'fill="#374151" font-weight="700" text-anchor="end"', -12, 4);

    // ---- 镜筒（沿 f，以 S 为中心） ----
    s += line3(pts.tubeRear, pts.tubeFront, 'stroke="#94a3b8" stroke-width="19" stroke-linecap="round"');
    s += line3(pts.tubeRear, pts.tubeFront, 'stroke="#f8fafc" stroke-width="13" stroke-linecap="round"');
    s += line3(A.v3.add(pts.S, A.v3.scale(cam.f, d.tubeHalf * 0.55)), pts.tubeFront,
      'stroke="#cbd5e1" stroke-width="13" stroke-linecap="round" opacity="0.7"');
    const tubeLabelPos = A.v3.add(pts.S, A.v3.scale(cam.f, d.tubeHalf * 0.62));
    s += sideLabel(tubeLabelPos, cam.f, '镜筒', '#64748b', pts.C);

    // ---- 后端相机（黑色机身；名称见下方图例与角度表） ----
    const camC = A.v3.add(pts.camBack, A.v3.scale(cam.f, d.camLength * 0.5));
    s += line3(pts.tubeRear, pts.camBack, 'stroke="#111827" stroke-width="15" stroke-linecap="round"');
    s += circ3(camC, 5, 'fill="#111827" stroke="#6b7280" stroke-width="1.5"');

    // ---- 鞍座标记（最后画在镜筒/轴之上，标出 +xt 端即东西侧姿态；标签沿 DEC 轴外侧） ----
    s += circ3(pts.S, 9, 'fill="#f59e0b" stroke="#92400e" stroke-width="2.5"');
    s += axisLabel(pts.S, pose.xt, '鞍座（镜筒侧）', '#92400e', 17, 13);

    // ---- γ 安装角弧：支架参考 yt → 相机上轴 Ucam ----
    const gammaRad = A.rad(state.gamma);
    s += arcPath3(camC, 0.52, 0, -gammaRad, pose.yt, A.v3.scale(pose.xt, -1),
      'fill="none" stroke="#ef4444" stroke-width="2.4" stroke-linecap="round"');
    // 支架基准 yt 参考（蓝色虚线）
    const ytTip = A.v3.add(camC, A.v3.scale(pose.yt, 0.58));
    s += line3(camC, ytTip, 'stroke="#2f6fed" stroke-width="1.8" stroke-dasharray="4 4" marker-end="url(#mkBlue)"');
    // 相机 U / R 轴
    const uTip = A.v3.add(camC, A.v3.scale(cam.up, 0.56));
    const rTip = A.v3.add(camC, A.v3.scale(cam.right, 0.46));
    s += line3(camC, uTip, 'stroke="#ef4444" stroke-width="2.6" marker-end="url(#mkRed)"');
    s += line3(camC, rTip, 'stroke="#059669" stroke-width="2.2" marker-end="url(#mkGreen)"');
    s += axisLabel(uTip, cam.up, 'U_cam', '#dc2626', 13);
    s += axisLabel(rTip, cam.right, 'R_cam', '#047857', 13);
    if (Math.abs(state.gamma) > 0.5) {
      const gm = -gammaRad / 2;
      const gPos = A.v3.add(camC, A.v3.scale(A.v3.add(
        A.v3.scale(pose.yt, Math.cos(gm)), A.v3.scale(A.v3.scale(pose.xt, -1), Math.sin(gm))), 0.92));
      s += txt3(gPos, `γ=${state.gamma.toFixed(0)}°`, 'fill="#dc2626" font-weight="700" text-anchor="middle"', 0, 4);
    }

    // ---- 视场锥 + 远端 FOV 矩形（真实 FOV 角比例，距离 4.4） ----
    const Dfov = 4.4;
    const Q = A.v3.add(pts.S, A.v3.scale(cam.f, Dfov));
    const tx = Math.tan(A.rad(state.fovW / 2)), ty = Math.tan(A.rad(state.fovH / 2));
    const corners3 = [];
    for (const sx of [-1, 1]) for (const sy of [-1, 1]) {
      corners3.push(A.v3.add(Q, A.v3.scale(
        A.v3.add(A.v3.scale(cam.right, sx * tx), A.v3.scale(cam.up, sy * ty)), Dfov)));
    }
    const front = pts.tubeFront;
    for (const c of corners3) s += line3(front, c, 'stroke="#ef4444" stroke-width="1" opacity="0.28"');
    s += poly3(corners3, 'fill="rgba(239,68,68,0.10)" stroke="#ef4444" stroke-width="1.8"');
    const fovLabelPt = corners3.reduce((best, c) => (P(c)[1] < P(best)[1] ? c : best), corners3[0]);
    s += txt3(fovLabelPt, '成像视场', 'fill="#dc2626" font-weight="700" text-anchor="middle"', 0, -8);

    // ---- 目标光线与目标星（天空方向，由天文解给出，翻转不变） ----
    const starPos = A.v3.add(pts.S, A.v3.scale(res.r, 5.1));
    const targetBad = !res.ok && res.issues.some((i) => i.id === 'targetBelowHorizon' || i.id === 'latitudeRange');
    s += line3(front, starPos, targetBad ? 'stroke="#ef4444" stroke-width="1.8" stroke-dasharray="6 5" opacity="0.9"'
      : 'stroke="#f59e0b" stroke-width="1.8" stroke-dasharray="6 5" opacity="0.9" marker-end="url(#mkAmber)"');
    const [sx, sy] = P(starPos);
    const starColor = targetBad ? '#ef4444' : '#fbbf24';
    s += `<circle cx="${f1(sx)}" cy="${f1(sy)}" r="13" fill="${starColor}" opacity="0.18"/>`;
    s += `<text x="${f1(sx)}" y="${f1(sy + 1)}" text-anchor="middle" dominant-baseline="central" font-size="24" fill="${starColor}" class="svg-label" style="paint-order:stroke;stroke:#ffffff;stroke-width:3px">★</text>`;
    const tAnchor = sx > M3.W - 120 ? 'end' : 'start';
    const tdx = tAnchor === 'end' ? -14 : 14;
    s += `<text x="${f1(sx + tdx)}" y="${f1(sy - 13)}" text-anchor="${tAnchor}" class="svg-label tlabel" font-size="13" font-weight="700" fill="${targetBad ? '#b91c1c' : '#92400e'}">目标</text>`;
    s += `<text x="${f1(sx + tdx)}" y="${f1(sy + 5)}" text-anchor="${tAnchor}" class="svg-mono tlabel" font-size="11.5" fill="${targetBad ? '#b91c1c' : '#7c2d12'}">h=${res.horiz.alt.toFixed(1)}° A=${res.horiz.az.toFixed(0)}°${targetBad ? ' · 不可达' : ''}</text>`;

    // 翻转中提示角标
    if (animating) {
      s += `<g><rect x="14" y="14" width="238" height="30" rx="15" fill="#fff7ed" stroke="#f2d3a3"/>
        <text x="133" y="34" text-anchor="middle" font-size="13" font-weight="700" fill="#b45309" class="svg-label">翻转动作中：关节转动，目标方向不变</text></g>`;
    }
    s += '</svg>';
    return s;
  }

  // ============================================================
  //  SVG ② ：天空图（天顶等距投影）
  // ============================================================
  function buildSkySVG(v) {
    const { res, cam } = v;
    const W = 460, C = 230, R = 168, K = R / 90;
    // projectZenith 的 y 沿北分量为正；SVG 屏幕 y 向下，故这里取负，使北 N 在图上方
    const sk = (p) => {
      const q = A.projectZenith(p);
      return [C + K * q.x, C - K * q.y];
    };
    const pathFrom = (pts, close = false) =>
      pts.map((p, i) => { const [x, y] = sk(p); return `${i ? 'L' : 'M'}${f1(x)} ${f1(y)}`; }).join(' ') + (close ? ' Z' : '');

    let s = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${W} ${W}" role="img" aria-label="天空方位图">`;
    s += `<defs>
      <pattern id="hatch" width="9" height="9" patternTransform="rotate(45)" patternUnits="userSpaceOnUse">
        <line x1="0" y1="0" x2="0" y2="9" stroke="#3b2d63" stroke-width="2"/>
      </pattern>
      <marker id="skArrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto"><path d="M0,0 L10,5 L0,10 Z" fill="#60a5fa"/></marker>
    </defs>`;
    // 自包含深色底（页面 CSS 也会给 svg 上底色，这里保证独立导出/截图一致）
    s += `<rect x="0" y="0" width="${W}" height="${W}" fill="#0d1430"/>`;
    // 天区底色
    s += `<circle cx="${C}" cy="${C}" r="${R}" fill="#101a3d"/>`;
    // 地平线下阴影环（evenodd：外矩形挖去天圆）
    s += `<path d="M0 0H${W}V${W}H0Z M${C} ${C} m-${R} 0 a${R} ${R} 0 1 0 ${R * 2} 0 a${R} ${R} 0 1 0 -${R * 2} 0"
      fill="url(#hatch)" fill-rule="evenodd" opacity="0.55"/>`;
    // 高度圈（标签放在右侧，避开子午圈与北天极标注）
    for (const h of [60, 30]) {
      const r = K * (90 - h);
      s += `<circle cx="${C}" cy="${C}" r="${f1(r)}" fill="none" stroke="#2b3a6b" stroke-width="1" stroke-dasharray="3 5"/>`;
      s += `<text x="${f1(C + r + 8)}" y="${f1(C - r * 0.72 + 4)}" font-size="10" fill="#5b6b9e" class="svg-label">h=${h}°</text>`;
    }
    // 子午圈（N–S 直径；说明文字放在南段）
    s += `<line x1="${C}" y1="${C - R}" x2="${C}" y2="${C + R}" stroke="#33417a" stroke-width="1.2" stroke-dasharray="2 6"/>`;
    s += `<text x="${C + 8}" y="${C + R - 12}" font-size="10.5" fill="#7c8cbf" class="svg-label sky-tlabel">子午圈（H=0）</text>`;
    // 地平线
    s += `<circle cx="${C}" cy="${C}" r="${R}" fill="none" stroke="#7dd3fc" stroke-width="2"/>`;
    // 方位标签
    const card = [
      ['北 N', C, C - R - 12, 'middle', '#e2e8f0'],
      ['东 E', C + R + 12, C + 4, 'start', '#e2e8f0'],
      ['南 S', C, C + R + 20, 'middle', '#e2e8f0'],
      ['西 W', C - R - 12, C + 4, 'end', '#e2e8f0'],
    ];
    for (const [t, x, y, anc, col] of card) {
      s += `<text x="${x}" y="${y}" text-anchor="${anc}" font-size="14" font-weight="700" fill="${col}" class="svg-label sky-tlabel">${t}</text>`;
    }
    // 天顶
    s += `<circle cx="${C}" cy="${C}" r="3.5" fill="#fbbf24"/>`;
    s += `<line x1="${C - 7}" y1="${C}" x2="${C + 7}" y2="${C}" stroke="#fbbf24" stroke-width="1.4"/>`;
    s += `<line x1="${C}" y1="${C - 7}" x2="${C}" y2="${C + 7}" stroke="#fbbf24" stroke-width="1.4"/>`;
    s += `<text x="${C - 9}" y="${C - 9}" text-anchor="end" font-size="11.5" font-weight="700" fill="#fcd34d" class="svg-label sky-tlabel">天顶 Z</text>`;

    // 北天极（始终在子午线上；标签放圆点下方，避免与北点标签重叠）
    const Kvec = A.siteBasis(state.phi).K;
    const qK = A.projectZenith(Kvec);
    const [kx, ky] = [C + K * qK.x, C - K * qK.y];
    const kBelow = qK.z > 90.5;
    s += `<circle cx="${f1(kx)}" cy="${f1(ky)}" r="5" fill="${kBelow ? '#f87171' : '#34d399'}" stroke="#064e3b" stroke-width="1.5"/>`;
    s += `<text x="${f1(kx)}" y="${f1(ky + 20)}" text-anchor="middle" font-size="11.5" font-weight="700" fill="${kBelow ? '#fca5a5' : '#6ee7b7'}" class="svg-label sky-tlabel">北天极 φ=${state.phi.toFixed(0)}°${kBelow ? '（地平线下）' : ''}</text>`;

    // 目标周日圈（全天 H 0..360，分地上/地下两段）
    const above = [], below = [];
    let curAbove = null, curBelow = null;
    for (let H = 0; H <= 360; H += 2) {
      const r = A.targetVector(state.phi, H, state.dec);
      if (r.U >= -0.002) {
        if (!curAbove) { curAbove = []; above.push(curAbove); }
        curAbove.push(r); curBelow = null;
      } else {
        if (!curBelow) { curBelow = []; below.push(curBelow); }
        curBelow.push(r); curAbove = null;
      }
    }
    for (const seg of above) s += `<path d="${pathFrom(seg)}" fill="none" stroke="#60a5fa" stroke-width="1.3" opacity="0.55"/>`;
    for (const seg of below) s += `<path d="${pathFrom(seg)}" fill="none" stroke="#64748b" stroke-width="1.2" stroke-dasharray="4 5" opacity="0.7"/>`;
    // 向西方向箭头（周日圈上 H=60° 处，标签放在点下方）
    const ar = A.targetVector(state.phi, 60, state.dec);
    const [ax, ay] = sk(ar);
    s += `<circle cx="${f1(ax)}" cy="${f1(ay)}" r="2.5" fill="#60a5fa"/>`;
    s += `<text x="${f1(ax + 8)}" y="${f1(ay + 16)}" font-size="10.5" fill="#93c5fd" class="svg-label sky-tlabel">H 增大→向西</text>`;

    // 本次推进轨迹
    if (state.trail.length > 1) {
      const tp = state.trail.map((H) => A.targetVector(state.phi, H, state.dec));
      s += `<path d="${pathFrom(tp)}" fill="none" stroke="#fbbf24" stroke-width="2.6" stroke-linejoin="round" stroke-linecap="round" opacity="0.95"/>`;
    } else if (state.trail.length === 1) {
      const [tx, ty] = sk(A.targetVector(state.phi, state.trail[0], state.dec));
      s += `<circle cx="${f1(tx)}" cy="${f1(ty)}" r="3.5" fill="#fbbf24"/>`;
    }

    // FOV footprint（由当前相机帧角点直接投影；翻转/γ 变化都体现在这里）
    const corners = A.fovCornerVectors(cam, state.fovW, state.fovH);
    s += `<polygon points="${corners.map((c) => sk(c).map(f1).join(',')).join(' ')}"
      fill="rgba(251,113,133,0.20)" stroke="#fb7185" stroke-width="1.8" stroke-linejoin="round"/>`;

    // 目标当前位置
    const [tx2, ty2] = sk(res.r);
    const targetBad = !res.ok && res.issues.some((i) => i.id === 'targetBelowHorizon' || i.id === 'latitudeRange');
    s += `<circle cx="${f1(tx2)}" cy="${f1(ty2)}" r="11" fill="${targetBad ? '#ef4444' : '#fde047'}" opacity="0.22"/>`;
    s += `<text x="${f1(tx2)}" y="${f1(ty2 + 1)}" text-anchor="middle" dominant-baseline="central" font-size="20" fill="${targetBad ? '#f87171' : '#fde047'}" class="svg-label" style="paint-order:stroke;stroke:#0b1020;stroke-width:3px">★</text>`;
    // 相机 R/U 方向小轴（投影 y 与屏幕 y 反号）
    const screenDir = (vec, len) => {
      const q = A.projectZenith(vec);
      const ln = Math.hypot(q.x, q.y) || 1;
      return [len * q.x / ln, -len * q.y / ln];
    };
    for (const [vec, color] of [[cam.right, '#34d399'], [cam.up, '#f87171']]) {
      const [adx, ady] = screenDir(vec, 15);
      s += `<line x1="${f1(tx2)}" y1="${f1(ty2)}" x2="${f1(tx2 + adx)}" y2="${f1(ty2 + ady)}" stroke="${color}" stroke-width="2.2" stroke-linecap="round"/>`;
    }

    // 目标标注：优先放在远离圆心的外侧；近中心或贴左缘时放右侧，避免出界
    let lx, anchor;
    if (tx2 > C + 40) { lx = tx2 + 14; anchor = 'start'; }
    else if (tx2 < C - 40 && tx2 > 118) { lx = tx2 - 14; anchor = 'end'; }
    else { lx = tx2 + 14; anchor = 'start'; }
    s += `<text x="${f1(lx)}" y="${f1(ty2 - 16)}" text-anchor="${anchor}" font-size="12.5" font-weight="700" fill="${targetBad ? '#fca5a5' : '#fef08a'}" class="svg-label sky-tlabel">目标 α=${A.formatHMS(state.ra)} δ=${state.dec.toFixed(1)}°</text>`;
    s += `<text x="${f1(lx)}" y="${f1(ty2 + 16)}" text-anchor="${anchor}" font-size="11" class="svg-mono sky-tlabel" fill="${targetBad ? '#fca5a5' : '#cbd5e1'}">h=${res.horiz.alt.toFixed(2)}° A=${res.horiz.az.toFixed(1)}°${targetBad ? ' 不可达' : ''}</text>`;

    s += '</svg>';
    return s;
  }

  // ============================================================
  //  SVG ③ ：相机传感器视图 + 合成校准星网
  // ============================================================
  function buildFovSVG(v) {
    const { cam } = v;
    const W = 360, H = 312, PAD = 16;
    const iw = W - 2 * PAD, ih = H - 2 * PAD;
    const tanW = Math.tan(A.rad(state.fovW / 2));
    const tanH = Math.tan(A.rad(state.fovH / 2));
    const Hcur = state.lst - state.ra;
    const mapCam = (p) => {
      const xc = A.v3.dot(p, cam.right);
      const yc = A.v3.dot(p, cam.up);
      return [PAD + iw / 2 + (xc / tanW) * (iw / 2), PAD + ih / 2 - (yc / tanH) * (ih / 2)];
    };
    let s = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${W} ${H}" role="img" aria-label="相机视场与合成星网">`;
    s += `<rect x="0" y="0" width="${W}" height="${H}" fill="#0a0f1f"/>`;
    s += `<defs><clipPath id="sensorClip"><rect x="${PAD}" y="${PAD}" width="${iw}" height="${ih}" rx="4"/></clipPath></defs>`;
    s += `<rect x="${PAD}" y="${PAD}" width="${iw}" height="${ih}" rx="4" fill="#0d1530" stroke="#475569" stroke-width="1.5"/>`;
    // 四角括号
    const b = 12;
    const corner = (x, y, dx, dy) =>
      `<path d="M${x} ${y + dy * b} L${x} ${y} L${x + dx * b} ${y}" fill="none" stroke="#94a3b8" stroke-width="2"/>`;
    s += corner(PAD, PAD, 1, 1) + corner(W - PAD, PAD, -1, 1) + corner(PAD, H - PAD, 1, -1) + corner(W - PAD, H - PAD, -1, -1);

    s += `<g clip-path="url(#sensorClip)">`;
    // 合成 RA/Dec 网格星（固定在天空；随相机帧变换）
    const draVals = [-0.7, -0.35, 0, 0.35, 0.7];
    const ddecVals = [-0.95, -0.48, 0, 0.48, 0.95];
    for (const dra of draVals) for (const ddec of ddecVals) {
      const star = A.targetVector(state.phi, Hcur - dra, state.dec + ddec);
      const [x, y] = mapCam(star);
      if (x < PAD - 4 || x > W - PAD + 4 || y < PAD - 4 || y > H - PAD + 4) continue;
      const central = Math.abs(dra) < 1e-9 && Math.abs(ddec) < 1e-9;
      s += `<circle cx="${f1(x)}" cy="${f1(y)}" r="${central ? 3 : 1.7}" fill="${central ? '#fde047' : '#cbd5e1'}" opacity="${central ? 1 : 0.75}"/>`;
    }
    // 四颗命名校准星
    const landmarks = [
      ['A', 0.62, 0.62], ['B', -0.62, 0.62], ['C', 0.62, -0.62], ['D', -0.62, -0.62],
    ];
    for (const [name, dra, ddec] of landmarks) {
      const star = A.targetVector(state.phi, Hcur - dra, state.dec + ddec);
      const [x, y] = mapCam(star);
      s += `<circle cx="${f1(x)}" cy="${f1(y)}" r="3.2" fill="none" stroke="#93c5fd" stroke-width="1.4"/>`;
      s += `<text x="${f1(x + 6)}" y="${f1(y - 6)}" font-size="11" font-weight="700" fill="#93c5fd" class="svg-label">参考星 ${name}</text>`;
    }
    // 中心目标十字
    const [cx0, cy0] = mapCam(cam.f);
    s += `<line x1="${cx0 - 10}" y1="${cy0}" x2="${cx0 + 10}" y2="${cy0}" stroke="#fde047" stroke-width="1.6"/>`;
    s += `<line x1="${cx0}" y1="${cy0 - 10}" x2="${cx0}" y2="${cy0 + 10}" stroke="#fde047" stroke-width="1.6"/>`;
    s += `</g>`;
    // 传感器轴固定标注（面板即传感器坐标系）
    s += `<text x="${W - PAD - 6}" y="${H - PAD - 8}" text-anchor="end" font-size="11" fill="#34d399" class="svg-label">传感器右轴 R →</text>`;
    s += `<text x="${PAD + 6}" y="${PAD + 16}" font-size="11" fill="#f87171" class="svg-label">↑ 传感器上轴 U</text>`;
    s += `<text x="${W / 2}" y="${H - 12}" text-anchor="middle" font-size="10.5" fill="#64748b" class="svg-label">FOV ${state.fovW.toFixed(1)}° × ${state.fovH.toFixed(1)}°（γ 与翻转已计入帧变换）</text>`;
    s += '</svg>';
    return s;
  }

  // ============================================================
  //  角度读数表 / 横幅 / 徽标 / 分解条
  // ============================================================
  function renderAngles(v) {
    const { res, pose } = v;
    const rows = [
      { key: 'theta', sym: 'θ', name: '恒星时 LST', val: `${A.formatHMS(state.lst)} · ${A.norm360(state.lst).toFixed(2)}°`, hint: '输入量；播放/步进时连续推进（内部不取模）' },
      { key: 'ra', sym: 'α', name: '目标赤经 RA', val: `${A.formatHMS(state.ra)} · ${state.ra.toFixed(2)}°`, hint: '输入的固定目标坐标' },
      { key: 'H', sym: 'H', name: '时角 = θ − α', val: `${res.Hdisp.toFixed(2)}°`, hint: 'H=0 上中天；H&gt;0 偏西。绘图用未取模 H，故跨 ±180° 也连续' },
      { key: 'dec', sym: 'δ', name: '目标赤纬 Dec', val: `${state.dec.toFixed(1)}°`, hint: '输入量' },
      { key: 'horiz', sym: 'h/A', name: '高度角 / 方位角', val: `${res.horiz.alt.toFixed(2)}° / ${res.horiz.az.toFixed(1)}°`, hint: 'A 从北向东量；天顶附近 A 奇异会快速翻转，属坐标现象而非装置突转' },
      { key: 'phi', sym: 'φ', name: '观测纬度 = 极轴仰角', val: `${state.phi.toFixed(1)}°`, hint: '改 φ 即重算 K/M/J 与 h/A；暂停时可直接拖动' },
      { key: 'a', sym: 'a', name: 'RA 转角（绕极轴 K，右手）', val: `${pose.aDeg.toFixed(1)}°${v.animating ? '（插值中）' : ''}`, hint: state.branch === 'B' || v.animating ? 'B 解 a=180°−H；与 A 解相差恰 180°' : 'A 解 a=−H；a=0 时 DEC 轴指向东–西' },
      { key: 'beta', sym: 'β', name: 'DEC 转角（绕 DEC 轴）', val: `${pose.betaDeg.toFixed(1)}°${v.animating ? '（插值中）' : ''}`, hint: 'A 解 β=δ；B 解 β=180°−δ；两者重建出同一光轴 f' },
      { key: 'gamma', sym: 'γ', name: '相机安装角', val: `${state.gamma.toFixed(1)}°`, hint: '绕光轴 f 叠加在支架镜筒帧上，与支路无关' },
      { key: 'flip', sym: 'Δ', name: '翻转支路贡献', val: state.branch === 'B' ? '+180°' : '0°', hint: 'B 支路相机 R/U 相对 A 严格取反（测试验证）', flip: true },
      { key: 'psi', sym: 'ψ', name: '视场滚转（解卷绕读数）', val: `${rollTrack.unw.toFixed(1)}°`, hint: '相机 U 相对北天极投影基准的有向角，逐帧解卷绕，无 ±180° 突跳' },
    ];
    $('angleGrid').innerHTML = rows.map((r) => `
      <div class="angle-row${r.flip ? ' is-flip' : ''}" data-key="${r.key}">
        <div class="angle-sym">${r.sym}</div>
        <div class="angle-body">
          <div class="angle-name"><span>${r.name}</span><span class="angle-val">${r.val}</span></div>
          <div class="angle-hint">${r.hint}</div>
        </div>
      </div>`).join('');
  }

  function renderBanner(v) {
    const box = $('reachBanner');
    const html = [];
    if (v.animating) {
      html.push(`<div class="reach-issue info"><b>翻转动作进行中</b>支架关节正在从 A 解插值到 B 解；右侧天空图上的目标星保持在天文解位置不动，相机视场随支架转动，结束后与目标重新对准。</div>`);
    }
    for (const i of v.res.issues) {
      html.push(`<div class="reach-issue ${i.level}"><b>${esc(i.title)}</b>${esc(i.text)}</div>`);
    }
    if (!v.animating && v.res.issues.length === 0) {
      html.push(`<div class="reach-issue ok"><b>当前姿态可达</b>目标高度 h=${v.res.horiz.alt.toFixed(1)}°，纬度在模型范围内，简化支架各部件净空正常。</div>`);
    }
    box.innerHTML = html.join('');
  }

  function renderBadge(v) {
    const badge = $('poseBadge');
    const chip = $('branchChip');
    const side = sideName(v.pose.xt);
    chip.textContent = `支路 ${state.branch} · ${side}`;
    chip.className = 'branch-chip' + (state.branch === 'B' ? ' branch-B' : '') + (v.animating ? ' flipping' : '');
    if (v.animating) {
      badge.className = 'pose-badge busy';
      badge.textContent = '翻转转动中…';
    } else if (!v.res.ok) {
      badge.className = 'pose-badge err';
      badge.textContent = `不可达 · 支路 ${state.branch} · ${side}`;
    } else if (v.res.issues.some((i) => i.level === 'warn')) {
      badge.className = 'pose-badge warn';
      badge.textContent = `可达（有提示）· 支路 ${state.branch} · ${side}`;
    } else {
      badge.className = 'pose-badge ok';
      badge.textContent = `可达 · 支路 ${state.branch} · ${side}`;
    }
    const btnFlip = $('btnFlip');
    btnFlip.textContent = state.branch === 'A' ? '🔄 过中天翻转（A → B）' : '↩ 翻回支路 A（B → A）';
  }

  function renderDecomp() {
    $('fovDecomp').innerHTML = `
      <div class="decomp-item gamma"><div class="d-label">相机安装角 γ<br>（用户输入）</div><div class="d-value">${state.gamma.toFixed(0)}°</div></div>
      <div class="decomp-item flip"><div class="d-label">装置翻转 Δflip<br>（支路代数）</div><div class="d-value">${state.branch === 'B' ? '+180°' : '0°'}</div></div>
      <div class="decomp-item psi"><div class="d-label">视场滚转 ψ<br>（连续解卷绕）</div><div class="d-value">${rollTrack.unw.toFixed(1)}°</div></div>`;
  }

  // ---------------- 总渲染 ----------------
  function render() {
    const v = currentView();
    updateRollTrack(v);
    $('mountView').innerHTML = buildMountSVG(v);
    $('skyView').innerHTML = buildSkySVG(v);
    $('fovView').innerHTML = buildFovSVG(v);
    renderAngles(v);
    renderBanner(v);
    renderBadge(v);
    renderDecomp();
    applyTourFocus();
  }

  // ---------------- 控件同步 ----------------
  function syncLstControls() {
    const hours = A.norm360(state.lst) / 15;
    $('lstRange').value = hours.toFixed(2);
    $('lstHour').value = hours.toFixed(2);
    $('lstValue').textContent = A.formatHMS(state.lst);
  }
  function updateLabels() {
    $('latValue').textContent = `${state.phi.toFixed(1)}°`;
    $('lstValue').textContent = A.formatHMS(state.lst);
    $('raValue').textContent = A.formatHMS(state.ra);
    $('decValue').textContent = `${state.dec.toFixed(1)}°`;
    $('gammaValue').textContent = `${state.gamma.toFixed(0)}°`;
  }
  function syncInputs() {
    $('latRange').value = state.phi; $('latNum').value = state.phi;
    syncLstControls();
    $('raRange').value = (state.ra / 15).toFixed(2); $('raHour').value = (state.ra / 15).toFixed(2);
    $('raValue').textContent = A.formatHMS(state.ra);
    $('decRange').value = state.dec; $('decNum').value = state.dec;
    $('gammaRange').value = ((state.gamma % 360) + 360) % 360; $('gammaNum').value = state.gamma;
    $('fovW').value = state.fovW; $('fovH').value = state.fovH;
    updateLabels();
  }
  function clearPresetActive() {
    document.querySelectorAll('.btn-preset').forEach((b) => b.classList.remove('active'));
  }
  function setPresetActive(id) {
    clearPresetActive();
    const map = { equator: 'presetEquator', highLat: 'presetHigh', latitudeChallenge: 'presetChallenge' };
    const el = $(map[id]);
    if (el) el.classList.add('active');
  }

  function loadPreset(id) {
    const p = A.TEACHING_PRESETS[id];
    if (!p) return;
    setPlaying(false);
    cancelFlip();
    state.phi = p.latitudeDeg; state.lst = p.lstDeg; state.ra = p.raDeg; state.dec = p.decDeg;
    state.gamma = p.gammaDeg; state.fovW = p.fovWidthDeg; state.fovH = p.fovHeightDeg;
    state.branch = p.branch || 'A';
    state.animPose = null; state.flip = null;
    seedTrail(); resetRoll(); syncInputs(); setPresetActive(id);
    const note = $('presetNote');
    note.textContent = p.note; note.classList.add('show');
    render();
  }

  // ---------------- 播放 ----------------
  function setPlaying(on) {
    state.playing = on;
    const btn = $('btnPlay');
    btn.textContent = on ? '⏸ 暂停推进' : '▶ 播放恒星时';
    btn.classList.toggle('playing', on);
    if (on) {
      playLast = performance.now();
      cancelAnimationFrame(playRaf);
      const loop = (now) => {
        if (!state.playing) return;
        const dt = Math.min(0.05, (now - playLast) / 1000);
        playLast = now;
        const rate = parseFloat($('speedRate').value) || 6;
        state.lst += rate * dt;
        recordTrail();
        render();
        syncLstControls();
        playRaf = requestAnimationFrame(loop);
      };
      playRaf = requestAnimationFrame(loop);
    } else {
      cancelAnimationFrame(playRaf);
    }
  }

  function stepLst(dir) {
    setPlaying(false);
    const step = parseFloat($('stepSize').value) || 1;
    state.lst += dir * step;
    recordTrail();
    render();
    syncLstControls();
  }

  // ---------------- 翻转动画 ----------------
  function easeInOutCubic(t) { return t < 0.5 ? 4 * t * t * t : 1 - Math.pow(-2 * t + 2, 3) / 2; }

  function cancelFlip() {
    cancelAnimationFrame(flipRaf);
    state.flip = null; state.animPose = null;
    $('controlFieldset').disabled = false;
  }

  function runFlip(targetBranch, animate) {
    if (state.flip || state.show) return Promise.resolve();
    setPlaying(false);
    const H = state.lst - state.ra;
    const from = A.mountPose({ latitudeDeg: state.phi, Hdeg: H, decDeg: state.dec, branch: state.branch });
    const to = A.mountPose({ latitudeDeg: state.phi, Hdeg: H, decDeg: state.dec, branch: targetBranch });
    if (!animate) {
      state.branch = targetBranch;
      state.animPose = null;
      resetRoll();
      render();
      return Promise.resolve();
    }
    $('controlFieldset').disabled = true;
    state.flip = { t0: performance.now(), dur: 1400, fromA: from.aDeg, fromB: from.betaDeg, toA: to.aDeg, toB: to.betaDeg, target: targetBranch };
    return new Promise((resolve) => {
      const frame = (now) => {
        const f = state.flip;
        if (!f) { resolve(); return; }
        const t = Math.min(1, (now - f.t0) / f.dur);
        const e = easeInOutCubic(t);
        const a = f.fromA + (f.toA - f.fromA) * e;
        const b = f.fromB + (f.toB - f.fromB) * e;
        state.animPose = A.poseFromJoints({ latitudeDeg: state.phi, aDeg: a, betaDeg: b });
        render();
        if (t < 1) {
          flipRaf = requestAnimationFrame(frame);
        } else {
          state.branch = f.target;
          state.flip = null; state.animPose = null;
          $('controlFieldset').disabled = false;
          resetRoll();
          render();
          resolve();
        }
      };
      flipRaf = requestAnimationFrame(frame);
    });
  }

  function toggleFlip() {
    if (state.flip || state.show) return;
    const target = state.branch === 'A' ? 'B' : 'A';
    runFlip(target, $('flipAnimChk').checked);
  }

  // ---------------- 一键演出脚本 ----------------
  function wait(ms) { return new Promise((r) => setTimeout(r, ms)); }
  function tweenLst(targetLst, dur) {
    return new Promise((resolve) => {
      const from = state.lst;
      const t0 = performance.now();
      const frame = (now) => {
        const t = Math.min(1, (now - t0) / dur);
        const e = t < 0.5 ? 2 * t * t : 1 - Math.pow(-2 * t + 2, 2) / 2;
        state.lst = from + (targetLst - from) * e;
        recordTrail();
        render();
        syncLstControls();
        if (t < 1) requestAnimationFrame(frame); else resolve();
      };
      requestAnimationFrame(frame);
    });
  }

  async function runShow() {
    if (state.show || state.flip) return;
    state.show = true;
    const btn = $('btnShow');
    btn.disabled = true; btn.textContent = '演出中… 请观察';
    $('tourPrev').disabled = true; $('tourNext').disabled = true;
    loadPreset('equator');
    await wait(700);
    await tweenLst(state.ra - 20, 3600);   // H: -20 → 0 之前
    await tweenLst(state.ra, 4200);        // 到达中天/天顶
    await wait(1000);
    await runFlip('B', true);              // 翻转
    await wait(500);
    await tweenLst(state.ra + 20, 4200);   // 翻转后继续
    await wait(500);
    state.show = false;
    btn.disabled = false; btn.textContent = '▶ 一键演出翻转全过程';
    $('tourPrev').disabled = false; $('tourNext').disabled = false;
    render();
  }

  // ---------------- 引导步骤 ----------------
  const TOUR = [
    {
      title: '第 1 步 · 认识输入与两组教学参数', focus: 'presets',
      body: '左侧输入观测纬度 φ、固定恒星时 θ、目标赤经 α/赤纬 δ 与相机安装角 γ；所有图形都由 ENU 向量和支架旋转帧直接算出。先点“赤道附近 φ=2°”：目标 δ=2°，过中天时正好穿过天顶；再点“高纬 φ=60°”可对比极轴倾角。',
      apply() { loadPreset('equator'); },
    },
    {
      title: '第 2 步 · 推进恒星时：目标只沿天空连续移动', focus: 'lst',
      body: '点“单步 ▶”或“播放恒星时”，θ 逐步增大，时角 H=θ−α 随之增大，目标沿以天极为中心的周日圈向西移动。右侧天空图里的琥珀色亮线是本次走过的轨迹——它在任何时候都连续，不会因为支架动作而跳到天空另一侧。',
      apply() {
        loadPreset('equator');
        state.lst = state.ra - 12;
        seedTrail(); resetRoll(); syncInputs(); render();
      },
    },
    {
      title: '第 3 步 · 接近中天与天顶：方位角的奇异点', focus: 'altaz',
      body: '把 θ 定位到 α（H=0）：本例 φ=δ=2°，目标恰好位于天顶。此时方位角 A 失去定义，朴素的 atan2 加取模会让读数在约 90°↔270° 之间突跳。本页用向量投影绘制：天顶处投影收敛到圆心，支架帧与相机帧连续，所以图形没有整圈突转；角度表仍保留主值读数并在此提示奇异。',
      apply() {
        setPlaying(false);
        state.branch = 'A'; cancelFlip();
        state.lst = state.ra;
        seedTrail(); resetRoll(); syncInputs(); render();
      },
    },
    {
      title: '第 4 步 · 过中天翻转：只切换支架的解支路', focus: 'branch',
      body: '同一目标有两组关节解。A 支路：a=−H、β=δ；B 支路：a=180°−H、β=180°−δ。两组解的光轴 f 逐分量相同（底部测试断言误差 < 1e-11°）。翻转后 RA 壳体转 180°，鞍座端从 DEC 轴一侧换到另一侧——几何上就是东/西侧姿态互换，相机帧绕光轴恰好转 180°。请盯住右侧天空图的目标星：它没有跳。',
      apply() {
        setPlaying(false);
        state.branch = 'A'; cancelFlip();
        state.lst = state.ra;
        seedTrail(); resetRoll(); syncInputs(); render();
        runFlip('B', $('flipAnimChk').checked);
      },
    },
    {
      title: '第 5 步 · 翻转后继续：两条支路接成同一条轨迹', focus: 'sky',
      body: '现在保持 B 支路，把恒星时推进到 H=+10°。天空中的轨迹与翻转前连成同一条连续弧线；FOV 的四个角点组成的 footprint 集合与翻转前完全相同（测试验证），但传感器视图里的合成校准星网整体转了 180°——这正是实拍时“翻转后构图上下颠倒”的来源。',
      apply() {
        state.flip = null; state.animPose = null; $('controlFieldset').disabled = false;
        state.branch = 'B';
        state.lst = state.ra + 10;
        seedTrail(); resetRoll(); syncInputs(); render();
      },
    },
    {
      title: '第 6 步 · 视场朝向：相机安装角 γ 与翻转分别算清', focus: 'gamma',
      body: '把相机安装角 γ 拖到 30°：传感器星网相对支架基准连续旋转 30°，角度表中 γ 行、Δ翻转行（B=+180°）与解卷绕滚转 ψ 是三份分开的量。画面始终用正交帧 (R,U,f) 直接变换，不用角度取模驱动旋转，因此跨天顶不会出现一整圈突转。',
      apply() {
        state.branch = 'B'; state.gamma = 30; state.lst = state.ra;
        syncInputs(); resetRoll(); render();
      },
    },
    {
      title: '第 7 步 · 暂停后改纬度：姿态重算并标出不可达', focus: 'phi',
      body: '先暂停。下面模拟你在暂停状态把纬度从赤道附近拖到高纬 60°（目标改为 δ=−25°、H=+70° 的低赤纬情形）：极轴仰角与 3D 支架立即按新 φ 重算；目标高度从约 +17° 变为约 −12°，天空图中目标落入地平线下的阴影区并标红，横幅明确列出不可达原因。把纬度拖回 2° 即可恢复可达。',
      apply() {
        setPlaying(false);
        loadPreset('latitudeChallenge'); // φ=2 的可达对照
        setTimeout(() => {
          state.phi = 60;
          syncInputs(); render();
        }, 1100);
      },
    },
    {
      title: '第 8 步 · 高纬对照与自动化测试', focus: 'tests',
      body: '切到高纬预设 φ=60°、δ=60°：同样是“过中天穿天顶”的情节，但极轴明显更陡，支架姿态与视场的连续旋转率都不同。页面底部可运行 17 项检查（坐标往返、翻转前后目标一致、角度连续性、纬度可达性）；命令行 npm test 运行同一套断言。课堂演示到此可以自由拖动所有参数。',
      apply() { loadPreset('highLat'); },
    },
  ];

  function buildTourDots() {
    $('tourDots').innerHTML = TOUR.map((_, i) =>
      `<button type="button" class="tour-dot" data-i="${i}" aria-label="跳转到第 ${i + 1} 步"></button>`).join('');
    $('tourDots').querySelectorAll('.tour-dot').forEach((dot) => {
      dot.addEventListener('click', () => goTour(Number(dot.dataset.i)));
    });
  }
  function goTour(i) {
    state.tour = clamp(i, 0, TOUR.length - 1);
    const step = TOUR[state.tour];
    $('tourTitle').textContent = step.title;
    $('tourBody').textContent = step.body;
    $('tourPrev').disabled = state.tour === 0;
    $('tourNext').textContent = state.tour === TOUR.length - 1 ? '↺ 重新开始' : '下一步 →';
    $('tourDots').querySelectorAll('.tour-dot').forEach((d, idx) => {
      d.classList.toggle('active', idx === state.tour);
      d.classList.toggle('done', idx < state.tour);
    });
    step.apply();
  }
  function applyTourFocus() {
    document.querySelectorAll('.tour-focus').forEach((el) => el.classList.remove('tour-focus'));
    const key = state.tour >= 0 ? TOUR[state.tour].focus : null;
    if (!key) return;
    const map = {
      presets: '#presetRow', phi: '#field-lat', lst: '#field-lst', ra: '#field-ra',
      dec: '#field-dec', gamma: '#field-gamma', branch: '#field-branch',
      sky: '#skyCard', tests: '#testCard', altaz: '[data-key="horiz"]',
    };
    const el = document.querySelector(map[key] || `[data-focus="${key}"]`);
    if (el) el.classList.add('tour-focus');
  }

  // ---------------- 自测面板 ----------------
  function runTests() {
    const report = Checks.runChecks();
    const headerCount = $('headerTestCount');
    headerCount.textContent = `${report.passed}/${report.total}`;
    $('btnHeaderTests').classList.toggle('fail', report.passed < report.total);
    const sum = $('testSummary');
    sum.className = 'test-summary' + (report.passed === report.total ? '' : ' fail');
    sum.textContent = `检查结果：通过 ${report.passed} / ${report.total} 项 —— ` +
      (report.passed === report.total
        ? '坐标往返、翻转前后目标一致、角度连续性、纬度可达性全部符合预期。'
        : '存在失败项，请看下方明细。');
    $('testList').innerHTML = report.results.map((r) => `
      <li class="${r.pass ? 'pass' : 'fail'}">
        <span class="tick">${r.pass ? '✓' : '!'}</span>
        <div><span class="test-name">${esc(r.name)}</span>${r.detail ? `<span class="test-detail">${esc(r.detail)}</span>` : ''}</div>
      </li>`).join('');
    return report;
  }

  // ---------------- 事件绑定 ----------------
  function bindPair(rangeId, numId, applyValue, opts = {}) {
    const range = $(rangeId), num = $(numId);
    range.addEventListener('input', () => {
      applyValue(parseFloat(range.value));
      afterManualChange(opts.key);
    });
    num.addEventListener('input', () => {
      const v = parseFloat(num.value);
      if (Number.isFinite(v)) { applyValue(v); afterManualChange(opts.key); }
    });
    num.addEventListener('change', () => syncInputs());
  }
  function afterManualChange(key) {
    clearPresetActive();
    updateLabels();
    if (key === 'phi') { /* 轨迹 H 采样不变，渲染时按新 φ 重投影 */ }
    if (key === 'ra') { seedTrail(); }
    render();
  }

  function bindEvents() {
    // 预设
    $('presetEquator').addEventListener('click', () => loadPreset('equator'));
    $('presetHigh').addEventListener('click', () => loadPreset('highLat'));
    $('presetChallenge').addEventListener('click', () => loadPreset('latitudeChallenge'));

    // 纬度 / 赤经 / 赤纬 / γ
    bindPair('latRange', 'latNum', (v) => { state.phi = clamp(v, -90, 90); }, { key: 'phi' });
    bindPair('decRange', 'decNum', (v) => { state.dec = clamp(v, -90, 90); seedTrail(); }, { key: 'dec' });
    bindPair('gammaRange', 'gammaNum', (v) => { state.gamma = v; }, { key: 'gamma' });
    bindPair('raRange', 'raHour', (h) => { state.ra = clamp(h, 0, 24) * 15; seedTrail(); }, { key: 'ra' });

    // 恒星时（小时）双控件：直接定位，清空旧轨迹后以当前点起笔
    const lstFromHours = (h) => {
      state.lst = clamp(h, 0, 24) * 15;
      setPlaying(false);
      seedTrail(); resetRoll();
      clearPresetActive();
      syncLstControls(); updateLabels(); render();
    };
    $('lstRange').addEventListener('input', () => lstFromHours(parseFloat($('lstRange').value)));
    $('lstHour').addEventListener('input', () => {
      const h = parseFloat($('lstHour').value);
      if (Number.isFinite(h)) lstFromHours(h);
    });
    $('lstHour').addEventListener('change', () => syncInputs());

    // FOV
    $('fovW').addEventListener('input', () => { const v = parseFloat($('fovW').value); if (v > 0) { state.fovW = v; render(); } });
    $('fovH').addEventListener('input', () => { const v = parseFloat($('fovH').value); if (v > 0) { state.fovH = v; render(); } });

    // 播放 / 步进 / 中天
    $('btnPlay').addEventListener('click', () => setPlaying(!state.playing));
    $('btnStepBack').addEventListener('click', () => stepLst(-1));
    $('btnStepFwd').addEventListener('click', () => stepLst(1));
    $('btnMeridian').addEventListener('click', () => {
      setPlaying(false);
      state.lst = state.ra;
      recordTrail(); resetRoll(); syncLstControls(); render();
    });

    // 支路
    $('btnFlip').addEventListener('click', toggleFlip);
    $('btnBranchA').addEventListener('click', () => {
      cancelFlip(); state.branch = 'A'; resetRoll(); render();
    });

    // 引导 / 演出 / 测试
    $('tourPrev').addEventListener('click', () => goTour(state.tour <= 0 ? 0 : state.tour - 1));
    $('tourNext').addEventListener('click', () => {
      if (state.tour >= TOUR.length - 1) { goTour(0); } else { goTour(state.tour + 1); }
    });
    $('btnShow').addEventListener('click', runShow);
    $('btnRunTests').addEventListener('click', () => { runTests(); $('testCard').scrollIntoView({ behavior: 'smooth', block: 'start' }); });
    $('btnHeaderTests').addEventListener('click', () => { runTests(); $('testCard').scrollIntoView({ behavior: 'smooth', block: 'start' }); });

    // 键盘快捷键（不拦截表单控件与按钮的原生空格行为）
    document.addEventListener('keydown', (e) => {
      const tag = (document.activeElement && document.activeElement.tagName) || '';
      if (/INPUT|SELECT|TEXTAREA/.test(tag)) return;
      if (e.code === 'Space' && tag !== 'BUTTON') { e.preventDefault(); setPlaying(!state.playing); }
      else if (e.code === 'ArrowRight' && tag !== 'BUTTON') { e.preventDefault(); stepLst(1); }
      else if (e.code === 'ArrowLeft' && tag !== 'BUTTON') { e.preventDefault(); stepLst(-1); }
      else if (e.key === 'f' || e.key === 'F') { toggleFlip(); }
    });

    // 页面隐藏时暂停播放，避免后台累计
    document.addEventListener('visibilitychange', () => { if (document.hidden && state.playing) setPlaying(false); });
  }

  function init() {
    if (!window.Astro || !window.AstroChecks) {
      $('mountView').innerHTML = '<p style="padding:20px;color:#b91c1c">核心脚本 js/astro.js 或 js/checks.js 未加载，请通过本地服务或直接打开 index.html。</p>';
      return;
    }
    buildTourDots();
    bindEvents();
    syncInputs();
    runTests();
    render();
  }

  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', init);
  else init();

  // 供浏览器控制台与自动化冒烟检查使用的只读-ish 句柄
  window.GemDemo = { state, render, loadPreset, runFlip, setPlaying, goTour, runTests, TOUR };
})();
