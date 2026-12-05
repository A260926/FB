/* 口腔动作教学板 — 数据与几何模型
 *
 * 坐标约定（保存为"解剖坐标"，与视图无关）：
 *   x: 0 = 口腔最前方（唇侧），1 = 口腔最后方（咽侧）
 *   y: 0 = 口腔顶部（硬腭侧），1 = 口腔底部（舌下/下颌床）
 *
 * 每个控制点有自己的局部活动范围（矩形 + 舌部的"上界台阶"）。
 * 台阶上界使活动区域非凸：从齿背高位直接滑到腭后低位时，
 * 直线插值会撞上上界，于是这一段必须被标记为"不能平滑过渡"。
 * 硬腭带是独立的保护区域，舌尖任何时刻都不得进入。
 */

export const CONTROL_IDS = ['tongueTip', 'tongueDorsum', 'upperLip', 'lowerLip', 'jaw'];

export const CONTROL_META = {
  tongueTip: {
    label: '舌尖',
    short: '舌尖',
    kind: 'tongue',
    range: { min: [0.16, 0.255], max: [0.60, 0.94] },
    anchor: [0.36, 0.70],
    color: '#d2435e',
    desc: '舌尖向上抬起，靠近上齿龈或硬腭前部。',
  },
  tongueDorsum: {
    label: '舌背',
    short: '舌背',
    kind: 'tongue',
    range: { min: [0.34, 0.268], max: [0.74, 0.78] },
    anchor: [0.48, 0.68],
    color: '#e07b41',
    desc: '舌背隆起，接触软腭或靠近软腭。',
  },
  upperLip: {
    label: '上唇',
    short: '上唇',
    kind: 'lip',
    range: { min: [0.02, 0.24], max: [0.13, 0.50] },
    anchor: [0.06, 0.30],
    color: '#7b5bd6',
    desc: '上唇位置，控制圆唇与张口度；下缘可达下唇以形成双唇闭合。',
  },
  lowerLip: {
    label: '下唇',
    short: '下唇',
    kind: 'lip',
    range: { min: [0.02, 0.42], max: [0.13, 0.72] },
    anchor: [0.06, 0.62],
    color: '#2f9e8f',
    desc: '下唇位置，与上唇相合构成闭塞或圆唇。',
  },
  jaw: {
    label: '下颌',
    short: '下颌',
    kind: 'jaw',
    range: { min: [0.02, 0.62], max: [0.16, 0.90] },
    anchor: [0.11, 0.75],
    color: '#4d6bd8',
    desc: '下颌开合程度，影响下颌床高度。',
  },
};

export const VIEWS = ['side', 'frontal'];

/* 硬腭保护区（解剖坐标）：x 在齿后到软腭之间，y 为腭顶厚度带。
 * 舌尖/舌背的有效姿态都在带的左缘之外或下缘之下。 */
export const PALATE = {
  xFrom: 0.21,
  xTo: 0.66,
  yTop: 0.175,
  yBottom: 0.265,
};

/* 舌尖的局部上界：上齿背之后（x<=0.20）可贴近齿背（0.255）；
 * 越过齿背即进入硬腭前缘，舌尖必须低于腭带下缘（0.27）。
 * 舌背的上界同样取腭带下缘，使软腭接触成为可能。 */
export function tongueCeiling(controlId, x) {
  if (controlId === 'tongueDorsum') return 0.268;
  if (controlId !== 'tongueTip') return 0;
  return x <= 0.20 ? 0.255 : 0.27;
}

export function clamp(v, lo, hi) {
  return Math.min(hi, Math.max(lo, v));
}

export function clamp01(v) {
  return clamp(v, 0, 1);
}

export function dist(a, b) {
  return Math.hypot(a[0] - b[0], a[1] - b[1]);
}

export function clonePoint(p) {
  return [p[0], p[1]];
}

export function rangeBounds(controlId) {
  return { min: CONTROL_META[controlId].range.min, max: CONTROL_META[controlId].range.max };
}

/* 限制到矩形活动范围；返回是否发生钳制。 */
export function clampToRange(controlId, point) {
  const r = CONTROL_META[controlId].range;
  const out = [
    clamp(point[0], r.min[0], r.max[0]),
    clamp(point[1], r.min[1], r.max[1]),
  ];
  return { point: out, clamped: out[0] !== point[0] || out[1] !== point[1] };
}

