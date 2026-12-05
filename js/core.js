/*!
 * 帆船社 · 换舷策略板 —— 纯领域核心（不依赖 DOM，可在浏览器与 Node 中共用）
 *
 * 坐标与角度约定（全应用统一）：
 *   - 世界坐标为二维平面，单位米；x 轴向东，y 轴向北。
 *   - 方位角为罗盘角，自正北（+y）顺时针计量，单位度，范围 [0,360)。
 *   - windFromDeg 表示“风的来向”（0° = 正北来风，90° = 正东来风），
 *     与帆船/气象界常用的风向约定一致；禁航锥以风的来向为中心。
 *   - 相对风角 signedRel = wrapDeg(heading - windFromDeg)，取值 (-180,180]；
 *     其绝对值即 TWA：0° 正对风（迎风），90° 横风，180° 顺风。
 *   - 左右舷共用同一条极坐标表（关于相对风角 0° 对称）。
 */
(function (root, factory) {
  const api = factory();
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  if (root) root.TackCore = api;
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  const DEG = Math.PI / 180;
  const RAD = 180 / Math.PI;

  /** 角度归一化到 (-180, 180]：用于跨 0°/360° 的相对风角计算。 */
  function wrapDeg(a) {
    let r = ((a % 360) + 360) % 360; // [0,360)
    if (r > 180) r -= 360;
    return r; // 180 保持 +180
  }

  /** 角度归一化到 [0,360)。 */
  function norm360(a) {
    return ((a % 360) + 360) % 360;
  }

  function clamp(v, lo, hi) {
    return v < lo ? lo : v > hi ? hi : v;
  }

  function round(v, digits) {
    if (typeof v !== 'number' || !Number.isFinite(v)) return v;
    const f = Math.pow(10, digits || 0);
    return Math.round(v * f) / f;
  }

  function clone(obj) {
    if (obj === undefined) return undefined;
    return JSON.parse(JSON.stringify(obj));
  }

  function dist(a, b) {
    return Math.hypot(b.x - a.x, b.y - a.y);
  }

  /** 罗盘方位角（自正北顺时针）。两点重合时返回 null。 */
  function bearing(from, to) {
    const dx = to.x - from.x;
    const dy = to.y - from.y;
    if (Math.hypot(dx, dy) < 1e-12) return null;
    return norm360(Math.atan2(dx, dy) * RAD);
  }

  /** 相对风角（带符号，已跨零归一化）。 */
  function signedRelativeAngle(headingDeg, windFromDeg) {
    return wrapDeg(headingDeg - windFromDeg);
  }

  /** 罗盘方位对应的单位向量：θ=0 指向北(+y)，θ=90 指向东(+x)。 */
  function headingVector(thetaDeg) {
    const t = thetaDeg * DEG;
    return { x: Math.sin(t), y: Math.cos(t) };
  }

  /** 八方位中文名。 */
  function compassLabel(deg) {
    const names = ['北', '东北', '东', '东南', '南', '西南', '西', '西北'];
    return names[Math.round(norm360(deg) / 45) % 8];
  }

  /** 秒 -> m:ss（四舍五入到秒；null/非有限 -> '—'）。 */
  function formatClock(sec) {
    if (sec == null || !Number.isFinite(sec)) return '—';
    let s = Math.max(0, Math.round(sec));
    const m = Math.floor(s / 60);
    s -= m * 60;
    return m + ':' + String(s).padStart(2, '0');
  }

  /** 秒 -> “X分Y秒”。 */
  function formatDurationCN(sec) {
    if (sec == null || !Number.isFinite(sec)) return '不可估算';
    const s = Math.round(sec);
    const m = Math.floor(s / 60);
    return m > 0 ? m + ' 分 ' + (s % 60) + ' 秒' : s + ' 秒';
  }

  // ---------------------------------------------------------------------------
  // 极坐标船速表
  // ---------------------------------------------------------------------------

  /**
   * 把学员编辑的表归一化为按角度升序、角度唯一的行。
   * 接受 [{angleDeg,speedMs}] 或 [[angle,speed], ...]。
   */
  function normalizeTable(table) {
    if (!Array.isArray(table)) return [];
    const rows = table
      .map((r) => ({
        angleDeg: Number(Array.isArray(r) ? r[0] : r.angleDeg),
        speedMs: Number(Array.isArray(r) ? r[1] : r.speedMs)
      }))
      .filter((r) => Number.isFinite(r.angleDeg) && Number.isFinite(r.speedMs));
    rows.sort((a, b) => a.angleDeg - b.angleDeg);
    const out = [];
    for (const r of rows) {
      const last = out[out.length - 1];
      if (last && last.angleDeg === r.angleDeg) {
        // 同角度重复行：后者覆盖
        out[out.length - 1] = r;
      } else {
        out.push(r);
      }
    }
    return out;
  }

  /**
   * 按相对风角绝对值查船速：相邻表行之间线性插值。
   * 角度落在表范围外时钳到端点速度并在 source 中标记 clamp-*。
   * 返回 { speedMs, source, fraction?, between? }。
   */
  function speedAt(absAngleDeg, table) {
    const t = normalizeTable(table);
    const a = clamp(Number(absAngleDeg) || 0, 0, 180);
    if (t.length === 0) return { speedMs: 0, source: 'empty-table' };
    if (t.length === 1) return { speedMs: t[0].speedMs, source: 'single-row' };

    if (a <= t[0].angleDeg) {
      return {
        speedMs: t[0].speedMs,
        source: a === t[0].angleDeg ? 'table' : 'clamp-low',
        row: t[0]
      };
    }
    for (let i = 0; i < t.length - 1; i++) {
      const a0 = t[i].angleDeg;
      const a1 = t[i + 1].angleDeg;
      if (a >= a0 && a <= a1) {
        if (a === a0) return { speedMs: t[i].speedMs, source: 'table', row: t[i] };
        const f = (a - a0) / (a1 - a0);
        return {
          speedMs: t[i].speedMs + f * (t[i + 1].speedMs - t[i].speedMs),
          source: 'interp',
          fraction: f,
          between: [t[i], t[i + 1]]
        };
      }
    }
    const last = t[t.length - 1];
    return { speedMs: last.speedMs, source: 'clamp-high', row: last };
  }

  /**
   * 用极坐标表挑选最佳迎风近舷角 β*：
   * 最大化“朝风来向的速度分量” VMG_up = v(β)·cos β（β 取禁航边界之外）。
   * 同时扫描表行与 0.25° 细网格，保证线性段内极值也能找到。
   */
  function bestTackAngle(table, noGoHalfAngleDeg) {
    const t = normalizeTable(table);
    const noGo = Number(noGoHalfAngleDeg) || 40;
    const candidates = [];
    for (const row of t) {
      if (row.angleDeg >= noGo - 1e-9 && row.angleDeg <= 180) candidates.push(row.angleDeg);
    }
    for (let a = noGo; a <= 179.999; a += 0.25) candidates.push(a);

    let best = null;
    for (const a of candidates) {
      const v = speedAt(a, t).speedMs;
      const vmg = v * Math.cos(a * DEG);
      if (!best || vmg > best.vmg + 1e-12) best = { angleDeg: a, vmg, speedMs: v };
    }
    return best ? round(best.angleDeg, 2) : noGo;
  }

  // ---------------------------------------------------------------------------
  // 几何：线段相交与岸界分类
  // ---------------------------------------------------------------------------

  function cross2(ax, ay, bx, by) {
    return ax * by - ay * bx;
  }

  function approxPoint(p, q, eps) {
    return Math.hypot(p.x - q.x, p.y - q.y) <= (eps || 1e-6);
  }

  /**
   * 两条线段 p1p2 与 p3p4 的相交判定。
   * 返回：
   *   { type:'none' }
   *   { type:'point', point, t, u }                 单点相交（t/u 为各自参数）
   *   { type:'overlap', t0, t1, points:[...] }       共线重叠
   * 数值容差按线段尺度缩放，兼顾整数精确相切与浮点误差。
   */
  function segmentIntersection(p1, p2, p3, p4) {
    const d1x = p2.x - p1.x;
    const d1y = p2.y - p1.y;
    const d2x = p4.x - p3.x;
    const d2y = p4.y - p3.y;
    const scale = Math.max(1, Math.hypot(d1x, d1y), Math.hypot(d2x, d2y));
    const den = cross2(d1x, d1y, d2x, d2y);
    const geoEps = 1e-10 * scale;
    const paramEps = 1e-9;

    if (Math.abs(den) > geoEps) {
      const qx = p3.x - p1.x;
      const qy = p3.y - p1.y;
      const t = cross2(qx, qy, d2x, d2y) / den;
      const u = cross2(qx, qy, d1x, d1y) / den;
      if (t >= -paramEps && t <= 1 + paramEps && u >= -paramEps && u <= 1 + paramEps) {
        const tc = clamp(t, 0, 1);
        const uc = clamp(u, 0, 1);
        return {
          type: 'point',
          t: tc,
          u: uc,
          point: { x: p1.x + tc * d1x, y: p1.y + tc * d1y }
        };
      }
      return { type: 'none' };
    }

    // 平行：先判是否共线
    if (Math.abs(cross2(p3.x - p1.x, p3.y - p1.y, d1x, d1y)) > geoEps) {
      return { type: 'none' };
    }
    const l2 = d1x * d1x + d1y * d1y;
    if (l2 < 1e-18) {
      // p1==p2 的退化线段
      return approxPoint(p1, p3, 1e-6) || approxPoint(p1, p4, 1e-6)
        ? { type: 'point', t: 0, u: 0, point: { ...p1 } }
        : { type: 'none' };
    }
    const proj = (p) => ((p.x - p1.x) * d1x + (p.y - p1.y) * d1y) / l2;
    const t3 = proj(p3);
    const t4 = proj(p4);
    const lo = Math.max(0, Math.min(t3, t4));
    const hi = Math.min(1, Math.max(t3, t4));
    if (hi < lo - paramEps) return { type: 'none' };
    if (hi - lo <= paramEps) {
      const t = (lo + hi) / 2;
      return { type: 'point', t, u: null, point: { x: p1.x + t * d1x, y: p1.y + t * d1y }, collinearTouch: true };
    }
    const mk = (t) => ({ x: p1.x + t * d1x, y: p1.y + t * d1y });
    return { type: 'overlap', t0: lo, t1: hi, points: [mk(lo), mk(hi)] };
  }

  /**
   * 航段 A→B 与岸界线段 shore.A—shore.B 的关系分类。
   * relation:
   *   'clear'             不接触
   *   'graze-endpoint'    仅在岸界端点接触（擦端点/相切，合法但给警告）
   *   'crossing'          穿入岸界线段内部（真正穿越，非法）
   *   'overlap'           与岸界共线重叠（沿岸界行驶，非法）
   */
  function classifyShoreContact(A, B, shore) {
    const SA = shore.A;
    const SB = shore.B;
    const hit = segmentIntersection(A, B, SA, SB);
    if (hit.type === 'none') return { relation: 'clear' };

    if (hit.type === 'overlap') {
      return {
        relation: 'overlap',
        point: hit.points[0],
        points: hit.points,
        detail: '航段与岸界线段共线重叠'
      };
    }

    const P = hit.point;
    const atA = approxPoint(P, SA, 1e-5) || Math.abs(hit.u - 0) < 1e-7;
    const atB = approxPoint(P, SB, 1e-5) || Math.abs(hit.u - 1) < 1e-7;

    if (atA || atB) {
      const endpoint = atA ? 'A' : 'B';
      return {
        relation: 'graze-endpoint',
        endpoint,
        point: P,
        detail: '航段恰好擦过岸界端点 ' + endpoint + '（几何相切，允许但应留安全余量）'
      };
    }
    return {
      relation: 'crossing',
      point: P,
      detail: '航段穿过岸界线段内部（真正穿越岸界）'
    };
  }

  // ---------------------------------------------------------------------------
  // 方案评估
  // ---------------------------------------------------------------------------

  const DEFAULT_TABLE = [
    { angleDeg: 0, speedMs: 0.0 },
    { angleDeg: 20, speedMs: 0.5 },
    { angleDeg: 40, speedMs: 2.4 },
    { angleDeg: 50, speedMs: 3.1 },
    { angleDeg: 60, speedMs: 3.6 },
    { angleDeg: 75, speedMs: 3.9 },
    { angleDeg: 90, speedMs: 4.0 },
    { angleDeg: 120, speedMs: 3.7 },
    { angleDeg: 150, speedMs: 3.2 },
    { angleDeg: 180, speedMs: 2.8 }
  ];

  const DEFAULT_SCENE = {
    S: { x: 150, y: 180 },
    T: { x: 260, y: 760 },
    shore: { A: { x: 620, y: 260 }, B: { x: 620, y: 600 } }
  };

  const DEFAULT_PARAMS = {
    windFromDeg: 0,
    noGoHalfAngleDeg: 40,
    tackPenaltySeconds: 8,
    table: DEFAULT_TABLE
  };

  /**
   * 评估单个航段（供测试与 UI 共用）。
   * 返回航向/相对角/插值船速/用时/禁航与岸界判定。
   */
  function evaluateLeg(A, B, params, shore) {
    const noGo = Number(params.noGoHalfAngleDeg);
    const hdg = bearing(A, B);
    const len = dist(A, B);
    const signed = hdg == null ? null : signedRelativeAngle(hdg, Number(params.windFromDeg) || 0);
    const abs = signed == null ? null : Math.abs(signed);
    const sp = abs == null ? { speedMs: 0, source: 'zero-length' } : speedAt(abs, params.table);
    const speed = sp.speedMs;

    const reasons = [];
    if (len < 1e-9) reasons.push('zero-length-segment：航段长度为 0');
    if (abs != null && abs < noGo - 1e-7) {
      reasons.push('in-no-go-zone：相对风角 ' + round(abs, 2) + '° 在 ±' + noGo + '° 禁航区内，不可直航');
    } else if (abs != null && Math.abs(abs - noGo) <= 1e-6) {
      reasons.push('at-no-go-boundary：相对风角恰为 ' + noGo + '°，按临界可航处理');
    }
    if (speed <= 1e-9) reasons.push('zero-speed：极坐标表在该相对风角下船速为 0，无法完成航段');

    let timeSec = null;
    if (len > 1e-9 && speed > 1e-9) timeSec = len / speed;

    const shoreContact = shore ? classifyShoreContact(A, B, shore) : { relation: 'clear' };
    if (shoreContact.relation === 'crossing') reasons.push('shore-crossing：' + shoreContact.detail);
    if (shoreContact.relation === 'overlap') reasons.push('shore-overlap：' + shoreContact.detail);

    const windLegal = !(abs != null && abs < noGo - 1e-7) && speed > 1e-9 && len > 1e-9;
    const shoreLegal = shoreContact.relation !== 'crossing' && shoreContact.relation !== 'overlap';
    const legal = windLegal && shoreLegal;

    return {
      lengthM: len,
      headingDeg: hdg == null ? null : norm360(hdg),
      signedRelDeg: signed,
      relAngleDeg: abs,
      tackSide: signed == null ? 'none' : signed > 1e-9 ? 'port' : signed < -1e-9 ? 'starboard' : 'axis',
      inNoGo: abs != null && abs < noGo - 1e-7,
      atBoundary: abs != null && Math.abs(abs - noGo) <= 1e-6,
      speedMs: speed,
      speedSource: sp.source,
      speedBetween: sp.between || null,
      speedFraction: sp.fraction ?? null,
      timeSec,
      shore: shoreContact,
      legal,
      reasons
    };
  }

  /**
   * 评估整条折线方案。
   * plan = { tacks: [{x,y}, ...] }；完整折线为 [scene.S, ...tacks, scene.T]。
   * 每个内部换舷点计一次固定换舷损失（课堂约定：拖动的点即换舷点）。
   */
  function evaluatePlan(plan, scene, params) {
    const tacks = Array.isArray(plan.tacks) ? plan.tacks : [];
    const points = [scene.S, ...tacks, scene.T];
    const legs = [];
    const problems = [];
    const warnings = [];
    let sailTimeSec = 0;
    let totalDistanceM = 0;
    let finiteSailTime = true;

    for (let i = 0; i < points.length - 1; i++) {
      const A = points[i];
      const B = points[i + 1];
      const leg = evaluateLeg(A, B, params, scene.shore);
      leg.index = i;
      leg.from = { x: A.x, y: A.y };
      leg.to = { x: B.x, y: B.y };
      legs.push(leg);

      totalDistanceM += leg.lengthM;
      if (leg.timeSec != null) sailTimeSec += leg.timeSec;
      else finiteSailTime = false;

      for (const r of leg.reasons) {
        // 边界提示不算硬问题
        if (r.indexOf('at-no-go-boundary') === 0) warnings.push('第 ' + (i + 1) + ' 段：' + r);
        else problems.push('第 ' + (i + 1) + ' 段：' + r);
      }
      if (leg.shore.relation === 'graze-endpoint') {
        warnings.push('第 ' + (i + 1) + ' 段：' + leg.shore.detail);
      }
    }

    const tackCount = Math.max(0, points.length - 2);
    const tackPenalty = Number(params.tackPenaltySeconds) || 0;
    const tackLossSec = tackCount * tackPenalty;
    const valid = legs.length > 0 && legs.every((l) => l.legal);
    // 含失效段时仍给出“按表估算”的临时时间（仅当所有段速度可算），正式预计时间置 null。
    const provisionalTimeSec = finiteSailTime ? sailTimeSec + tackLossSec : null;
    const totalTimeSec = valid ? sailTimeSec + tackLossSec : null;

    return {
      valid,
      points,
      legs,
      tackCount,
      tackPenaltySeconds: tackPenalty,
      tackLossSec,
      sailTimeSec: finiteSailTime ? sailTimeSec : null,
      totalDistanceM,
      provisionalTimeSec,
      totalTimeSec,
      problems,
      warnings
    };
  }

  // ---------------------------------------------------------------------------
  // 合法候选生成（风变后重算）
  // ---------------------------------------------------------------------------

  /**
   * 对称双段换舷折线的换舷点。
   * 第一段航向 h1 = windFrom + order*β，第二段 h2 = windFrom - order*β，
   * 解 S + a·u(h1) + b·u(h2) = T；a,b 均为正才返回点。
   * order=+1：首段相对风角为正（左舷受风先）；order=-1 反之。
   */
  function symmetricTackPoint(S, T, windFromDeg, betaDeg, order) {
    const h1 = windFromDeg + order * betaDeg;
    const h2 = windFromDeg - order * betaDeg;
    const u1 = headingVector(h1);
    const u2 = headingVector(h2);
    const D = { x: T.x - S.x, y: T.y - S.y };
    const det = cross2(u1.x, u1.y, u2.x, u2.y); // = sin(h1-h2)
    if (Math.abs(det) < 1e-9) return null;
    const a = cross2(D.x, D.y, u2.x, u2.y) / det;
    const b = cross2(u1.x, u1.y, D.x, D.y) / det;
    if (!(a > 1e-6 && b > 1e-6)) return null;
    return { x: S.x + a * u1.x, y: S.y + a * u1.y, legLengthA: a, legLengthB: b };
  }

  /**
   * 生成候选折线集合：
   *   - 直航（若几何与风向都合法）
   *   - 两条对称最佳舷角双段换舷（左舷先 / 右舷先）
   *   - 两条绕岸界端点 A/B 的折线（端点接触按擦端点处理）
   * 仅把评估合法的候选放入 candidates（按预计时间升序），其余进入 rejected 并附原因。
   */
  function generateCandidates(scene, params) {
    const table = normalizeTable(params.table);
    const beta = bestTackAngle(table, params.noGoHalfAngleDeg);
    const candidates = [];
    const rejected = [];

    const consider = (c) => {
      c.evaluation = evaluatePlan({ tacks: c.tacks }, scene, params);
      if (c.evaluation.valid) candidates.push(c);
      else rejected.push(c);
    };

    consider({
      id: 'direct',
      kind: 'direct',
      name: '直航折线 S→T（无换舷）',
      tacks: [],
      meta: {}
    });

    for (const order of [1, -1]) {
      const P = symmetricTackPoint(scene.S, scene.T, Number(params.windFromDeg) || 0, beta, order);
      if (!P) continue;
      const sideName = order > 0 ? '左舷先' : '右舷先';
      consider({
        id: 'sym-' + (order > 0 ? 'port' : 'star') + '-' + beta.toFixed(2),
        kind: 'symmetric',
        order,
        betaDeg: beta,
        name: '对称近舷折线 · ' + sideName + '（最佳舷角 ' + beta + '°）',
        tacks: [{ x: P.x, y: P.y }],
        meta: { legLengthA: round(P.legLengthA, 2), legLengthB: round(P.legLengthB, 2) }
      });
    }

    for (const ep of ['A', 'B']) {
      const E = scene.shore[ep];
      consider({
        id: 'endpoint-' + ep,
        kind: 'endpoint',
        endpoint: ep,
        name: '绕岸界端点 ' + ep + '（擦端点通行）',
        tacks: [{ x: E.x, y: E.y }],
        meta: { endpoint: ep }
      });
    }

    candidates.sort((a, b) => a.evaluation.totalTimeSec - b.evaluation.totalTimeSec);
    candidates.forEach((c, i) => {
      c.rank = i + 1;
    });
    return { candidates, rejected, bestTackAngleDeg: beta };
  }

  // ---------------------------------------------------------------------------
  // 手绘路线抽稀（Douglas–Peucker）
  // ---------------------------------------------------------------------------

  function perpDistance(p, a, b) {
    const dx = b.x - a.x;
    const dy = b.y - a.y;
    const l2 = dx * dx + dy * dy;
    if (l2 < 1e-18) return dist(p, a);
    const t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / l2;
    const q = { x: a.x + t * dx, y: a.y + t * dy };
    return dist(p, q);
  }

  /** 手绘点列抽稀，保留显著拐点；返回新数组。 */
  function simplifyPoints(points, tolerance) {
    if (!Array.isArray(points) || points.length < 3) return (points || []).map((p) => ({ ...p }));
    const tol = tolerance == null ? 20 : tolerance;
    const keep = new Array(points.length).fill(false);
    keep[0] = true;
    keep[points.length - 1] = true;
    const stack = [[0, points.length - 1]];
    while (stack.length) {
      const [s, e] = stack.pop();
      let maxD = -1;
      let idx = -1;
      for (let i = s + 1; i < e; i++) {
        const d = perpDistance(points[i], points[s], points[e]);
        if (d > maxD) {
          maxD = d;
          idx = i;
        }
      }
      if (maxD > tol && idx > 0) {
        keep[idx] = true;
        stack.push([s, idx], [idx, e]);
      }
    }
    return points.filter((_, i) => keep[i]).map((p) => ({ x: round(p.x, 1), y: round(p.y, 1) }));
  }

  // ---------------------------------------------------------------------------
  // 计算依据（保存 / 导出）
  // ---------------------------------------------------------------------------

  function buildPlanBasis(input) {
    const slot = input.slot;
    const plan = input.plan || { tacks: [] };
    const scene = input.scene;
    const params = input.params;
    const ev = input.evaluation || evaluatePlan(plan, scene, params);
    return {
      schema: 'tack-board/plan-basis@1',
      slot: slot || null,
      name: input.name || plan.name || slot || '未命名方案',
      exportedAt: new Date().toISOString(),
      conventions: {
        coordinate: '二维平面，单位米；x 向东、y 向北（课堂推演，无真实地理投影）',
        angle: '罗盘方位角，自正北顺时针，单位度；windFromDeg 为风的来向',
        relativeWindAngle: 'signedRel = wrapDeg(heading - windFromDeg)，查表使用 |signedRel|',
        noGoRule: '|相对风角| < noGoHalfAngleDeg（默认40°）为禁航区内部；恰等于边界按临界可航并提示',
        speedRule: '极坐标表按相对风角在线性区间插值；左右舷使用同一张表',
        tackRule: '每个内部换舷点计一次固定换舷损失 tackPenaltySeconds（默认8秒）',
        shoreRule:
          '航段与岸界线段内部相交或共线重叠 => 穿越/占用岸界（非法）；仅在岸界端点接触 => 擦端点（允许，警告）'
      },
      environment: {
        windFromDeg: params.windFromDeg,
        windDirectionCN: compassLabel(params.windFromDeg),
        noGoHalfAngleDeg: params.noGoHalfAngleDeg,
        tackPenaltySeconds: params.tackPenaltySeconds
      },
      polarTable: normalizeTable(params.table).map((r) => ({ angleDeg: r.angleDeg, speedMs: r.speedMs })),
      scene: clone(scene),
      route: {
        start: { ...scene.S },
        tacks: (plan.tacks || []).map((p) => ({ x: round(p.x, 2), y: round(p.y, 2) })),
        target: { ...scene.T }
      },
      result: {
        valid: ev.valid,
        totalDistanceM: round(ev.totalDistanceM, 2),
        sailTimeSec: ev.sailTimeSec == null ? null : round(ev.sailTimeSec, 2),
        tackCount: ev.tackCount,
        tackLossSec: round(ev.tackLossSec, 2),
        totalTimeSec: ev.totalTimeSec == null ? null : round(ev.totalTimeSec, 2),
        totalTimeText: formatClock(ev.totalTimeSec),
        provisionalTotalTimeSec: ev.provisionalTimeSec == null ? null : round(ev.provisionalTimeSec, 2),
        problems: ev.problems,
        warnings: ev.warnings
      },
      legs: ev.legs.map((l) => ({
        index: l.index + 1,
        from: { x: round(l.from.x, 2), y: round(l.from.y, 2) },
        to: { x: round(l.to.x, 2), y: round(l.to.y, 2) },
        lengthM: round(l.lengthM, 2),
        headingDeg: l.headingDeg == null ? null : round(l.headingDeg, 2),
        signedRelativeDeg: l.signedRelDeg == null ? null : round(l.signedRelDeg, 2),
        relativeWindDeg: l.relAngleDeg == null ? null : round(l.relAngleDeg, 2),
        tackSide: l.tackSide === 'port' ? '左舷受风' : l.tackSide === 'starboard' ? '右舷受风' : '—',
        legal: l.legal,
        speedMs: round(l.speedMs, 3),
        speedSource: l.speedSource,
        timeSec: l.timeSec == null ? null : round(l.timeSec, 2),
        shoreRelation: l.shore.relation,
        shoreDetail: l.shore.detail || null,
        reasons: l.reasons
      }))
    };
  }

  /** 两个方案的对照依据（保存两个方案时使用）。 */
  function buildComparisonBasis(input) {
    const { state, evA, evB } = input;
    const a = buildPlanBasis({ slot: 'A', name: state.plans.A.name, plan: state.plans.A, scene: state.scene, params: state, evaluation: evA });
    const b = buildPlanBasis({ slot: 'B', name: state.plans.B.name, plan: state.plans.B, scene: state.scene, params: state, evaluation: evB });
    let verdict = '至少一个方案含失效航段，暂不给出时间胜负';
    if (evA.valid && evB.valid) {
      const d = evA.totalTimeSec - evB.totalTimeSec;
      if (Math.abs(d) < 1e-9) verdict = '两方案预计时间相同';
      else if (d < 0) verdict = '方案 A 比方案 B 快 ' + formatDurationCN(-d);
      else verdict = '方案 B 比方案 A 快 ' + formatDurationCN(d);
    }
    return {
      schema: 'tack-board/comparison-basis@1',
      exportedAt: new Date().toISOString(),
      title: '帆船社换舷策略板 · A/B 两方案计算依据',
      verdict,
      environment: a.environment,
      polarTable: a.polarTable,
      scene: a.scene,
      plans: { A: a, B: b }
    };
  }

  /** 把对照依据渲染成可读 Markdown 报告（导出/存档展示用）。 */
  function renderComparisonMarkdown(cmp) {
    const lines = [];
    lines.push('# 帆船社换舷策略板 · A/B 方案对照与计算依据');
    lines.push('');
    lines.push('导出时间：' + cmp.exportedAt);
    lines.push('');
    lines.push('**结论：' + cmp.verdict + '**');
    lines.push('');
    lines.push('## 共同输入');
    lines.push('');
    lines.push('- 风向（来向）：' + cmp.environment.windFromDeg + '°（' + cmp.environment.windDirectionCN + '）');
    lines.push('- 禁航半角：±' + cmp.environment.noGoHalfAngleDeg + '°（严格小于判禁航，等于边界按临界可航）');
    lines.push('- 每次换舷固定损失：' + cmp.environment.tackPenaltySeconds + ' 秒');
    lines.push('- 坐标单位：米；船速单位：m/s；时间单位：秒');
    lines.push('');
    lines.push('| 相对风角° | 0 | 20 | 40 | 50 | 60 | 75 | 90 | 120 | 150 | 180 |');
    lines.push('|---|---|---|---|---|---|---|---|---|---|---|');
    const rowMap = new Map(cmp.polarTable.map((r) => [r.angleDeg, r.speedMs]));
    const angles = [0, 20, 40, 50, 60, 75, 90, 120, 150, 180];
    lines.push('| 船速 m/s | ' + angles.map((a) => (rowMap.has(a) ? rowMap.get(a) : '—')).join(' | ') + ' |');
    lines.push('');
    for (const slot of ['A', 'B']) {
      const p = cmp.plans[slot];
      lines.push('## 方案 ' + slot + '：' + p.name);
      lines.push('');
      lines.push('- 合法性：' + (p.result.valid ? '全部航段合法' : '含失效航段'));
      lines.push('- 总航程：' + p.result.totalDistanceM + ' m');
      lines.push('- 帆航时间：' + (p.result.sailTimeSec == null ? '不可算' : p.result.sailTimeSec + ' s'));
      lines.push('- 换舷次数：' + p.result.tackCount + '，换舷损失合计：' + p.result.tackLossSec + ' s');
      lines.push('- **预计总时间：' + (p.result.totalTimeText === '—' ? '不可行（含失效航段）' : p.result.totalTimeText + '（' + p.result.totalTimeSec + ' s）') + '**');
      if (p.result.problems.length) {
        lines.push('- 失效/问题：');
        p.result.problems.forEach((x) => lines.push('  - ' + x));
      }
      if (p.result.warnings.length) {
        lines.push('- 提示：');
        p.result.warnings.forEach((x) => lines.push('  - ' + x));
      }
      lines.push('');
      lines.push('| 段 | 长度m | 航向° | 相对风角° | 舷别 | 船速m/s | 用时s | 岸界判定 | 合法性 |');
      lines.push('|---|---|---|---|---|---|---|---|---|');
      for (const l of p.legs) {
        lines.push([
          l.index,
          l.lengthM,
          l.headingDeg == null ? '—' : l.headingDeg,
          l.relativeWindDeg == null ? '—' : l.relativeWindDeg,
          l.tackSide,
          l.speedMs,
          l.timeSec == null ? '—' : l.timeSec,
          l.shoreRelation === 'clear' ? '无接触' : l.shoreRelation === 'graze-endpoint' ? '擦端点 ' + (l.shoreDetail || '') : l.shoreRelation,
          l.legal ? '合法' : '失效'
        ].join(' | '));
      }
      lines.push('');
    }
    lines.push('## 计算约定');
    lines.push('');
    lines.push('- 段用时 = 段长 / 该相对风角下线性插值船速；总时间 = Σ段用时 + 换舷点数 × 固定损失。');
    lines.push('- 角度跨 0°/360° 时先归一化到 (-180,180] 再求差。');
    lines.push('- 岸界为有限线段：穿越线段内部或共线重叠判非法；仅接触端点判“擦端点”并警告。');
    lines.push('- 本板仅为二维课堂推演，不接入实时天气、潮汐、洋流与导航，不替代真实航行决策。');
    lines.push('');
    return lines.join('\n');
  }

  return {
    wrapDeg,
    norm360,
    clamp,
    round,
    clone,
    dist,
    bearing,
    signedRelativeAngle,
    headingVector,
    compassLabel,
    formatClock,
    formatDurationCN,
    normalizeTable,
    speedAt,
    bestTackAngle,
    segmentIntersection,
    classifyShoreContact,
    DEFAULT_TABLE,
    DEFAULT_SCENE,
    DEFAULT_PARAMS,
    evaluateLeg,
    evaluatePlan,
    symmetricTackPoint,
    generateCandidates,
    simplifyPoints,
    buildPlanBasis,
    buildComparisonBasis,
    renderComparisonMarkdown
  };
});
