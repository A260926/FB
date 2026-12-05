/*
 * CutLab core —— 切缝 / 留桥教学工具的纯几何与规划库。
 * 不依赖 DOM，同时可在 Node (require) 与浏览器 (window.CutLab) 中使用。
 *
 * 坐标约定：内部一律使用毫米、数学坐标系（y 向上，角度逆时针为正）。
 * SVG 渲染时由视图层做 y 翻转。
 *
 * 线段模型（规范化后）：
 *   line: { kind:'line', a:{x,y}, b:{x,y} }                 有向 a -> b
 *   arc : { kind:'arc', c:{x,y}, r, a0, da }                点(t)=c+r*(cos(a0+da*t), sin(...))
 *          t∈[0,1]，da 为带符号角跨度（正=逆时针，负=顺时针，|da|<=2π）
 */
(function () {
  'use strict';

  const TAU = Math.PI * 2;
  const DEG = Math.PI / 180;
  const EPS = 1e-9;
  const CLOSE_TOL = 1e-3; // mm，闭合容差（教学精度）

  /* ============================ 基础向量 ============================ */

  const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
  const lerp = (a, b, t) => a + (b - a) * t;
  const pt = (p) => ({ x: Number(p.x), y: Number(p.y) });
  const add = (a, b) => ({ x: a.x + b.x, y: a.y + b.y });
  const sub = (a, b) => ({ x: a.x - b.x, y: a.y - b.y });
  const scale = (a, k) => ({ x: a.x * k, y: a.y * k });
  const dot = (a, b) => a.x * b.x + a.y * b.y;
  const cross = (a, b) => a.x * b.y - a.y * b.x;
  const vlen = (a) => Math.hypot(a.x, a.y);
  const dist = (a, b) => Math.hypot(a.x - b.x, a.y - b.y);
  const norm = (a) => {
    const l = Math.hypot(a.x, a.y);
    return l < EPS ? { x: 0, y: 0 } : { x: a.x / l, y: a.y / l };
  };
  /** 把角度归一化到 [0, 2π) */
  function normAngle(a) {
    let x = a % TAU;
    if (x < 0) x += TAU;
    if (x >= TAU - EPS) x = 0;
    return x;
  }
  /** 从角 a 到角 b 的有向最短角差，结果 ∈ (-π, π] */
  function signedAngleDelta(a, b) {
    let d = normAngle(b - a);
    if (d > Math.PI) d -= TAU;
    return d;
  }
  function fmt(n, digits = 3) {
    const v = Math.abs(n) < 5e-10 ? 0 : n;
    return String(Number(v.toFixed(digits)));
  }

  /* ============================ 线段 ============================ */

  /**
   * 把多种作者输入规范化为内部线段形式。
   * 支持：
   *   {kind:'line', a,b}
   *   {kind:'arc', c,r,a0,da}                 （弧度，内部形式）
   *   {kind:'arc', c,r,a0,a1, angleUnit:'deg'}（角度，可选 sweep）
   *   {kind:'arc', a,b,c, sweep:1|-1}        （端点+圆心）
   */
  function normalizeSegment(raw) {
    if (!raw || typeof raw !== 'object') throw new Error('线段不是对象');
    if (raw.kind === 'line') {
      const a = pt(raw.a);
      const b = pt(raw.b);
      if (![a.x, a.y, b.x, b.y].every(Number.isFinite)) throw new Error('直线端点坐标非法');
      if (dist(a, b) < EPS) throw new Error('存在零长度直线段');
      return { kind: 'line', a, b };
    }
    if (raw.kind === 'arc') {
      const c = pt(raw.c);
      const deg = raw.angleUnit === 'deg' || raw.anglesDeg === true;
      let r = raw.r === undefined || raw.r === null ? NaN : Number(raw.r);
      let a0;
      let da;
      if (raw.a0 !== undefined && raw.da !== undefined) {
        a0 = Number(raw.a0) * (deg ? DEG : 1);
        da = Number(raw.da) * (deg ? DEG : 1);
      } else if (raw.a0 !== undefined && raw.a1 !== undefined) {
        a0 = Number(raw.a0) * (deg ? DEG : 1);
        const a1 = Number(raw.a1) * (deg ? DEG : 1);
        const sweep = raw.sweep === undefined ? 1 : Number(raw.sweep);
        if (sweep >= 0) da = normAngle(a1 - a0);
        else da = -normAngle(a0 - a1);
      } else if (raw.a && raw.b && raw.c) {
        const a = pt(raw.a);
        const b = pt(raw.b);
        if (!Number.isFinite(r) || r <= 0) r = dist(a, c);
        a0 = Math.atan2(a.y - c.y, a.x - c.x);
        const a1 = Math.atan2(b.y - c.y, b.x - c.x);
        const sweep = raw.sweep === undefined ? 1 : Number(raw.sweep);
        if (dist(a, b) < CLOSE_TOL) da = sweep >= 0 ? TAU : -TAU; // 整圆
        else if (sweep >= 0) da = normAngle(a1 - a0);
        else da = -normAngle(a0 - a1);
      } else {
        throw new Error('圆弧缺少定义（需要 c/r/a0/da，或 c/r/a0/a1，或 a/b/c）');
      }
      if (![c.x, c.y, r, a0, da].every(Number.isFinite)) throw new Error('圆弧参数包含非数值');
      if (!(r > 0)) throw new Error('圆弧半径必须为正数');
      if (Math.abs(da) < 1e-12) throw new Error('圆弧角跨度为 0');
      return { kind: 'arc', c, r, a0, da };
    }
    throw new Error('未知线段类型: ' + String(raw.kind));
  }

  function segStart(s) {
    return segPoint(s, 0);
  }
  function segEnd(s) {
    return segPoint(s, 1);
  }
  function segPoint(s, t) {
    t = clamp(t, 0, 1);
    if (s.kind === 'line') return { x: lerp(s.a.x, s.b.x, t), y: lerp(s.a.y, s.b.y, t) };
    const th = s.a0 + s.da * t;
    return { x: s.c.x + s.r * Math.cos(th), y: s.c.y + s.r * Math.sin(th) };
  }
  function segLength(s) {
    return s.kind === 'line' ? dist(s.a, s.b) : s.r * Math.abs(s.da);
  }
  /** 单位切向量（沿线段有向） */
  function segTangent(s, t) {
    if (s.kind === 'line') return norm(sub(s.b, s.a));
    const th = s.a0 + s.da * clamp(t, 0, 1);
    const sg = s.da >= 0 ? 1 : -1;
    return { x: -sg * Math.sin(th), y: sg * Math.cos(th) };
  }
  /** 有向行进方向的左侧单位法向（y-up 中为切向逆时针转 90°） */
  function segLeftNormal(s, t) {
    const T = segTangent(s, t);
    return { x: -T.y, y: T.x };
  }

  /** 角度 φ（弧度，任意）落在圆弧有向区间内时返回参数 t，否则 null */
  function arcAngleT(s, phi) {
    const ph = normAngle(phi);
    if (s.da > 0) {
      const u = normAngle(ph - s.a0);
      if (u <= s.da + 1e-7) return clamp(u / s.da, 0, 1);
    } else {
      const u = normAngle(s.a0 - ph);
      if (u <= -s.da + 1e-7) return clamp(u / (-s.da), 0, 1);
    }
    return null;
  }

  /** 点到线段（含圆弧）的最近点 */
  function closestPointOnSegment(s, p) {
    if (s.kind === 'line') {
      const ab = sub(s.b, s.a);
      const L2 = dot(ab, ab) || EPS;
      const t = clamp(dot(sub(p, s.a), ab) / L2, 0, 1);
      const point = segPoint(s, t);
      return { point, t, dist: dist(p, point) };
    }
    let best = { point: segStart(s), t: 0, dist: dist(p, segStart(s)) };
    const e = segEnd(s);
    if (dist(p, e) < best.dist) best = { point: e, t: 1, dist: dist(p, e) };
    const phi = Math.atan2(p.y - s.c.y, p.x - s.c.x);
    const t = arcAngleT(s, phi);
    if (t !== null) {
      const point = segPoint(s, t);
      const d = dist(p, point);
      if (d < best.dist) best = { point, t, dist: d };
    }
    return best;
  }

  /** 把线段细分为折线点（圆弧按角度步长采样；直线只给端点） */
  function sampleSegment(s, degStep) {
    const step = degStep === undefined ? 4 : degStep;
    if (s.kind === 'line') return [pt(s.a), pt(s.b)];
    const n = clamp(Math.ceil(Math.abs(s.da) / (step * DEG)), 4, 240);
    const out = [];
    for (let i = 0; i <= n; i++) out.push(segPoint(s, i / n));
    return out;
  }

  /* ============================ 轮廓 ============================ */

  function normalizeContour(raw) {
    if (!raw || !Array.isArray(raw.segments) || raw.segments.length === 0) {
      throw new Error('轮廓 ' + (raw && raw.id) + ' 缺少 segments');
    }
    return {
      id: String(raw.id || ('c_' + Math.random().toString(36).slice(2, 8))),
      name: raw.name || String(raw.id || '轮廓'),
      segments: raw.segments.map(normalizeSegment),
    };
  }

  /** 精确有向面积（y-up，正=逆时针）；线段贡献 cross(a,b)/2，圆弧含积分 */
  function contourSignedArea(segs) {
    let twice = 0;
    for (const s of segs) {
      if (s.kind === 'line') {
        twice += cross(s.a, s.b);
      } else {
        const p0 = segStart(s);
        const p1 = segEnd(s);
        // ∫ x dy - y dx = r^2*da + cx*r*(sinθ1-sinθ0) + cy*r*(-cosθ1+cosθ0)
        const th0 = s.a0;
        const th1 = s.a0 + s.da;
        twice += s.r * s.r * s.da
          + s.c.x * s.r * (Math.sin(th1) - Math.sin(th0))
          + s.c.y * s.r * (-Math.cos(th1) + Math.cos(th0));
        void p0; void p1;
      }
    }
    return twice / 2;
  }

  function contourPerimeter(segs) {
    return segs.reduce((acc, s) => acc + segLength(s), 0);
  }

  /** 反转轮廓走向（段序反转 + 每段反向），返回新数组 */
  function reverseContour(segs) {
    return segs.slice().reverse().map((s) => {
      if (s.kind === 'line') return { kind: 'line', a: pt(s.b), b: pt(s.a) };
      return { kind: 'arc', c: pt(s.c), r: s.r, a0: s.a0 + s.da, da: -s.da };
    });
  }

  /** 规范化为逆时针（面积>0）；面积近 0 时原样返回 */
  function orientCCW(segs) {
    const a = contourSignedArea(segs);
    if (a < -1e-7) return reverseContour(segs);
    return segs.map((s) => (s.kind === 'line' ? { kind: 'line', a: pt(s.a), b: pt(s.b) } : { kind: 'arc', c: pt(s.c), r: s.r, a0: s.a0, da: s.da }));
  }

  function closureGap(segs) {
    if (segs.length === 0) return Infinity;
    return dist(segEnd(segs[segs.length - 1]), segStart(segs[0]));
  }

  /** 沿轮廓弧长 s（从第 0 段起点计）取点 */
  function pointAtArcLength(segs, s) {
    const L = contourPerimeter(segs);
    let u = ((s % L) + L) % L;
    for (const sgm of segs) {
      const l = segLength(sgm);
      if (u <= l + EPS) return segPoint(sgm, clamp(u / l, 0, 1));
      u -= l;
    }
    return segEnd(segs[segs.length - 1]);
  }

  /** 点到闭合轮廓最近点，返回弧长坐标 s（沿传入段序） */
  function closestPointOnContour(segs, p) {
    let cum = 0;
    let best = null;
    segs.forEach((sgm, i) => {
      const r = closestPointOnSegment(sgm, p);
      const s = cum + r.t * segLength(sgm);
      if (!best || r.dist < best.dist) {
        best = { point: r.point, t: r.t, segIndex: i, s, dist: r.dist };
      }
      cum += segLength(sgm);
    });
    return best;
  }

  /** 轮廓采样为闭合折线顶点（不含重复终点） */
  function sampleContour(segs, degStep) {
    const pts = [];
    segs.forEach((s, i) => {
      const sp = sampleSegment(s, degStep);
      if (i > 0) sp.shift();
      for (const p of sp) pts.push(p);
    });
    if (pts.length > 1 && dist(pts[0], pts[pts.length - 1]) < 1e-6) pts.pop();
    return pts;
  }

  /** 射线法点在闭合折线内（折线按给定顺序闭合） */
  function pointInPolyline(pts, p) {
    let inside = false;
    const n = pts.length;
    for (let i = 0; i < n; i++) {
      const a = pts[i];
      const b = pts[(i + 1) % n];
      if ((a.y > p.y) !== (b.y > p.y)) {
        const xint = a.x + ((p.y - a.y) * (b.x - a.x)) / (b.y - a.y);
        if (xint > p.x + 1e-12) inside = !inside;
      }
    }
    return inside;
  }

  function pointInContour(segs, p, degStep) {
    return pointInPolyline(sampleContour(segs, degStep === undefined ? 5 : degStep), p);
  }

  /* ============================ 折线相交 / 自交 ============================ */

  /** 两线段相交（含端点），返回交点或 null */
  function segmentsIntersect(a, b, c, d) {
    const r = sub(b, a);
    const s = sub(d, c);
    const den = cross(r, s);
    const qp = sub(c, a);
    if (Math.abs(den) < 1e-12) return null;
    const t = cross(qp, s) / den;
    const u = cross(qp, r) / den;
    if (t >= -1e-9 && t <= 1 + 1e-9 && u >= -1e-9 && u <= 1 + 1e-9) {
      return { point: add(a, scale(r, clamp(t, 0, 1))), t, u };
    }
    return null;
  }

  /** 闭合折线自交检查；返回非相邻边的交点列表 */
  function polylineSelfHits(pts) {
    const n = pts.length;
    const hits = [];
    if (n < 4) return hits;
    for (let i = 0; i < n; i++) {
      const a = pts[i];
      const b = pts[(i + 1) % n];
      for (let j = i + 1; j < n; j++) {
        if (j === i + 1) continue; // 相邻边
        if (i === 0 && j === n - 1) continue; // 闭合相邻边
        const c = pts[j];
        const d = pts[(j + 1) % n];
        const hit = segmentsIntersect(a, b, c, d);
        if (hit) hits.push({ i, j, point: hit.point });
      }
    }
    // 合并距离极近的重复交点
    const merged = [];
    for (const h of hits) {
      const ex = merged.find((m) => dist(m.point, h.point) < 1e-4);
      if (!ex) merged.push(h);
    }
    return merged;
  }

  /** 两条闭合折线是否相交，返回首个交点 */
  function polylinesIntersect(ptsA, ptsB) {
    const na = ptsA.length;
    const nb = ptsB.length;
    for (let i = 0; i < na; i++) {
      const a = ptsA[i];
      const b = ptsA[(i + 1) % na];
      for (let j = 0; j < nb; j++) {
        const c = ptsB[j];
        const d = ptsB[(j + 1) % nb];
        const hit = segmentsIntersect(a, b, c, d);
        if (hit) return { point: hit.point, i, j };
      }
    }
    return null;
  }

  /* ============================ 切缝偏移（补偿） ============================ */

  /**
   * 对【已规范化为逆时针】的闭合轮廓做等距补偿。
   * d >= 0 补偿距离；side=+1 沿左侧（CCW 轮廓的内部），side=-1 沿右侧（外部/废料侧）。
   *
   * 构造方式（保证相邻偏移段不在角点处冗余交叉）：
   *  - 直线段的偏移支持线与相邻偏移切线求斜接交点 M，直线段直接裁剪到相邻 M；
   *  - 圆弧段偏移为同心圆弧（半径按走向符号与侧别变化），端点到 M 用切线连接；
   *  - 切向连续（如圆角矩形的线-弧相切）时无需连接；
   *  - 斜接过长（极尖角）回退为斜切弦。
   * 返回 pieces（有序路径段）、采样折线、自交点与退化记录。
   */
  const MITER_LIMIT = 8;
  function computeOffset(segsCCW, d, side) {
    const pieces = [];
    const degenerations = [];
    const joins = [];
    if (!(d > 1e-10)) {
      return {
        pieces: segsCCW.map((s) => (s.kind === 'line' ? { kind: 'line', a: pt(s.a), b: pt(s.b) } : { kind: 'arc', c: pt(s.c), r: s.r, a0: s.a0, da: s.da })),
        samples: sampleContour(segsCCW, 3),
        selfHits: [],
        degenerations: [],
        joins: [],
        ok: true,
      };
    }

    // 每条原段的偏移曲线（自然端点 = 原端点沿该段法向平移 d）
    const off = segsCCW.map((sgm, i) => {
      if (sgm.kind === 'line') {
        const N = segLeftNormal(sgm, 0);
        const sh = scale(N, side * d);
        return { kind: 'line', a: add(sgm.a, sh), b: add(sgm.b, sh) };
      }
      const sgn = sgm.da >= 0 ? 1 : -1;
      const rOff = sgm.r - side * d * sgn;
      if (!(rOff > 1e-6)) {
        degenerations.push({ segIndex: i, kind: 'arc-collapse', r: sgm.r, d, side, rOff, center: pt(sgm.c) });
        return { kind: 'arc', c: pt(sgm.c), r: Math.max(rOff, 1e-6), a0: sgm.a0, da: sgm.da, collapsed: true };
      }
      return { kind: 'arc', c: pt(sgm.c), r: rOff, a0: sgm.a0, da: sgm.da };
    });
    const endPointOf = (p) => (p.kind === 'line' ? p.b : segEnd(p));
    const startPointOf = (p) => (p.kind === 'line' ? p.a : segStart(p));

    // 每个顶点 j（= 第 j 段起点 = 第 j-1 段终点）的连接决策
    for (let j = 0; j < segsCCW.length; j++) {
      const inI = (j - 1 + segsCCW.length) % segsCCW.length;
      const V = segEnd(segsCCW[inI]);
      const A = endPointOf(off[inI]);
      const B = startPointOf(off[j]);
      const tIn = segTangent(segsCCW[inI], 1);
      const tOut = segTangent(segsCCW[j], 0);
      const den = cross(tIn, tOut);
      let type = 'miter';
      let M = null;
      let ratio = Infinity;
      if (dist(A, B) < 1e-7) {
        type = 'none'; // 偏移端点重合（典型：线-弧相切连续）
      } else if (Math.abs(den) > 1e-12) {
        const qp = sub(B, A);
        const u = cross(qp, tOut) / den; // A + u*tIn = M
        const cand = add(A, scale(tIn, u));
        ratio = dist(V, cand) / d;
        if (Number.isFinite(cand.x) && Number.isFinite(cand.y)) M = cand;
        if (!M || ratio > MITER_LIMIT) type = 'bevel';
      } else {
        type = 'bevel'; // 支持线平行但端点不重合
      }
      joins.push({ type, M: M ? pt(M) : null, A: pt(A), B: pt(B), V: pt(V), ratio });
    }

    // 按 段曲线 -> 顶点连接 的顺序装配
    for (let i = 0; i < segsCCW.length; i++) {
      const js = joins[i];
      const je = joins[(i + 1) % segsCCW.length];
      const os = off[i];

      if (os.kind === 'line') {
        // 直线偏移段裁剪到两端的斜接点（非斜接则保留自然偏移端点）
        const S = js.type === 'miter' && js.M ? js.M : os.a;
        const E = je.type === 'miter' && je.M ? je.M : os.b;
        if (dist(S, E) > 1e-9) pieces.push({ kind: 'line', a: pt(S), b: pt(E) });
      } else {
        pieces.push(os); // 圆弧偏移保持同心、同角跨度
      }

      // 顶点 je 处，本段实际终点 -> 下一段实际起点 的连接
      const curEnd = os.kind === 'line'
        ? (je.type === 'miter' && je.M ? je.M : os.b)
        : endPointOf(os);
      const nextOS = off[(i + 1) % segsCCW.length];
      const nextStart = nextOS.kind === 'line'
        ? (je.type === 'miter' && je.M ? je.M : nextOS.a)
        : startPointOf(nextOS);

      if (je.type === 'miter' && je.M) {
        if (dist(curEnd, je.M) > 1e-7) pieces.push({ kind: 'line', a: pt(curEnd), b: pt(je.M), joinRole: 'miter' });
        if (dist(je.M, nextStart) > 1e-7) pieces.push({ kind: 'line', a: pt(je.M), b: pt(nextStart), joinRole: 'miter' });
      } else if (je.type === 'bevel') {
        if (dist(curEnd, nextStart) > 1e-7) pieces.push({ kind: 'line', a: pt(curEnd), b: pt(nextStart), joinRole: 'bevel' });
      } else if (dist(curEnd, nextStart) > 1e-7) {
        pieces.push({ kind: 'line', a: pt(curEnd), b: pt(nextStart), joinRole: 'bridge' });
      }
    }

    const samples = samplePieces(pieces, 3);
    const selfHits = polylineSelfHits(samples);
    return { pieces, samples, selfHits, degenerations, joins: joins.slice(0, segsCCW.length), ok: degenerations.length === 0 && selfHits.length === 0 };
  }

  /** 把任意有序路径段（含连接段）采样为闭合折线顶点 */
  function samplePieces(pieces, degStep) {
    const pts = [];
    pieces.forEach((p, i) => {
      let sp;
      if (p.kind === 'line') sp = [pt(p.a), pt(p.b)];
      else sp = sampleSegment(p, degStep === undefined ? 3 : degStep);
      if (i > 0) sp.shift();
      for (const q of sp) pts.push(q);
    });
    if (pts.length > 1 && dist(pts[0], pts[pts.length - 1]) < 1e-6) pts.pop();
    return pts;
  }

  /** 路径段序列的精确有向面积（支持圆弧连接段） */
  function piecesSignedArea(pieces) {
    let twice = 0;
    for (const s of pieces) {
      if (s.kind === 'line') twice += cross(s.a, s.b);
      else {
        const th0 = s.a0;
        const th1 = s.a0 + s.da;
        twice += s.r * s.r * s.da
          + s.c.x * s.r * (Math.sin(th1) - Math.sin(th0))
          + s.c.y * s.r * (-Math.cos(th1) + Math.cos(th0));
      }
    }
    return twice / 2;
  }

  /** 原线段在参数 t 处按侧别偏移 d 后的点（留桥锚点映射用） */
  function offsetPointAtSegment(sgm, t, d, side) {
    const p = segPoint(sgm, t);
    if (!(d > 1e-10)) return p;
    if (sgm.kind === 'line') {
      const N = segLeftNormal(sgm, t);
      return add(p, scale(N, side * d));
    }
    const sgn = sgm.da >= 0 ? 1 : -1;
    const rOff = sgm.r - side * d * sgn;
    const th = sgm.a0 + sgm.da * t;
    return { x: sgm.c.x + rOff * Math.cos(th), y: sgm.c.y + rOff * Math.sin(th) };
  }

  /* ============================ 闭合折线弧长工具（留桥区间） ============================ */

  /** 闭合折线信息：顶点 P、各边长度、累计起点 start、总长 L */
  function polylineInfo(pts) {
    const N = pts.length;
    const len = [];
    const start = new Array(N);
    let acc = 0;
    for (let i = 0; i < N; i++) {
      const l = dist(pts[i], pts[(i + 1) % N]);
      len.push(l);
      start[i] = acc;
      acc += l;
    }
    return { P: pts, N, len, start, L: acc };
  }

  function pointAtPolylineS(info, s) {
    const { P, N, len, start, L } = info;
    let u = ((s % L) + L) % L;
    for (let i = 0; i < N; i++) {
      if (u <= start[i] + len[i] + 1e-10) {
        const t = len[i] > EPS ? clamp((u - start[i]) / len[i], 0, 1) : 0;
        const a = P[i];
        const b = P[(i + 1) % N];
        return { point: { x: a.x + (b.x - a.x) * t, y: a.y + (b.y - a.y) * t }, edge: i, t };
      }
    }
    return { point: pt(P[0]), edge: 0, t: 0 };
  }

  /** 折线上距 p 最近的点及其弧长坐标 */
  function nearestOnPolyline(info, p) {
    let best = null;
    for (let i = 0; i < info.N; i++) {
      const r = closestPointOnSegment({ kind: 'line', a: info.P[i], b: info.P[(i + 1) % info.N] }, p);
      const s = info.start[i] + r.t * info.len[i];
      if (!best || r.dist < best.dist) best = { point: r.point, s, dist: r.dist, edge: i };
    }
    return best;
  }

  /**
   * 沿闭合折线从弧长 sA 正向走到 sB（sB>sA，长度可跨 0），返回有序点列。
   */
  function runBetween(info, sA, sB) {
    const L = info.L;
    const total = sB - sA;
    if (total <= 1e-9) return [pointAtPolylineS(info, sA).point];
    let s0 = ((sA % L) + L) % L;
    const out = [pointAtPolylineS(info, s0).point];
    let walked = 0;
    let s = s0;
    let guard = 0;
    while (walked < total - 1e-9 && guard++ < info.N + 4) {
      const hit = pointAtPolylineS(info, s);
      const i = hit.edge;
      const edgeEnd = info.start[i] + info.len[i];
      const toEnd = Math.max(0, edgeEnd - s);
      const step = Math.min(toEnd, total - walked);
      if (step <= 1e-10) {
        s = edgeEnd >= L - 1e-10 ? 0 : edgeEnd;
        continue;
      }
      const ns = s + step;
      out.push(pointAtPolylineS(info, ns).point);
      walked += step;
      s = ns;
      if (s >= L - 1e-10) s = 0;
    }
    const end = pointAtPolylineS(info, sB).point;
    const last = out[out.length - 1];
    if (dist(last, end) > 1e-7) out.push(end);
    return out;
  }

  /** 圆周上两个留桥区间是否相撞（区间以中心弧长 + 长度表示，处理跨 0 接缝） */
  function circularIntervalsOverlap(c1, len1, c2, len2, L) {
    if (!(L > 0)) return false;
    if (len1 >= L - 1e-9 || len2 >= L - 1e-9) return true;
    const h1 = len1 / 2;
    const h2 = len2 / 2;
    const a1 = c1 - h1;
    const b1 = c1 + h1;
    for (let k = -1; k <= 1; k++) {
      const a2 = c2 - h2 + k * L;
      const b2 = c2 + h2 + k * L;
      if (Math.max(a1, a2) < Math.min(b1, b2) - 1e-7) return true;
    }
    return false;
  }

  /**
   * 根据留桥（偏移折线上的中心弧长 + 长度）切出：
   *  cutRuns   —— 扣除留桥区间后的切割段（用于刀路/切缝带）
   *  bridgeRuns —— 每个留桥对应的材料段（用于琥珀色桥接渲染）
   */
  function buildRunsForBridges(info, bridges) {
    const L = info.L;
    const blocked = [];
    for (const b of bridges) {
      const a = b.offS - b.len / 2;
      const c = b.offS + b.len / 2;
      for (let k = -1; k <= 1; k++) {
        const ia = a + k * L;
        const ib = c + k * L;
        const lo = Math.max(ia, 0);
        const hi = Math.min(ib, L);
        if (hi - lo > 1e-9) blocked.push([lo, hi]);
      }
    }
    blocked.sort((x, y) => x[0] - y[0]);
    const merged = [];
    for (const iv of blocked) {
      const last = merged[merged.length - 1];
      if (last && iv[0] <= last[1] + 1e-7) last[1] = Math.max(last[1], iv[1]);
      else merged.push([iv[0], iv[1]]);
    }
    const cutRuns = [];
    let cursor = 0;
    for (const [a, b] of merged) {
      if (a - cursor > 1e-7) cutRuns.push(runBetween(info, cursor, a));
      cursor = Math.max(cursor, b);
    }
    if (L - cursor > 1e-7) cutRuns.push(runBetween(info, cursor, L));
    if (cutRuns.length === 0) cutRuns.push(runBetween(info, 0, L));
    const bridgeRuns = bridges.map((b) => runBetween(info, b.offS - b.len / 2, b.offS + b.len / 2));
    return { cutRuns, bridgeRuns, blocked };
  }

  /* ============================ 文档解析 / 层级 / 规划 ============================ */

  /**
   * 解析并规范化文档。兼容公开 fixtures/sample.json 的极简形式：
   *   { kerf, contours:[{ id, bounds:[x0,y0,x1,y1] }] }
   */
  function parseDocument(input) {
    let data = input;
    if (typeof input === 'string') {
      try {
        data = JSON.parse(input);
      } catch (e) {
        throw new Error('JSON 解析失败：' + e.message);
      }
    }
    if (!data || typeof data !== 'object') throw new Error('文档必须是 JSON 对象');
    if (!Array.isArray(data.contours) || data.contours.length === 0) {
      throw new Error('文档需要至少一个 contours 封闭轮廓');
    }
    const contourIds = new Set();
    const contours = data.contours.map((raw, idx) => {
      const cid = String(raw.id || ('c' + (idx + 1)));
      let segsRaw;
      if (Array.isArray(raw.segments)) {
        segsRaw = raw.segments;
      } else if (Array.isArray(raw.bounds) && raw.bounds.length === 4) {
        const [x0, y0, x1, y1] = raw.bounds.map(Number);
        segsRaw = [
          { kind: 'line', a: { x: x0, y: y0 }, b: { x: x1, y: y0 } },
          { kind: 'line', a: { x: x1, y: y0 }, b: { x: x1, y: y1 } },
          { kind: 'line', a: { x: x1, y: y1 }, b: { x: x0, y: y1 } },
          { kind: 'line', a: { x: x0, y: y1 }, b: { x: x0, y: y0 } },
        ];
      } else {
        throw new Error('轮廓 ' + cid + ' 需要 segments 或 bounds');
      }
      let c;
      try {
        c = normalizeContour({ id: raw.id || ('c' + (idx + 1)), name: raw.name, segments: segsRaw });
      } catch (e) {
        throw new Error('轮廓「' + (raw.name || cid) + '」几何非法：' + e.message);
      }
      if (contourIds.has(c.id)) throw new Error('轮廓 id 重复：' + c.id);
      contourIds.add(c.id);
      return c;
    });
    const bridgeIds = new Set();
    const bridges = (data.bridges || []).map((b, i) => {
      const id = String(b.id || ('b' + (i + 1)));
      if (bridgeIds.has(id)) throw new Error('留桥 id 重复：' + id);
      bridgeIds.add(id);
      const len = Number(b.len ?? b.length ?? data.defaultBridgeLength ?? 4);
      return {
        id,
        contourId: String(b.contourId),
        x: Number(b.x),
        y: Number(b.y),
        len: Number.isFinite(len) && len > 0 ? len : Number(data.defaultBridgeLength || 4),
      };
    });
    const rawKerf = Number(data.kerf);
    return {
      units: data.units || 'mm',
      // 保留 0/负值交给 buildPlan 报 kerf-invalid；仅在缺失或非数值时用默认 2
      kerf: Number.isFinite(rawKerf) ? rawKerf : 2,
      defaultBridgeLength: Number(data.defaultBridgeLength) > 0 ? Number(data.defaultBridgeLength) : 4,
      contours,
      bridges,
    };
  }

  /** 计算包含层级树 + 安全切割顺序（深层/孔洞先，承载外边后）+ 全部校验 */
  function buildPlan(inputDoc, opts) {
    opts = opts || {};
    const doc = parseDocument(inputDoc); // 幂等：内部形式可再次规范化
    const kerf = doc.kerf;
    const d = kerf / 2;
    const issues = [];
    let issSeq = 0;
    const addIssue = (o) => {
      const iss = { id: 'iss_' + (++issSeq), severity: 'error', contourIds: [], bridgeIds: [], ...o };
      issues.push(iss);
      return iss;
    };

    const nodes = doc.contours.map((c, idx) => {
      const rawArea = contourSignedArea(c.segments);
      const segs = orientCCW(c.segments);
      const area = contourSignedArea(segs); // >0
      const perimeter = contourPerimeter(segs);
      const node = {
        id: c.id,
        name: c.name,
        index: idx,
        rawSegments: c.segments,
        segs, // 逆时针规范形式
        authoredCCW: rawArea > 0,
        rawArea,
        area,
        perimeter,
        depth: 0,
        role: 'outer',
        parentId: null,
        childIds: [],
        side: -1, // CCW 下偶数层（外边界/内岛）补偿右侧=废料外侧
        d,
        offset: null,
        view: null,
        bridges: [],
        issues: [],
        intersects: [],
      };
      // 几何退化 / 闭合检查
      const gap = closureGap(c.segments);
      if (gap > CLOSE_TOL) {
        const iss = addIssue({
          kind: 'not-closed',
          severity: 'error',
          contourIds: [c.id],
          title: '轮廓未闭合',
          message: `「${c.name}」首尾端点相距 ${fmt(gap, 3)} mm（容差 ${CLOSE_TOL} mm），不能作为封闭刀路。`,
          point: segStart(c.segments[0]),
        });
        node.issues.push(iss.id);
      }
      c.segments.forEach((s, si) => {
        if (segLength(s) < 1e-9) {
          const iss = addIssue({
            kind: 'zero-segment',
            severity: 'error',
            contourIds: [c.id],
            title: '存在零长度段',
            message: `「${c.name}」第 ${si + 1} 段长度为 0，请删除或修改该段。`,
            point: segStart(s),
          });
          node.issues.push(iss.id);
        }
      });
      if (!(Math.abs(rawArea) > 1e-6)) {
        const iss = addIssue({
          kind: 'degenerate-area',
          severity: 'error',
          contourIds: [c.id],
          title: '轮廓面积为 0',
          message: `「${c.name}」的有向面积接近 0，轮廓可能退化为线或点。`,
        });
        node.issues.push(iss.id);
      }
      node.samples = sampleContour(segs, 5);
      return node;
    });
    const byId = {};
    nodes.forEach((n) => { byId[n.id] = n; });

    // 轮廓间相交检查（原始几何）
    for (let i = 0; i < nodes.length; i++) {
      for (let j = i + 1; j < nodes.length; j++) {
        const hit = polylinesIntersect(nodes[i].samples, nodes[j].samples);
        if (hit) {
          nodes[i].intersects.push(nodes[j].id);
          nodes[j].intersects.push(nodes[i].id);
          const iss = addIssue({
            kind: 'contour-intersection',
            severity: 'error',
            contourIds: [nodes[i].id, nodes[j].id],
            title: '轮廓相交',
            message: `「${nodes[i].name}」与「${nodes[j].name}」相交或接触，包含层级无法唯一判定，请回到原始几何分开两个轮廓。`,
            point: hit.point,
          });
          nodes[i].issues.push(iss.id);
          nodes[j].issues.push(iss.id);
        }
      }
    }

    // 包含层级：用轮廓首点对其余轮廓做包含测试，取最小面积包含者为父。
    // 不依赖顺逆时针 —— 方向相反的轮廓先被规范化为 CCW 再判定。
    for (const n of nodes) {
      const testPt = segStart(n.segs[0]);
      const containers = [];
      for (const m of nodes) {
        if (m.id === n.id) continue;
        if (pointInPolyline(m.samples, testPt)) containers.push(m);
      }
      if (containers.length) {
        containers.sort((a, b) => Math.abs(a.area) - Math.abs(b.area));
        const parent = containers[0];
        n.parentId = parent.id;
        parent.childIds.push(n.id);
      }
    }
    // 深度（父链；相交异常时可能无父）
    const depthOf = (n, guard) => {
      if (!n.parentId) return 0;
      if (guard > nodes.length + 1) return 0;
      return 1 + depthOf(byId[n.parentId], guard + 1);
    };
    nodes.forEach((n) => {
      n.depth = depthOf(n, 0);
      n.role = n.depth === 0 ? 'outer' : n.depth === 1 ? 'hole' : 'nested';
      // 偶数层 -> 向 CCW 右侧（几何外部/废料侧）补偿；奇数层孔洞 -> 向左侧（孔内废料）补偿
      n.side = n.depth % 2 === 0 ? -1 : 1;
    });

    // 安全切割顺序：森林后序遍历 —— 每个轮廓的所有子层先切，自身最后。
    const order = [];
    const visit = (id) => {
      const n = byId[id];
      for (const ch of n.childIds) visit(ch);
      order.push(id);
    };
    nodes.filter((n) => !n.parentId).forEach((n) => visit(n.id));
    // 兜底：若有节点因异常未进入顺序
    nodes.forEach((n) => { if (!order.includes(n.id)) order.push(n.id); });

    // 切缝补偿
    if (!(kerf > 0)) {
      addIssue({
        kind: 'kerf-invalid',
        severity: 'error',
        title: '切缝宽度无效',
        message: `切缝宽度必须大于 0（当前 kerf=${doc.kerf}）。`,
      });
    }
    for (const n of nodes) {
      const off = computeOffset(n.segs, d, n.side);
      n.offset = off;
      for (const deg of off.degenerations) {
        const iss = addIssue({
          kind: 'offset-degenerate',
          severity: 'error',
          contourIds: [n.id],
          point: deg.center,
          title: '补偿后几何退化（圆弧翻转/消失）',
          message: `「${n.name}」第 ${deg.segIndex + 1} 段圆弧半径 ${fmt(deg.r)} mm，按${n.side > 0 ? '向孔内' : '向外'}补偿 ${fmt(d)} mm 后半径变为 ${fmt(deg.rOff)} mm，圆弧消失或反向。请减小切缝或加大该圆弧半径。`,
        });
        n.issues.push(iss.id);
      }
      if (off.selfHits.length) {
        const h = off.selfHits[0];
        const iss = addIssue({
          kind: 'offset-self-intersection',
          severity: 'error',
          contourIds: [n.id],
          point: h.point,
          title: '补偿刀路自交（窄槽可能消失）',
          message: `「${n.name}」按切缝 ${fmt(kerf)} mm（补偿量 ${fmt(d)} mm）${n.side > 0 ? '向内' : '向外'}补偿后，刀路在 (${fmt(h.point.x)}, ${fmt(h.point.y)}) 附近自交。常见原因：窄槽/细颈宽度 ≤ 切缝宽度，两侧补偿相交。请回到原始几何加宽槽口或减小切缝。`,
        });
        n.issues.push(iss.id);
      }
      const aOff = piecesSignedArea(off.pieces);
      n.offsetArea = aOff;
      if (d > 0) {
        const areaTol = Math.max(1e-6, Math.abs(n.area) * 1e-7);
        if (Math.abs(aOff) < areaTol) {
          const iss = addIssue({
            kind: 'slot-disappeared',
            severity: 'error',
            contourIds: [n.id],
            title: '窄槽在补偿后消失',
            message: `「${n.name}」补偿后围合面积接近 0（${fmt(aOff)} mm²），窄槽被切缝完全吞掉。需要槽宽大于切缝宽度 ${fmt(kerf)} mm（双侧各补偿 ${fmt(d)} mm）。`,
          });
          n.issues.push(iss.id);
        } else if (aOff < -areaTol) {
          if (n.side > 0) {
            // 孔洞向内部补偿：面积变号意味着两侧补偿线已经交叉越过，窄槽消失
            const iss = addIssue({
              kind: 'slot-disappeared',
              severity: 'error',
              contourIds: [n.id],
              point: off.selfHits[0] ? off.selfHits[0].point : undefined,
              title: '窄槽补偿后消失 / 刀路交叉翻转',
              message: `「${n.name}」是向内补偿的孔洞，切缝 ${fmt(kerf)} mm（每侧补偿 ${fmt(d)} mm）已超过槽宽的一半：补偿刀路围合方向翻转、两侧相交，窄槽在刀路上消失。请回原始几何加宽槽口（应 > ${fmt(kerf)} mm）或减小切缝。`,
            });
            n.issues.push(iss.id);
          } else {
            const iss = addIssue({
              kind: 'offset-flipped',
              severity: 'error',
              contourIds: [n.id],
              title: '补偿后轮廓方向翻转',
              message: `「${n.name}」向外补偿后有向面积变号，偏移轮廓发生交叉，请检查原始几何是否自交或存在过细特征。`,
            });
            n.issues.push(iss.id);
          }
        }
      }
      // 显示用折线 + 留桥切分
      n.view = { info: polylineInfo(off.samples) };
    }

    // 不同轮廓补偿后相互碰撞（薄壁被切缝吃掉）
    for (let i = 0; i < nodes.length; i++) {
      for (let j = i + 1; j < nodes.length; j++) {
        const a = nodes[i];
        const b = nodes[j];
        if (!a.offset || !b.offset) continue;
        const hit = polylinesIntersect(a.offset.samples, b.offset.samples);
        if (hit) {
          const iss = addIssue({
            kind: 'offset-cross-contour',
            severity: 'warning',
            contourIds: [a.id, b.id],
            point: hit.point,
            title: '补偿后轮廓相撞（薄壁风险）',
            message: `「${a.name}」与「${b.name}」的补偿刀路在 (${fmt(hit.point.x)}, ${fmt(hit.point.y)}) 相交，两者间的材料壁厚可能小于切缝，请回原始几何加大间距。`,
          });
          a.issues.push(iss.id);
          b.issues.push(iss.id);
        }
      }
    }

    // 留桥定位（物理位置锚定原始轮廓点，与走刀方向/顺序无关）
    for (const b of doc.bridges) {
      const n = byId[b.contourId];
      if (!n) {
        addIssue({
          kind: 'bridge-orphan',
          severity: 'error',
          bridgeIds: [b.id],
          title: '留桥找不到所属轮廓',
          message: `留桥 ${b.id} 引用了不存在的轮廓 ${b.contourId}。`,
        });
        continue;
      }
      if (!(b.len > 0)) {
        addIssue({ kind: 'bridge-length', severity: 'error', contourIds: [n.id], bridgeIds: [b.id], title: '留桥长度无效', message: `留桥 ${b.id} 长度必须大于 0。` });
      }
      const place = closestPointOnContour(n.segs, { x: b.x, y: b.y });
      const seg = n.segs[place.segIndex];
      const offAnchor = offsetPointAtSegment(seg, place.t, d, n.side);
      const offNear = nearestOnPolyline(n.view.info, offAnchor);
      const bm = {
        id: b.id,
        contourId: n.id,
        x: b.x,
        y: b.y,
        len: b.len,
        place, // 原始（规范 CCW）轮廓上的弧长坐标与点 —— 材料位置的唯一锚
        offAnchor,
        offS: offNear.s,
        collision: false,
      };
      n.bridges.push(bm);
      if (b.len >= n.perimeter - 1e-6) {
        const iss = addIssue({
          kind: 'bridge-too-long',
          severity: 'error',
          contourIds: [n.id],
          bridgeIds: [b.id],
          title: '留桥长度超过轮廓周长',
          message: `「${n.name}」周长仅 ${fmt(n.perimeter)} mm，留桥 ${b.id} 长度 ${fmt(b.len)} mm 过长。`,
        });
        n.issues.push(iss.id);
      }
    }

    // 留桥区间相撞（同一轮廓圆周弧长坐标，跨接缝按圆周处理）
    for (const n of nodes) {
      const bs = n.bridges;
      for (let i = 0; i < bs.length; i++) {
        for (let j = i + 1; j < bs.length; j++) {
          const a = bs[i];
          const b = bs[j];
          if (circularIntervalsOverlap(a.place.s, a.len, b.place.s, b.len, n.perimeter)) {
            a.collision = true;
            b.collision = true;
            const iss = addIssue({
              kind: 'bridge-collision',
              severity: 'error',
              contourIds: [n.id],
              bridgeIds: [a.id, b.id],
              title: '留桥区间相撞',
              message: `「${n.name}」上的留桥 ${a.id} 与 ${b.id} 的沿边区间重叠（弧长位置约 ${fmt(a.place.s)} / ${fmt(b.place.s)} mm，周长 ${fmt(n.perimeter)} mm）。请拖动其中一个或缩短桥长。`,
            });
            n.issues.push(iss.id);
          }
        }
      }
      n.view.runs = buildRunsForBridges(n.view.info, n.bridges);
      n.pathReady = n.issues.every((iid) => {
        const iss = issues.find((x) => x.id === iid);
        return !iss || iss.severity !== 'error';
      }) && n.offset.ok;
    }

    const readyOrder = order.filter((id) => byId[id].pathReady);
    return {
      doc,
      kerf,
      d,
      nodes,
      nodeById: byId,
      order,
      readyOrder,
      issues,
      reversed: !!opts.reversed,
      stats: {
        contourCount: nodes.length,
        bridgeCount: doc.bridges.length,
        errorCount: issues.filter((i) => i.severity === 'error').length,
        warningCount: issues.filter((i) => i.severity === 'warning').length,
      },
    };
  }

  /* ============================ 路径方向反转 / 教学导出 ============================ */

  /** 反转路径段序列（几何集合不变，仅走刀顺序反向） */
  function reversePieces(pieces) {
    return pieces.slice().reverse().map((p) => {
      if (p.kind === 'line') return { kind: 'line', a: pt(p.b), b: pt(p.a) };
      return { kind: 'arc', c: pt(p.c), r: p.r, a0: p.a0 + p.da, da: -p.da };
    });
  }

  /** 生成可序列化的路径指令（教学清单用；不是机器 G 代码） */
  function piecesToCommands(pieces, reversed) {
    const ps = reversed ? reversePieces(pieces) : pieces;
    const cmds = [];
    ps.forEach((p, i) => {
      if (i === 0) cmds.push({ cmd: 'M', x: p.kind === 'line' ? p.a.x : segStart(p).x, y: p.kind === 'line' ? p.a.y : segStart(p).y });
      if (p.kind === 'line') {
        cmds.push({ cmd: 'L', x: p.b.x, y: p.b.y });
      } else {
        const end = segEnd(p);
        cmds.push({
          cmd: 'A',
          cx: p.c.x, cy: p.c.y, r: p.r,
          a0: p.a0, da: p.da,
          sweep: p.da >= 0 ? 1 : 0,
          largeArc: Math.abs(p.da) > Math.PI + 1e-9 ? 1 : 0,
          x: end.x, y: end.y,
        });
      }
    });
    return cmds;
  }

  function buildTeachingPath(plan, opts) {
    opts = opts || {};
    const reversed = !!opts.reversed;
    const steps = plan.order.map((id, idx) => {
      const n = plan.nodeById[id];
      return {
        order: idx + 1,
        contourId: n.id,
        name: n.name,
        role: n.role,
        depth: n.depth,
        authoredDirection: n.authoredCCW ? 'CCW' : 'CW',
        canonicalDirection: 'CCW',
        travelDirection: reversed ? 'reverse' : 'forward',
        compensation: n.side === -1 ? 'to-outside(废料外侧)' : 'to-inside(孔洞内侧)',
        compensationDistance: plan.d,
        perimeter: Number(n.perimeter.toFixed(3)),
        toolPathLength: Number(n.view.info.L.toFixed(3)),
        pathReady: n.pathReady,
        bridges: n.bridges.map((b) => ({
          id: b.id,
          materialAnchor: { x: Number(b.place.point.x.toFixed(3)), y: Number(b.place.point.y.toFixed(3)) },
          arcLengthOnContour: Number(b.place.s.toFixed(3)),
          bridgeLength: b.len,
          toolPathAnchor: { x: Number(b.offAnchor.x.toFixed(3)), y: Number(b.offAnchor.y.toFixed(3)) },
          collision: b.collision,
        })),
        moves: piecesToCommands(n.offset.pieces, reversed),
      };
    });
    return {
      format: 'cutlab-teaching-path/1',
      notice: '仅用于创客教室教学演示与路径讨论；不是机器控制程序，不包含也不应被解释为任何设备指令。',
      units: plan.doc.units || 'mm',
      kerfWidth: plan.kerf,
      compensationDistance: plan.d,
      cuttingOrderRule: '按包含层级后序：最深嵌套轮廓 -> 孔洞 -> 承载它的外边界',
      reversedTravel: reversed,
      generatedAt: new Date().toISOString(),
      steps,
      issues: plan.issues.map((i) => ({ kind: i.kind, severity: i.severity, contourIds: i.contourIds, message: i.message })),
    };
  }

  function buildTeachingText(plan, opts) {
    const tp = buildTeachingPath(plan, opts);
    const lines = [];
    lines.push('CutLab 切缝与留桥 · 教学路径清单（仅教学演示，不控制机器）');
    lines.push('单位: ' + tp.units + ' | 切缝宽度: ' + tp.kerfWidth + ' | 单侧补偿量: ' + tp.compensationDistance);
    lines.push('顺序规则: ' + tp.cuttingOrderRule);
    lines.push('走刀方向: ' + (tp.reversedTravel ? '反向（相对规范 CCW）' : '正向（规范 CCW）'));
    lines.push('');
    for (const s of tp.steps) {
      const roleCN = s.role === 'outer' ? '外边界' : s.role === 'hole' ? '孔洞' : '双层/多层嵌套轮廓';
      lines.push(`[${s.order}] ${s.name}（${roleCN}，层级${s.depth}，作者绘制方向 ${s.authoredDirection}）`);
      lines.push(`    补偿: ${s.compensation}，d=${s.compensationDistance}；刀路周长 ${s.toolPathLength} mm；${s.pathReady ? '校验通过' : '存在错误，见检查面板'}`);
      for (const b of s.bridges) {
        lines.push(`    留桥 ${b.id}: 材料锚点 (${b.materialAnchor.x}, ${b.materialAnchor.y})，沿边弧长 ${b.arcLengthOnContour} mm，桥长 ${b.bridgeLength} mm${b.collision ? '【区间相撞】' : ''}`);
      }
      // 坐标清单（抽稀：直线端点 + 圆弧参数）
      for (const m of s.moves) {
        if (m.cmd === 'M') lines.push(`    M ${fmt(m.x)} ${fmt(m.y)}`);
        else if (m.cmd === 'L') lines.push(`    L ${fmt(m.x)} ${fmt(m.y)}`);
        else lines.push(`    A c=(${fmt(m.cx)},${fmt(m.cy)}) r=${fmt(m.r)} a0=${fmt(m.a0 * 180 / Math.PI, 1)}° da=${fmt(m.da * 180 / Math.PI, 1)}° -> (${fmt(m.x)},${fmt(m.y)})`);
      }
      lines.push('');
    }
    if (tp.issues.length) {
      lines.push('校验问题:');
      for (const i of tp.issues) lines.push(`  - [${i.severity}] ${i.message}`);
    }
    return lines.join('\n');
  }

  /* ============================ SVG 路径字符串（视图层共用） ============================ */

  function svgFmt(n) {
    return fmt(n, 2);
  }

  /** 圆弧片段（不含 M），处理整圆拆两半 */
  function arcFragment(s) {
    const end = segEnd(s);
    const sweep = s.da >= 0 ? 1 : 0;
    if (dist(segStart(s), end) < 1e-7 && Math.abs(s.da) > Math.PI) {
      const mid = segPoint(s, 0.5);
      return `A ${svgFmt(s.r)} ${svgFmt(s.r)} 0 0 ${sweep} ${svgFmt(mid.x)} ${svgFmt(mid.y)} A ${svgFmt(s.r)} ${svgFmt(s.r)} 0 0 ${sweep} ${svgFmt(end.x)} ${svgFmt(end.y)}`;
    }
    const large = Math.abs(s.da) > Math.PI + 1e-9 ? 1 : 0;
    return `A ${svgFmt(s.r)} ${svgFmt(s.r)} 0 ${large} ${sweep} ${svgFmt(end.x)} ${svgFmt(end.y)}`;
  }

  function contourToSvgD(segs) {
    if (!segs.length) return '';
    const p0 = segStart(segs[0]);
    let d = `M ${svgFmt(p0.x)} ${svgFmt(p0.y)}`;
    for (const s of segs) {
      if (s.kind === 'line') {
        const e = segEnd(s);
        d += ` L ${svgFmt(e.x)} ${svgFmt(e.y)}`;
      } else {
        d += ' ' + arcFragment(s);
      }
    }
    return d + ' Z';
  }

  function piecesToSvgD(pieces) {
    if (!pieces.length) return '';
    const first = pieces[0];
    const p0 = first.kind === 'line' ? first.a : segStart(first);
    let d = `M ${svgFmt(p0.x)} ${svgFmt(p0.y)}`;
    for (const p of pieces) {
      if (p.kind === 'line') d += ` L ${svgFmt(p.b.x)} ${svgFmt(p.b.y)}`;
      else d += ' ' + arcFragment(p);
    }
    return d;
  }

  function polylineToSvgD(pts) {
    if (!pts.length) return '';
    let d = `M ${svgFmt(pts[0].x)} ${svgFmt(pts[0].y)}`;
    for (let i = 1; i < pts.length; i++) d += ` L ${svgFmt(pts[i].x)} ${svgFmt(pts[i].y)}`;
    return d;
  }

  /** 文档全部几何的包围盒（世界坐标） */
  function documentBounds(doc, pad) {
    const parsed = parseDocument(doc);
    let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
    const eat = (p) => {
      minX = Math.min(minX, p.x); maxX = Math.max(maxX, p.x);
      minY = Math.min(minY, p.y); maxY = Math.max(maxY, p.y);
    };
    for (const c of parsed.contours) {
      for (const s of c.segments) {
        for (const p of sampleSegment(s, 2)) eat(p);
      }
    }
    if (!Number.isFinite(minX)) return { x: 0, y: 0, w: 100, h: 100 };
    const p = pad || 0;
    return { x: minX - p, y: minY - p, w: maxX - minX + 2 * p, h: maxY - minY + 2 * p, minX, minY, maxX, maxY };
  }

  /* ============================ 内置教学示例 ============================ */

  const L = (x0, y0, x1, y1) => normalizeSegment({ kind: 'line', a: { x: x0, y: y0 }, b: { x: x1, y: y1 } });
  const ADeg = (cx, cy, r, a0, a1) => normalizeSegment({ kind: 'arc', c: { x: cx, y: cy }, r, a0, a1, angleUnit: 'deg', sweep: 1 });
  const circleSeg = (cx, cy, r, ccw) => normalizeSegment({ kind: 'arc', c: { x: cx, y: cy }, r, a0: 0, da: ccw ? TAU : -TAU });

  function roundedRect(id, name, x0, y0, x1, y1, r) {
    return {
      id, name,
      segments: [
        L(x0 + r, y0, x1 - r, y0),
        ADeg(x1 - r, y0 + r, r, -90, 0),
        L(x1, y0 + r, x1, y1 - r),
        ADeg(x1 - r, y1 - r, r, 0, 90),
        L(x1 - r, y1, x0 + r, y1),
        ADeg(x0 + r, y1 - r, r, 90, 180),
        L(x0, y1 - r, x0, y0 + r),
        ADeg(x0 + r, y0 + r, r, 180, 270),
      ],
    };
  }
  function rectContour(id, name, x0, y0, x1, y1, reverse) {
    const c = {
      id, name,
      segments: [L(x0, y0, x1, y0), L(x1, y0, x1, y1), L(x1, y1, x0, y1), L(x0, y1, x0, y0)],
    };
    if (reverse) c.segments = reverseContour(c.segments);
    return c;
  }
  function circleContour(id, name, cx, cy, r, ccw) {
    return { id, name, segments: [circleSeg(cx, cy, r, ccw)] };
  }

  const PRESET_DOUBLE_LAYER = {
    id: 'double-layer',
    label: '双层孔洞（包含层级 + 顺序）',
    description: '外底板 → 大圆孔（作者顺时针绘制）→ 孔内双层圆角方轮廓；含三个层级与多处留桥。',
    doc: {
      kerf: 2.0,
      defaultBridgeLength: 4,
      contours: [
        roundedRect('outer', '外边界 · 底板', 10, 10, 170, 130, 20),
        circleContour('big-hole', '孔洞 · 大圆孔（反向绘制）', 90, 70, 36, false),
        roundedRect('inner-nest', '双层嵌套轮廓 · 圆角方', 72, 52, 108, 88, 8),
      ],
      bridges: [
        { id: 'b-out-1', contourId: 'outer', x: 90, y: 10, len: 6 },
        { id: 'b-out-2', contourId: 'outer', x: 170, y: 70, len: 5 },
        { id: 'b-hole-1', contourId: 'big-hole', x: 90, y: 34, len: 4 },
        { id: 'b-nest-1', contourId: 'inner-nest', x: 90, y: 88, len: 3 },
      ],
    },
  };

  const PRESET_NARROW_SLOT = {
    id: 'narrow-slot',
    label: '窄槽（补偿消失 / 自交告警）',
    description: '切缝 6 mm：宽 4 mm 的窄槽补偿后两侧相交并报出轮廓；宽 10 mm 的槽正常。可改小切缝或拖宽槽口。',
    doc: {
      kerf: 6,
      defaultBridgeLength: 4,
      contours: [
        roundedRect('outer', '外边界 · 板', 0, 0, 150, 100, 10),
        rectContour('slot-thin', '窄槽 · 宽4mm（补偿后消失）', 25, 46, 125, 50, true),
        rectContour('slot-ok', '宽槽 · 宽10mm（正常）', 30, 18, 95, 28, false),
      ],
      bridges: [
        { id: 'b-out', contourId: 'outer', x: 75, y: 0, len: 5 },
        { id: 'b-slot', contourId: 'slot-ok', x: 62.5, y: 28, len: 3 },
      ],
    },
  };

  const PRESET_CROSS_SEAM = {
    id: 'cross-seam',
    label: '跨接缝留桥（接缝处连续材料）',
    description: '在轮廓闭合接缝（s=0）处放置跨缝留桥，区间按圆周处理；反转走刀方向后桥仍在同一材料位置。',
    doc: {
      kerf: 2,
      defaultBridgeLength: 4,
      contours: [
        roundedRect('outer', '外边界 · 圆角板', 0, 0, 140, 90, 14),
        circleContour('hole', '孔洞 · 圆孔（反向绘制）', 70, 45, 20, false),
      ],
      bridges: [
        { id: 'b-seam', contourId: 'outer', x: 14, y: 0, len: 8 },
        { id: 'b-bottom', contourId: 'outer', x: 70, y: 0, len: 5 },
        { id: 'b-right', contourId: 'outer', x: 140, y: 45, len: 5 },
        { id: 'b-top', contourId: 'outer', x: 70, y: 90, len: 4 },
        { id: 'b-hole', contourId: 'hole', x: 70, y: 25, len: 4 },
      ],
    },
  };

  const PRESET_BLANK = {
    id: 'blank',
    label: '空白练习（单圆角板）',
    description: '一个可自由编辑的圆角矩形外边界，自行添加轮廓、圆弧与留桥。',
    doc: {
      kerf: 2,
      defaultBridgeLength: 4,
      contours: [roundedRect('outer', '外边界', 0, 0, 120, 80, 10)],
      bridges: [{ id: 'b1', contourId: 'outer', x: 60, y: 0, len: 4 }],
    },
  };

  const PRESET_SAMPLE = {
    id: 'sample',
    label: '公开样例 fixtures/sample.json（bounds 约定）',
    description: '仓库公开合成输入：100×100 外框 + 20..80 方孔，kerf=0.2，期望顺序 hole → outer。',
    doc: parseDocument({
      id: 'case_b13bae01',
      kerf: 0.2,
      contours: [
        { id: 'outer', bounds: [0, 0, 100, 100] },
        { id: 'hole', bounds: [20, 20, 80, 80] },
      ],
    }),
  };

  const PRESETS = [PRESET_DOUBLE_LAYER, PRESET_NARROW_SLOT, PRESET_CROSS_SEAM, PRESET_BLANK, PRESET_SAMPLE];

  /* ============================ 导出 ============================ */

  const CutLab = {
    VERSION: '1.0.0',
    TAU, DEG, EPS, CLOSE_TOL,
    // math
    clamp, lerp, pt, add, sub, scale, dot, cross, vlen, dist, norm, normAngle, signedAngleDelta, fmt,
    // segments / contours
    normalizeSegment, segStart, segEnd, segPoint, segLength, segTangent, segLeftNormal, arcAngleT,
    closestPointOnSegment, sampleSegment,
    normalizeContour, contourSignedArea, contourPerimeter, reverseContour, orientCCW, closureGap,
    pointAtArcLength, closestPointOnContour, sampleContour, pointInPolyline, pointInContour,
    segmentsIntersect, polylineSelfHits, polylinesIntersect,
    // offset / bridges / plan
    computeOffset, samplePieces, piecesSignedArea, offsetPointAtSegment,
    polylineInfo, pointAtPolylineS, nearestOnPolyline, runBetween, circularIntervalsOverlap, buildRunsForBridges,
    parseDocument, buildPlan, reversePieces, piecesToCommands, buildTeachingPath, buildTeachingText,
    // svg
    contourToSvgD, piecesToSvgD, polylineToSvgD, arcFragment, documentBounds,
    // presets
    PRESETS, PRESET_DOUBLE_LAYER, PRESET_NARROW_SLOT, PRESET_CROSS_SEAM, PRESET_BLANK, PRESET_SAMPLE,
    // helpers for tests / editor
    makeLine: L, makeArcDeg: ADeg, makeCircle: circleSeg, roundedRect, rectContour, circleContour,
  };

  if (typeof module !== 'undefined' && module.exports) module.exports = CutLab;
  if (typeof window !== 'undefined') window.CutLab = CutLab;
  if (typeof globalThis !== 'undefined' && !globalThis.CutLab) globalThis.CutLab = CutLab;
})();