/* 把点解析为可安全绘制/保存的姿态点：矩形范围 + 舌部上界 + 腭带回避。 */
export function resolvePoint(controlId, point) {
  const { point: rect } = clampToRange(controlId, point);
  const out = clonePoint(rect);
  if (CONTROL_META[controlId].kind === 'tongue') {
    const minY = tongueCeiling(controlId, out[0]);
    if (out[1] < minY) out[1] = minY;
  }
  if (isInPalateBand(controlId, out)) {
    out[1] = PALATE.yBottom + 0.01;
  }
  // 避开腭带后仍需满足上界
  if (CONTROL_META[controlId].kind === 'tongue') {
    const minY = tongueCeiling(controlId, out[0]);
    if (out[1] < minY) out[1] = minY;
  }
  return out;
}

export function isInPalateBand(controlId, point) {
  if (CONTROL_META[controlId].kind !== 'tongue') return false;
  return point[0] >= PALATE.xFrom
    && point[0] <= PALATE.xTo
    && point[1] >= PALATE.yTop
    && point[1] <= PALATE.yBottom;
}

export function tonguePassesPalate(tip, dorsum) {
  if (tip && isInPalateBand('tongueTip', tip)) return true;
  if (dorsum && isInPalateBand('tongueDorsum', dorsum)) return true;
  return false;
}

/* ---------- 姿态 ---------- */

/* 保留原始数值，不做静默修正；非法值由 validatePose 报告。
 * 只有导入数据缺失/非数字时才回退到 anchor。 */
export function normalizePose(raw) {
  const points = {};
  for (const id of CONTROL_IDS) {
    const src = raw && raw.points && raw.points[id] ? raw.points[id] : CONTROL_META[id].anchor;
    const x = Number(src[0]);
    const y = Number(src[1]);
    points[id] = Number.isFinite(x) && Number.isFinite(y)
      ? [x, y]
      : clonePoint(CONTROL_META[id].anchor);
  }
  return {
    id: String(raw && raw.id ? raw.id : 'pose').replace(/[^a-zA-Z0-9._-]/g, '_'),
    label: String(raw && raw.label ? raw.label : '未命名姿态'),
    studentLeft: String(raw && raw.studentLeft ? raw.studentLeft : ''),
    studentRight: String(raw && raw.studentRight ? raw.studentRight : ''),
    points,
  };
}

export function validatePose(pose) {
  const issues = [];
  for (const id of CONTROL_IDS) {
    const p = pose.points[id];
    if (!p || p.length !== 2 || !Number.isFinite(p[0]) || !Number.isFinite(p[1])) {
      issues.push({ code: 'shape', control: id, message: `${CONTROL_META[id].label}坐标无效` });
      continue;
    }
    const r = CONTROL_META[id].range;
    const inRect = p[0] >= r.min[0] && p[0] <= r.max[0]
      && p[1] >= r.min[1] && p[1] <= r.max[1];
    if (!inRect) {
      issues.push({ code: 'range', control: id, message: `${CONTROL_META[id].label}超出局部活动范围` });
    }
    if (CONTROL_META[id].kind === 'tongue') {
      if (isInPalateBand(id, p)) {
        issues.push({ code: 'palate', control: id, message: `${CONTROL_META[id].label}进入硬腭保护区` });
      } else if (p[1] < tongueCeiling(id, p[0]) - 1e-9) {
        issues.push({ code: 'range', control: id, message: `${CONTROL_META[id].label}越过局部活动上界` });
      }
    }
  }
  return { ok: issues.length === 0, issues };
}

/* ---------- 插值 ---------- */

const SAMPLE_COUNT = 24;

/* 逐点检查一条控制点在 A→B 直线路径上的合法性。
 * 返回该控制点的问题（range / ceiling / palate），每个控制点最多一组。 */
function checkControlPath(controlId, pa, pb) {
  const problems = [];
  const kind = CONTROL_META[controlId].kind;
  let rangeAt = null;
  let ceilingAt = null;
  let palateAt = null;
  for (let s = 0; s <= SAMPLE_COUNT; s++) {
    const t = s / SAMPLE_COUNT;
    const x = pa[0] + (pb[0] - pa[0]) * t;
    const y = pa[1] + (pb[1] - pa[1]) * t;
    const r = CONTROL_META[controlId].range;
    if (x < r.min[0] - 1e-9 || x > r.max[0] + 1e-9
      || y < r.min[1] - 1e-9 || y > r.max[1] + 1e-9) {
      if (!rangeAt) rangeAt = { t, x, y };
      continue;
    }
    if (kind === 'tongue') {
      if (isInPalateBand(controlId, [x, y])) {
        if (!palateAt) palateAt = { t, x, y };
        continue;
      }
      if (y < tongueCeiling(controlId, x) - 1e-9) {
        if (!ceilingAt) ceilingAt = { t, x, y };
      }
    }
  }
  if (rangeAt) {
    problems.push({
      code: 'range',
      control: controlId,
      label: CONTROL_META[controlId].label,
      message: `${CONTROL_META[controlId].label}的活动范围在这一段被触及，不能平滑过渡`,
      at: rangeAt,
    });
  }
  if (ceilingAt) {
    problems.push({
      code: 'range',
      control: controlId,
      label: CONTROL_META[controlId].label,
      message: `${CONTROL_META[controlId].label}触及局部活动上界，不能平滑过渡`,
      at: ceilingAt,
    });
  }
  if (palateAt) {
    problems.push({
      code: 'palate',
      control: controlId,
      label: CONTROL_META[controlId].label,
      message: `${CONTROL_META[controlId].label}会在这一段穿过硬腭，已阻断`,
      at: palateAt,
    });
  }
  return problems;
}

