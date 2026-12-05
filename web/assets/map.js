/* 二维地图 + 高度尺：纯 SVG 渲染，无外部依赖。坐标均为虚拟教学米。 */
(function (global) {
  'use strict';
  const SVG_NS = 'http://www.w3.org/2000/svg';
  const VIEW_W = 760;
  const VIEW_H = 560;

  function svgNode(tag, attrs, parent) {
    const n = document.createElementNS(SVG_NS, tag);
    if (attrs) {
      for (const k in attrs) {
        if (k === 'text') n.textContent = attrs[k];
        else n.setAttribute(k, attrs[k]);
      }
    }
    if (parent) parent.appendChild(n);
    return n;
  }

  function niceMax(v) {
    const steps = [10, 20, 30, 40, 50, 60, 80, 100, 120, 150, 200, 250, 300];
    for (const s of steps) if (v <= s) return s;
    return Math.ceil(v / 50) * 50;
  }

  // ---------- 二维地图 ----------
  class DrillMap {
    constructor(svg) {
      this.svg = svg;
      svg.setAttribute('viewBox', `0 0 ${VIEW_W} ${VIEW_H}`);
      svg.setAttribute('role', 'img');
      this.layerGrid = svgNode('g', {}, svg);
      this.layerScene = svgNode('g', {}, svg);
      this.layerTrail = svgNode('g', {}, svg);
      this.layerRoute = svgNode('g', {}, svg);
      this.layerFence = svgNode('g', {}, svg);
      this.layerHome = svgNode('g', {}, svg);
      this.layerDrone = svgNode('g', {}, svg);
      this.layerPick = svgNode('g', {}, svg);
      this.view = null; // {scale, cx, cy} 世界中心（米）
      this.pickHandler = null;
      this._click = this.onClick.bind(this);
      svg.addEventListener('click', this._click);
      svg.style.cursor = 'default';
    }

    destroy() { this.svg.removeEventListener('click', this._click); }

    setPickHandler(fn) {
      this.pickHandler = fn;
      this.svg.style.cursor = fn ? 'crosshair' : 'default';
    }

    onClick(e) {
      if (!this.pickHandler || !this.view) return;
      const pt = this.svg.createSVGPoint();
      pt.x = e.clientX; pt.y = e.clientY;
      const ctm = this.svg.getScreenCTM();
      if (!ctm) return;
      const p = pt.matrixTransform(ctm.inverse());
      const w = this.screenToWorld(p.x, p.y);
      this.pickHandler(w.x, w.y);
    }

    // 世界坐标 → viewBox 坐标（y 轴翻转，符合地图北上）
    w2s(x, y) {
      const v = this.view;
      return [VIEW_W / 2 + (x - v.cx) * v.scale, VIEW_H / 2 - (y - v.cy) * v.scale];
    }
    s2w(sx, sy) {
      const v = this.view;
      return { x: (sx - VIEW_W / 2) / v.scale + v.cx, y: -(sy - VIEW_H / 2) / v.scale + v.cy };
    }

    computeView(cfg, trail, pose) {
      const pts = [];
      if (cfg && cfg.home) pts.push([cfg.home.x, cfg.home.y]);
      if (cfg && cfg.fence) {
        const f = cfg.fence;
        pts.push([f.x0, f.y0], [f.x1, f.y1], [f.x0, f.y1], [f.x1, f.y0]);
      }
      if (cfg && cfg.startPose) pts.push([cfg.startPose.x, cfg.startPose.y]);
      (trail || []).forEach(p => pts.push([p.x, p.y]));
      if (pose) pts.push([pose.x, pose.y]);
      if (!pts.length) pts.push([0, 0]);
      let minX = Infinity, maxX = -Infinity, minY = Infinity, maxY = -Infinity;
      pts.forEach(([x, y]) => {
        minX = Math.min(minX, x); maxX = Math.max(maxX, x);
        minY = Math.min(minY, y); maxY = Math.max(maxY, y);
      });
      const pad = 24;
      const spanX = Math.max(60, maxX - minX + pad * 2);
      const spanY = Math.max(46, maxY - minY + pad * 2);
      const scale = Math.min((VIEW_W - 70) / spanX, (VIEW_H - 70) / spanY);
      return { cx: (minX + maxX) / 2, cy: (minY + maxY) / 2, scale };
    }

    render(opts) {
      const cfg = opts.config || {};
      const pose = opts.pose || { x: 0, y: 0, alt: 0 };
      const trail = opts.trail || [];
      // 回放/外部传入 fixedView 时使用；否则按内容自适应。
      this.view = opts.view || this.computeView(cfg, trail, pose);
      const v = this.view;

      this.layerGrid.innerHTML = '';
      this.layerScene.innerHTML = '';
      this.layerTrail.innerHTML = '';
      this.layerRoute.innerHTML = '';
      this.layerFence.innerHTML = '';
      this.layerHome.innerHTML = '';
      this.layerDrone.innerHTML = '';
      this.layerPick.innerHTML = '';

      // 背景
      svgNode('rect', { x: 0, y: 0, width: VIEW_W, height: VIEW_H, fill: '#0a1426' }, this.layerGrid);

      // 网格（10m 细线，50m 粗线 + 坐标标注）
      const tl = this.s2w(0, VIEW_H), br = this.s2w(VIEW_W, 0);
      const gx0 = Math.floor(tl.x / 10) * 10, gx1 = Math.ceil(br.x / 10) * 10;
      const gy0 = Math.floor(br.y / 10) * 10, gy1 = Math.ceil(tl.y / 10) * 10;
      for (let x = gx0; x <= gx1; x += 10) {
        const [sx] = this.w2s(x, 0);
        const major = x % 50 === 0;
        svgNode('line', { x1: sx, y1: 0, x2: sx, y2: VIEW_H, stroke: major ? '#1d3355' : '#14243f', 'stroke-width': major ? 1.2 : 0.7 }, this.layerGrid);
        if (major) svgNode('text', { x: sx + 3, y: VIEW_H - 6, fill: '#5f7aa3', 'font-size': 11, text: x + 'm' }, this.layerGrid);
      }
      for (let y = gy0; y <= gy1; y += 10) {
        const [, sy] = this.w2s(0, y);
        const major = y % 50 === 0;
        svgNode('line', { x1: 0, y1: sy, x2: VIEW_W, y2: sy, stroke: major ? '#1d3355' : '#14243f', 'stroke-width': major ? 1.2 : 0.7 }, this.layerGrid);
        if (major) svgNode('text', { x: 6, y: sy - 3, fill: '#5f7aa3', 'font-size': 11, text: y + 'm' }, this.layerGrid);
      }
      // 指北针
      const north = svgNode('g', { transform: `translate(${VIEW_W - 40},42)` }, this.layerGrid);
      svgNode('polygon', { points: '0,-16 6,8 0,3 -6,8', fill: '#9db2d0' }, north);
      svgNode('text', { x: 0, y: -22, 'text-anchor': 'middle', fill: '#9db2d0', 'font-size': 13, 'font-weight': 700, text: 'N' }, north);
      // 比例尺（取 50m 对应的像素）
      const barPx = 50 * v.scale;
      const bar = svgNode('g', { transform: `translate(18,${VIEW_H - 22})` }, this.layerGrid);
      svgNode('rect', { x: -6, y: -16, width: barPx + 46, height: 26, rx: 6, fill: 'rgba(10,20,38,.72)' }, bar);
      svgNode('line', { x1: 0, y1: 0, x2: barPx, y2: 0, stroke: '#cdd9ee', 'stroke-width': 3 }, bar);
      svgNode('line', { x1: 0, y1: -5, x2: 0, y2: 5, stroke: '#cdd9ee', 'stroke-width': 2 }, bar);
      svgNode('line', { x1: barPx, y1: -5, x2: barPx, y2: 5, stroke: '#cdd9ee', 'stroke-width': 2 }, bar);
      svgNode('text', { x: barPx / 2, y: -7, 'text-anchor': 'middle', fill: '#cdd9ee', 'font-size': 11, text: '50 m（虚拟刻度）' }, bar);

      // 围栏
      if (cfg.fence) {
        const f = cfg.fence;
        const [x0s, y1s] = this.w2s(f.X0, f.Y1); // 左上（世界 y 大 → 屏幕 y 小）
        const [x1s, y0s] = this.w2s(f.X1, f.Y0);
        const rx = Math.min(x0s, x1s), ry = Math.min(y0s, y1s), rw = Math.abs(x1s - x0s), rh = Math.abs(y1s - y0s);
        const fg = this.layerFence;
        svgNode('rect', { x: rx, y: ry, width: rw, height: rh, rx: 4, fill: 'rgba(248,113,113,.10)', stroke: '#f87171', 'stroke-width': 2, 'stroke-dasharray': '8 5' }, fg);
        svgNode('rect', { x: rx, y: ry - 20, width: 168, height: 18, rx: 4, fill: 'rgba(60,12,20,.85)' }, fg);
        svgNode('text', { x: rx + 8, y: ry - 7, fill: '#fca5a5', 'font-size': 12, 'font-weight': 700,
          text: `虚拟围栏 · 顶部 ${fmt(f.Top)}m` }, fg);
        // 围栏四角小柱
        [[f.X0, f.Y0], [f.X1, f.Y0], [f.X0, f.Y1], [f.X1, f.Y1]].forEach(([x, y]) => {
          const [sx, sy] = this.w2s(x, y);
          svgNode('circle', { cx: sx, cy: sy, r: 3.5, fill: '#f87171' }, fg);
        });
      }

      // 起降点
      if (cfg.home) {
        const [hx, hy] = this.w2s(cfg.home.x, cfg.home.y);
        const hg = this.layerHome;
        svgNode('circle', { cx: hx, cy: hy, r: 15, fill: 'rgba(52,211,153,.16)', stroke: '#34d399', 'stroke-width': 2 }, hg);
        svgNode('circle', { cx: hx, cy: hy, r: 6, fill: '#34d399' }, hg);
        svgNode('text', { x: hx, y: hy + 4, 'text-anchor': 'middle', fill: '#04140d', 'font-size': 11, 'font-weight': 800, text: 'H' }, hg);
        svgNode('text', { x: hx + 19, y: hy - 12, fill: '#6ee7b7', 'font-size': 12, 'font-weight': 700,
          text: `起降点 (${fmt(cfg.home.x, 0)}, ${fmt(cfg.home.y, 0)})` }, hg);
      }

      // 轨迹
      if (trail.length > 1) {
        const d = trail.map((p, i) => {
          const [sx, sy] = this.w2s(p.x, p.y);
          return (i === 0 ? 'M' : 'L') + sx.toFixed(1) + ' ' + sy.toFixed(1);
        }).join(' ');
        svgNode('path', { d, fill: 'none', stroke: '#38bdf8', 'stroke-width': 2.2, 'stroke-linejoin': 'round', 'stroke-linecap': 'round', opacity: .85 }, this.layerTrail);
        const last = trail[trail.length - 1];
        const [lx, ly] = this.w2s(last.x, last.y);
        svgNode('circle', { cx: lx, cy: ly, r: 3, fill: '#7dd3fc' }, this.layerTrail);
      }

      // 返航计划航线（当前位置 → 起降点）
      if (opts.routeToHome && cfg.home) {
        const [px, py] = this.w2s(pose.x, pose.y);
        const [hx, hy] = this.w2s(cfg.home.x, cfg.home.y);
        svgNode('line', { x1: px, y1: py, x2: hx, y2: hy, stroke: opts.routeColor || '#fbbf24', 'stroke-width': 1.6, 'stroke-dasharray': '7 6', opacity: .8 }, this.layerRoute);
      }

      // 无人机
      const [dx, dy] = this.w2s(pose.x, pose.y);
      const dg = svgNode('g', { transform: `translate(${dx.toFixed(1)},${dy.toFixed(1)})` }, this.layerDrone);
      svgNode('circle', { r: 16, fill: 'rgba(56,189,248,.18)' }, dg);
      const heading = opts.heading || 0;
      const rotated = svgNode('g', { transform: `rotate(${(-heading).toFixed(1)})` }, dg);
      svgNode('polygon', { points: '13,0 -8,-7 -4,0 -8,7', fill: opts.droneColor || '#e8f0fb', stroke: '#0ea5e9', 'stroke-width': 1.5, 'stroke-linejoin': 'round' }, rotated);
      svgNode('circle', { r: 2.4, fill: '#0ea5e9' }, rotated);
      // 高度标签
      const label = `高度 ${fmt(pose.alt)}m`;
      svgNode('rect', { x: 14, y: -30, width: 92, height: 20, rx: 5, fill: 'rgba(10,20,38,.88)', stroke: '#2c4366' }, dg);
      svgNode('text', { x: 22, y: -16, fill: '#bae6fd', 'font-size': 12, 'font-weight': 700, text: label }, dg);

      // 点选模式下的提示十字（由外部 setPickHandler 时可调用 flash）
      if (this.pickHandler) {
        svgNode('circle', { cx: dx, cy: dy, r: 22, fill: 'none', stroke: '#38bdf8', 'stroke-width': 1, 'stroke-dasharray': '3 3' }, this.layerPick);
      }
    }
  }

  // ---------- 高度尺 ----------
  class DrillAltimeter {
    constructor(svg) {
      this.svg = svg;
      svg.setAttribute('viewBox', '0 0 160 440');
      this.g = svgNode('g', {}, svg);
    }
    render(opts) {
      const cfg = opts.config || {};
      const alt = (opts.alt == null ? 0 : opts.alt);
      const fenceTop = cfg.fence ? cfg.fence.top : 0;
      const cruise = cfg.cruiseAlt || 0;
      const maxAlt = niceMax(Math.max(20, alt * 1.15, cruise * 1.12, fenceTop * 1.12, cfg.maxAlt || 0));
      const W = 160, H = 440, top = 34, bottom = 392;
      const yOf = a => bottom - (Math.min(a, maxAlt) / maxAlt) * (bottom - top);
      this.g.innerHTML = '';
      svgNode('rect', { x: 0, y: 0, width: W, height: H, rx: 12, fill: '#0c1830', stroke: '#2c4366' }, this.g);
      svgNode('text', { x: W / 2, y: 22, 'text-anchor': 'middle', fill: '#9db2d0', 'font-size': 12, 'font-weight': 700, text: '高度尺（虚拟米）' }, this.g);

      // 主尺
      svgNode('line', { x1: 64, y1: top, x2: 64, y2: bottom, stroke: '#45628f', 'stroke-width': 3 }, this.g);
      const step = maxAlt <= 60 ? 10 : maxAlt <= 120 ? 20 : 50;
      for (let a = 0; a <= maxAlt; a += step) {
        const y = yOf(a);
        const major = a % (step * 2) === 0;
        svgNode('line', { x1: major ? 54 : 59, y1: y, x2: 74, y2: y, stroke: '#7d97c0', 'stroke-width': major ? 1.6 : 1 }, this.g);
        svgNode('text', { x: 48, y: y + 4, 'text-anchor': 'end', fill: '#9db2d0', 'font-size': 11, text: String(a) }, this.g);
      }
      svgNode('text', { x: 64, y: bottom + 18, 'text-anchor': 'middle', fill: '#5f7aa3', 'font-size': 11, text: '0m 地面' }, this.g);

      // 围栏顶部线
      if (fenceTop > 0) {
        const y = yOf(fenceTop);
        svgNode('line', { x1: 40, y1: y, x2: 146, y2: y, stroke: '#f87171', 'stroke-width': 2, 'stroke-dasharray': '7 4' }, this.g);
        svgNode('text', { x: 146, y: y - 5, 'text-anchor': 'end', fill: '#fca5a5', 'font-size': 11, 'font-weight': 700, text: `围栏顶 ${fmt(fenceTop)}` }, this.g);
      }
      // 返航/飞行高度线
      if (cruise > 0) {
        const y = yOf(cruise);
        svgNode('line', { x1: 40, y1: y, x2: 146, y2: y, stroke: '#38bdf8', 'stroke-width': 2, opacity: .9 }, this.g);
        svgNode('text', { x: 146, y: y + 15, 'text-anchor': 'end', fill: '#7dd3fc', 'font-size': 11, 'font-weight': 700, text: `飞行/返航 ${fmt(cruise)}` }, this.g);
      }
      // 无人机高度标记
      const y = yOf(alt);
      svgNode('polygon', { points: `74,${y} 92,${y - 8} 92,${y + 8}`, fill: opts.droneColor || '#e8f0fb', stroke: '#0ea5e9', 'stroke-width': 1.5 }, this.g);
      svgNode('rect', { x: 96, y: y - 12, width: 58, height: 22, rx: 6, fill: 'rgba(56,189,248,.18)', stroke: '#38bdf8' }, this.g);
      svgNode('text', { x: 125, y: y + 3, 'text-anchor': 'middle', fill: '#e8f0fb', 'font-size': 12, 'font-weight': 800, text: fmt(alt) + 'm' }, this.g);
    }
  }

  function fmt(v, d) {
    if (v == null || isNaN(v)) return '—';
    return Number(v).toFixed(d == null ? 1 : d);
  }

  global.DrillMap = DrillMap;
  global.DrillAltimeter = DrillAltimeter;
})(window);