/* 线性插值并采样检查。
 * points 是解析后的安全点，用于绘制；
 * raw   是未修正的插值点，用于诊断。 */
export function interpolatePose(a, b, t) {
  const k = clamp01(t);
  const points = {};
  const raw = {};
  const problems = [];
  for (const id of CONTROL_IDS) {
    const pa = a.points[id];
    const pb = b.points[id];
    const r = [pa[0] + (pb[0] - pa[0]) * k, pa[1] + (pb[1] - pa[1]) * k];
    raw[id] = r;
    points[id] = resolvePoint(id, r);
    const found = checkControlPath(id, pa, pb);
    for (const p of found) problems.push(p);
  }
  const hasPalate = problems.some((p) => p.code === 'palate');
  return {
    points,
    raw,
    t: k,
    problems,
    violations: problems.filter((p) => p.code !== 'palate'),
    palateHits: problems.filter((p) => p.code === 'palate'),
    blocked: problems.length > 0,
    status: hasPalate ? 'palate' : problems.length ? 'range' : 'ok',
  };
}

function problemStatus(problems) {
  if (problems.some((p) => p.code === 'palate')) return 'palate';
  if (problems.length) return 'range';
  return 'ok';
}

/* 分析一组相邻姿态。 */
export function analyzePoses(poses) {
  const segments = [];
  for (let i = 0; i < poses.length - 1; i++) {
    const inter = interpolatePose(poses[i], poses[i + 1], 0);
    segments.push({
      index: i,
      from: poses[i].id,
      to: poses[i + 1].id,
      fromLabel: poses[i].label,
      toLabel: poses[i + 1].label,
      status: problemStatus(inter.problems),
      problems: inter.problems,
    });
  }
  return segments;
}

export function segmentAt(poses, i, t) {
  if (i < 0 || i >= poses.length - 1) return null;
  return interpolatePose(poses[i], poses[i + 1], t);
}

/* 状态文案 */
export function statusText(status) {
  if (status === 'palate') return '会穿过硬腭 · 已阻断';
  if (status === 'range') return '不能平滑过渡';
  return '平滑过渡';
}

/* ---------- 镜像 ---------- */

/* 镜像显示用 1e-6 网格量化，保证"显示→保存"往返得到原值，
 * 不会因 1-(1-x) 的浮点误差侵蚀保存的舌位。 */
export const MIRROR_QUANTUM = 1e6;

function quantize(v) {
  return Math.round(v * MIRROR_QUANTUM) / MIRROR_QUANTUM;
}

/* 解剖 → 显示。镜像只翻转显示 x，不改变保存坐标。
 * 侧面视图传 mirror=false；正面镜像视图传 mirror=true。 */
export function projectPoint(point, view, mirror) {
  if (view === 'frontal' && mirror) return [quantize(1 - point[0]), quantize(point[1])];
  return [point[0], point[1]];
}

/* 显示 → 解剖（与 projectPoint 互逆）。 */
export function unprojectPoint(displayPoint, view, mirror) {
  if (view === 'frontal' && mirror) return [quantize(1 - displayPoint[0]), quantize(displayPoint[1])];
  return [displayPoint[0], displayPoint[1]];
}

export function mirrorRoundTrip(point, view, mirror) {
  const display = projectPoint(point, view, mirror);
  const stored = unprojectPoint(display, view, mirror);
  return { display, stored };
}

/* 视图中的屏幕方向映射。 */
export function orientationLabels(view, mirror) {
  if (view === 'frontal' && mirror) {
    return {
      screenLeft: '学生右',
      screenRight: '学生左',
      textLeft: '学生右',
      textRight: '学生左',
      leftTextFrom: 'studentRight',
      rightTextFrom: 'studentLeft',
      note: '正面镜像：屏幕左 = 学生右；保存的舌位不变',
    };
  }
  if (view === 'frontal') {
    return {
      screenLeft: '学生左',
      screenRight: '学生右',
      textLeft: '学生左',
      textRight: '学生右',
      leftTextFrom: 'studentLeft',
      rightTextFrom: 'studentRight',
      note: '正面视图（未镜像）：屏幕左 = 学生左',
    };
  }
  return {
    screenLeft: '口腔前',
    screenRight: '口腔后',
    textLeft: '学生左',
    textRight: '学生右',
    leftTextFrom: 'studentLeft',
    rightTextFrom: 'studentRight',
    note: '侧面解剖：屏幕左 = 唇侧，屏幕右 = 咽侧；左右说明仍按学生自身方向',
  };
}

/* 供正面视图绘制方向指示：显示坐标中控制点偏离中线的方式。
 * 镜像使指示方向翻转；接收的 anatomical 坐标不被修改。 */
export function frontalIndicator(controlId, pose, mirror) {
  const p = pose.points[controlId];
  const display = projectPoint(p, 'frontal', mirror);
  const fromCenter = display[0] - 0.5;
  return {
    control: controlId,
    label: CONTROL_META[controlId].label,
    display,
    direction: fromCenter < 0 ? 'screen-left' : 'screen-right',
    towardCenter: Math.abs(fromCenter) < 0.5,
  };
}

/* ---------- 练习结构 ---------- */

let idSeed = Date.now();

export function makePoseId(prefix = 'pose') {
  idSeed += 1;
  return `${prefix}-${idSeed}-${Math.floor(Math.random() * 1000)}`;
}

export function createPose(fields) {
  const points = {};
  for (const id of CONTROL_IDS) {
    points[id] = (fields.points && fields.points[id]) || clonePoint(CONTROL_META[id].anchor);
  }
  return normalizePose({
    id: fields.id || makePoseId(),
    label: fields.label || '新姿态',
    studentLeft: fields.studentLeft || '',
    studentRight: fields.studentRight || '',
    points,
  });
}

/* ---------- 序列化 ---------- */

function serializePose(p) {
  return {
    id: p.id,
    label: p.label,
    studentLeft: p.studentLeft,
    studentRight: p.studentRight,
    points: CONTROL_IDS.reduce((acc, id) => {
      acc[id] = [p.points[id][0], p.points[id][1]];
      return acc;
    }, {}),
  };
}

export function serializeExercise(exercise) {
  return JSON.stringify({
    schema: 'oral-motor-board/v1',
    title: exercise.title,
    view: exercise.view || 'side',
    mirror: exercise.mirror !== false,
    poses: exercise.poses.map(serializePose),
    branchOf: exercise.branchOf || null,
    branches: (exercise.branches || []).map((b) => ({
      id: b.id,
      label: b.label,
      poseId: b.poseId || b.pose.id,
      t: b.t,
      adjustedControl: b.adjustedControl || null,
      fork: b.fork
        ? {
          fromPoseId: b.fork.fromPoseId,
          toPoseId: b.fork.toPoseId,
          fromIndex: b.fork.fromIndex ?? null,
          toIndex: b.fork.toIndex ?? null,
        }
        : null,
      pose: serializePose(b.pose),
    })),
  }, null, 2);
}

export function deserializeExercise(text) {
  const raw = JSON.parse(text);
  if (!raw || !Array.isArray(raw.poses)) throw new Error('练习文件缺少 poses');
  const poses = raw.poses.map(normalizePose);
  const branches = Array.isArray(raw.branches)
    ? raw.branches
      .filter((b) => b && b.pose)
      .map((b) => ({
        id: String(b.id || makePoseId('branch')),
        label: String(b.label || '分支'),
        poseId: String(b.poseId || (b.pose.id || '')),
        t: Number.isFinite(Number(b.t)) ? Number(b.t) : 0.5,
        adjustedControl: b.adjustedControl || null,
        fork: b.fork && b.fork.fromPoseId && b.fork.toPoseId
          ? {
            fromPoseId: String(b.fork.fromPoseId),
            toPoseId: String(b.fork.toPoseId),
            fromIndex: b.fork.fromIndex ?? null,
            toIndex: b.fork.toIndex ?? null,
          }
          : null,
        pose: normalizePose(b.pose),
      }))
    : [];
  const report = poses.map((p) => ({ id: p.id, ...validatePose(p) }));
  const branchReport = branches.map((b) => ({ id: b.pose.id, ...validatePose(b.pose) }));
  return {
    exercise: {
      schema: 'oral-motor-board/v1',
      title: String(raw.title || '未命名练习'),
      view: raw.view === 'frontal' ? 'frontal' : 'side',
      mirror: raw.mirror !== false,
      poses,
      branches,
      branchOf: raw.branchOf || null,
    },
    report,
    branchReport,
  };
}
