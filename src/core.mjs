// 标签打印工作台 —— 纯逻辑核心（无 Node / DOM 依赖，浏览器与服务端共用）。
//
// 坐标约定：所有模板几何均为逻辑毫米坐标。
// 仿射变换采用 SVG matrix 约定 [a, b, c, d, e, f]：
//   x' = a*x + c*y + e
//   y' = b*x + d*y + f
// 该矩阵把“模板逻辑坐标”映射到“实际打印/测量坐标”，预览与打印只应用一次。

export const IDENTITY_MATRIX = [1, 0, 0, 1, 0, 0];

const EPS_ANGLE = 1e-9; // 共线判定（归一化叉积）
const EPS_DET = 1e-9;   // 线性部分行列式判定
const EPS_MM = 1e-6;    // 毫米容差

export function isFiniteNumber(v) {
  return typeof v === 'number' && Number.isFinite(v);
}

export function slotCount(sheet) {
  return sheet.rows * sheet.cols;
}

export function slotRowCol(sheet, slotIndex) {
  return { row: Math.floor(slotIndex / sheet.cols), col: slotIndex % sheet.cols };
}

// 某个槽位的逻辑矩形（毫米），slotIndex 行优先从 0 开始。
export function slotRect(sheet, slotIndex) {
  const { row, col } = slotRowCol(sheet, slotIndex);
  return {
    slotIndex,
    x: sheet.originX + col * (sheet.slotWidth + sheet.gapX),
    y: sheet.originY + row * (sheet.slotHeight + sheet.gapY),
    width: sheet.slotWidth,
    height: sheet.slotHeight,
  };
}

export function allSlotRects(sheet) {
  const n = slotCount(sheet);
  const out = [];
  for (let i = 0; i < n; i++) out.push(slotRect(sheet, i));
  return out;
}

export function normalizeUsedSlots(usedSlots) {
  if (!Array.isArray(usedSlots)) return [];
  return [...new Set(usedSlots.map(Number).filter(Number.isInteger))].sort((a, b) => a - b);
}

// 由三组一一对应的逻辑点 / 测量点求二维仿射矩阵。
// 失败返回 { ok:false, code, message }；成功返回 { ok:true, matrix, determinant }。
export function solveAffine(logical, measured) {
  const fail = (code, message) => ({ ok: false, code, message });
  if (!Array.isArray(logical) || logical.length !== 3 ||
      !Array.isArray(measured) || measured.length !== 3) {
    return fail('CALIBRATION_POINTS_REQUIRED', '校准需要恰好三个点（logical/measured 各三组坐标）');
  }
  for (const [tag, pts] of [['logical', logical], ['measured', measured]]) {
    for (const p of pts) {
      if (!Array.isArray(p) || p.length !== 2 || !isFiniteNumber(p[0]) || !isFiniteNumber(p[1])) {
        return fail('CALIBRATION_POINT_INVALID', `校准${tag}点必须是有限数字坐标 [x, y]（毫米）`);
      }
    }
  }

  const [p0, p1, p2] = logical;
  const [q0, q1, q2] = measured;

  const ux = p1[0] - p0[0], uy = p1[1] - p0[1];
  const vx = p2[0] - p0[0], vy = p2[1] - p0[1];
  const ux2 = q1[0] - q0[0], uy2 = q1[1] - q0[1];
  const vx2 = q2[0] - q0[0], vy2 = q2[1] - q0[1];

  const collinear = (ax, ay, bx, by) => {
    const cross = ax * by - ay * bx;
    const la = Math.hypot(ax, ay), lb = Math.hypot(bx, by);
    if (la === 0 || lb === 0) return true; // 存在重合点
    return Math.abs(cross) / (la * lb) < EPS_ANGLE;
  };

  if (collinear(ux, uy, vx, vy)) {
    return fail('CALIBRATION_LOGICAL_COLLINEAR', '三个逻辑校准点共线（或有重合），无法确定二维仿射变换');
  }
  if (collinear(ux2, uy2, vx2, vy2)) {
    return fail('CALIBRATION_MEASURED_COLLINEAR', '三个实测校准点共线（或有重合），校准退化');
  }

  const detSrc = ux * vy - uy * vx;
  // A = S_measured * S_logical^-1，列向量为两组基向量。
  const a = (ux2 * vy - vx2 * uy) / detSrc; // SVG a
  const c = (vx2 * ux - ux2 * vx) / detSrc; // SVG c
  const b = (uy2 * vy - vy2 * uy) / detSrc; // SVG b
  const d = (vy2 * ux - uy2 * vx) / detSrc; // SVG d
  const e = q0[0] - (a * p0[0] + c * p0[1]);
  const f = q0[1] - (b * p0[0] + d * p0[1]);

  const determinant = a * d - b * c;
  if (determinant < -EPS_DET) {
    return {
      ok: false,
      code: 'CALIBRATION_REFLECTION',
      message: '校准变换包含反射（行列式为负）：打印坐标方向被镜像，已拒绝；请按同一方向重新测量三个十字',
      matrix: [a, b, c, d, e, f],
      determinant,
    };
  }
  if (Math.abs(determinant) <= EPS_DET) {
    return fail('CALIBRATION_DEGENERATE', '校准变换退化（线性部分行列式接近 0），无法覆盖完整二维纸面');
  }
  return { ok: true, matrix: [a, b, c, d, e, f], determinant };
}

export function applyMatrix(m, x, y) {
  return [m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]];
}

export function transformedCorners(m, rect) {
  return [
    applyMatrix(m, rect.x, rect.y),
    applyMatrix(m, rect.x + rect.width, rect.y),
    applyMatrix(m, rect.x + rect.width, rect.y + rect.height),
    applyMatrix(m, rect.x, rect.y + rect.height),
  ];
}

// 检查矩阵作用后哪些槽位框超出可打印矩形（四个角均在内即凸矩形整体在内）。
export function findSlotsOutsidePrintable(sheet, matrix, printable, tolerance = EPS_MM) {
  if (!printable) return [];
  const bad = [];
  for (const rect of allSlotRects(sheet)) {
    const corners = transformedCorners(matrix, rect);
    const outside = corners.filter(([px, py]) =>
      px < printable.x - tolerance ||
      py < printable.y - tolerance ||
      px > printable.x + printable.width + tolerance ||
      py > printable.y + printable.height + tolerance);
    if (outside.length > 0) {
      bad.push({ slotIndex: rect.slotIndex, corners, outside });
    }
  }
  return bad;
}

// 完整校准校验：三点求解 + 反射/退化拒绝 + 可打印区域 containment。
// 返回 { ok, matrix, errors:[{code,message,slots?}], exceededSlots:number[] }
export function validateCalibration({ sheet, calibration, printable }) {
  const solved = solveAffine(calibration?.logical, calibration?.measured);
  if (!solved.ok) {
    return { ok: false, matrix: null, errors: [{ code: solved.code, message: solved.message }], exceededSlots: [] };
  }
  const outside = findSlotsOutsidePrintable(sheet, solved.matrix, printable);
  if (outside.length > 0) {
    const slots = outside.map((o) => o.slotIndex);
    const message = `校准后的变换会把槽位 ${slots.join('、')} 的内容框推出可打印区域，已拒绝；请重新测量或调整可打印区域`;
    return {
      ok: false,
      matrix: solved.matrix,
      determinant: solved.determinant,
      errors: [{ code: 'CALIBRATION_OUTSIDE_PRINTABLE', message, slots, details: outside }],
      exceededSlots: slots,
    };
  }
  return { ok: true, matrix: solved.matrix, determinant: solved.determinant, errors: [], exceededSlots: [] };
}

function fmtNum(n) {
  const r = Math.round(n * 1e6) / 1e6;
  return Object.is(r, -0) ? '0' : String(r);
}

export function matrixToSvg(m) {
  return `matrix(${m.map(fmtNum).join(' ')})`;
}

export function escapeXml(value) {
  return String(value ?? '')
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;')
    .replaceAll("'", '&apos;');
}

// 解析显式排槽输入，支持：
//   assignments: [{ labelId, slotIndex }]
//   assignments: [slotIndex, ...]            （与 labels 同序）
//   assignments: { labelId: slotIndex }
// 未显式指定的标签按顺序补到最小可用空槽。
function resolveSlotForLabel(label, index, input, usedSet, picked, errors) {
  const explicit = input.assignments;
  let requested;
  if (Array.isArray(explicit)) {
    const item = explicit[index];
    if (typeof item === 'number') requested = item;
    else if (item && typeof item === 'object' && item.labelId === label.id) requested = item.slotIndex;
    else if (item && typeof item === 'object' && item.labelId != null) {
      const byId = explicit.find((a) => a && a.labelId === label.id);
      if (byId) requested = byId.slotIndex;
    }
  } else if (explicit && typeof explicit === 'object') {
    requested = explicit[label.id];
  }

  if (requested === undefined || requested === null) {
    let slot = 0;
    const total = slotCount(input.sheet);
    while (slot < total && (usedSet.has(slot) || picked.has(slot))) slot++;
    if (slot >= total) {
      errors.push({ code: 'NO_FREE_SLOT', message: `没有足够的空槽放置标签 ${label.id}` });
      return 0;
    }
    picked.add(slot);
    return slot;
  }

  const slot = Number(requested);
  const total = slotCount(input.sheet);
  if (!Number.isInteger(slot) || slot < 0 || slot >= total) {
    errors.push({ code: 'SLOT_OUT_OF_RANGE', message: `标签 ${label.id} 的槽位 ${requested} 超出 0..${total - 1} 范围`, labelId: label.id, slotIndex: requested });
    return Number.isFinite(slot) ? slot : 0;
  }
  if (usedSet.has(slot)) {
    errors.push({ code: 'SLOT_MASKED', message: `槽位 ${slot} 已标记撕掉/占用（属于纸张 ${input.sheet.id}），不能放入标签 ${label.id}`, labelId: label.id, slotIndex: slot });
  }
  if (picked.has(slot)) {
    errors.push({ code: 'SLOT_DUPLICATE', message: `槽位 ${slot} 被多个标签重复选择`, labelId: label.id, slotIndex: slot });
  }
  picked.add(slot);
  return slot;
}

// 固定 API：layoutLabels(input) -> { placements, errors }
// placement 按输入 labels 顺序，含 labelId/slotIndex/x/y/width/height/transform。
export function layoutLabels(input) {
  const errors = [];
  const sheet = input?.sheet;
  const labels = Array.isArray(input?.labels) ? input.labels : [];

  if (!sheet || typeof sheet !== 'object') {
    return { placements: [], errors: [{ code: 'SHEET_REQUIRED', message: 'layoutLabels 需要 input.sheet 模板' }] };
  }
  for (const key of ['width', 'height', 'rows', 'cols', 'originX', 'originY', 'slotWidth', 'slotHeight', 'gapX', 'gapY']) {
    if (!isFiniteNumber(sheet[key])) {
      errors.push({ code: 'SHEET_FIELD_INVALID', message: `纸张模板字段 ${key} 必须是有限数字（毫米/行数）` });
    }
  }
  if (errors.length > 0) return { placements: [], errors };

  const usedSet = new Set(normalizeUsedSlots(sheet.usedSlots).map(Number));
  const picked = new Set();

  let matrix = IDENTITY_MATRIX.slice();
  let calibrationValid = true;
  if (Array.isArray(input.transform) && input.transform.length === 6 && input.transform.every(isFiniteNumber)) {
    matrix = input.transform.slice();
  } else if (input.calibration) {
    const result = validateCalibration({ sheet, calibration: input.calibration, printable: input.printable });
    if (!result.ok) {
      calibrationValid = false;
      errors.push(...result.errors);
      matrix = IDENTITY_MATRIX.slice(); // 校准无效时不得应用可疑变换
    } else {
      matrix = result.matrix;
    }
  }

  const placements = labels.map((label, index) => {
    const slotIndex = resolveSlotForLabel(label, index, input, usedSet, picked, errors);
    const rect = slotRect(sheet, slotIndex);
    return {
      labelId: label.id,
      slotIndex,
      x: rect.x,
      y: rect.y,
      width: rect.width,
      height: rect.height,
      transform: matrix.slice(),
    };
  });

  // 显式给出 transform 或校准有效时，再做一次“本次内容框”的可打印区域检查。
  if (input.printable && calibrationValid) {
    const bySlot = new Map(placements.map((p) => [p.slotIndex, p]));
    const outside = findSlotsOutsidePrintable(sheet, matrix, input.printable)
      .filter((o) => bySlot.has(o.slotIndex));
    for (const o of outside) {
      errors.push({
        code: 'CALIBRATION_OUTSIDE_PRINTABLE',
        message: `槽位 ${o.slotIndex} 的内容框经变换后超出可打印区域`,
        slots: [o.slotIndex],
      });
    }
  }

  return { placements, errors };
}

// 生成打印用 SVG（逻辑毫米坐标 + 每个标签组应用一次校准矩阵）。
// items: [{ labelId, text, slotIndex }]
export function buildPrintSvg({ sheet, items, matrix = IDENTITY_MATRIX }) {
  const m = Array.isArray(matrix) && matrix.length === 6 ? matrix : IDENTITY_MATRIX;
  const parts = [];
  parts.push(
    `<svg xmlns="http://www.w3.org/2000/svg" class="print-svg" width="${fmtNum(sheet.width)}mm" height="${fmtNum(sheet.height)}mm" viewBox="0 0 ${fmtNum(sheet.width)} ${fmtNum(sheet.height)}" role="img" aria-label="标签打印页">`
  );
  parts.push('<g class="print-labels">');
  for (const item of items) {
    const rect = slotRect(sheet, item.slotIndex);
    const cx = rect.x + rect.width / 2;
    const cy = rect.y + rect.height / 2;
    const mainSize = Math.min(4.6, rect.slotHeight * 0.24);
    const idSize = Math.min(2.0, rect.slotHeight * 0.11);
    parts.push(
      `<g class="print-label" data-label-id="${escapeXml(item.labelId)}" data-slot-index="${item.slotIndex}" transform="${matrixToSvg(m)}">` +
      `<rect class="slot-box" x="${fmtNum(rect.x)}" y="${fmtNum(rect.y)}" width="${fmtNum(rect.width)}" height="${fmtNum(rect.height)}" fill="none" stroke="none"/>` +
      `<text class="label-text" x="${fmtNum(cx)}" y="${fmtNum(cy - mainSize * 0.18)}" text-anchor="middle" dominant-baseline="middle" font-family="PingFang SC, Hiragino Sans GB, Microsoft YaHei, Noto Sans CJK SC, sans-serif" font-size="${fmtNum(mainSize)}" fill="#111">${escapeXml(item.text ?? item.labelId)}</text>` +
      `<text class="label-id" x="${fmtNum(cx)}" y="${fmtNum(cy + mainSize * 0.72)}" text-anchor="middle" dominant-baseline="middle" font-family="ui-monospace, SFMono-Regular, Menlo, monospace" font-size="${fmtNum(idSize)}" fill="#444">${escapeXml(item.labelId)}</text>` +
      `</g>`
    );
  }
  parts.push('</g></svg>');
  return parts.join('');
}

export function printPageCss(sheet) {
  return `@page { size: ${fmtNum(sheet.width)}mm ${fmtNum(sheet.height)}mm; margin: 0; }
html, body { margin: 0; padding: 0; background: #fff; }
.print-sheet { width: ${fmtNum(sheet.width)}mm; height: ${fmtNum(sheet.height)}mm; }
.print-svg { display: block; width: ${fmtNum(sheet.width)}mm; height: ${fmtNum(sheet.height)}mm; }
.print-label text { user-select: none; }`;
}

export function buildPrintHtml({ sheet, items, matrix, title }) {
  return `<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${escapeXml(title || '标签打印')}</title>
<style>${printPageCss(sheet)}
body { font-family: PingFang SC, Hiragino Sans GB, Microsoft YaHei, sans-serif; }
.toolbar { padding: 8px 12px; border-bottom: 1px solid #ddd; display: flex; gap: 12px; align-items: center; }
.toolbar button { font-size: 14px; padding: 6px 16px; border-radius: 6px; border: 1px solid #2b6cb0; background: #2b6cb0; color: #fff; cursor: pointer; }
@media print { .toolbar { display: none !important; } }
</style>
</head>
<body>
<div class="toolbar">
  <button type="button" onclick="window.print()">调用浏览器打印</button>
  <span>纸张 ${escapeXml(sheet.id)} · ${fmtNum(sheet.width)}×${fmtNum(sheet.height)}mm · 变换 ${escapeXml(matrixToSvg(matrix || IDENTITY_MATRIX))}</span>
</div>
<div class="print-sheet">${buildPrintSvg({ sheet, items, matrix })}</div>
<script>
// 浏览器取消打印对话框不会回传成功；本页不自动确认，完成确认在工作台中由用户显式点击。
</script>
</body>
</html>`;
}

// 校准十字页：按逻辑坐标原样（单位 mm，恒等变换）打印三个十字。
export function buildCalibrationHtml({ sheet, logicalPoints, title }) {
  const crosses = logicalPoints.map((p, i) => {
    const x = p[0], y = p[1], arm = 4;
    return `<g class="cal-cross" data-cross-index="${i + 1}" data-logical-x="${fmtNum(x)}" data-logical-y="${fmtNum(y)}">` +
      `<line x1="${fmtNum(x - arm)}" y1="${fmtNum(y)}" x2="${fmtNum(x + arm)}" y2="${fmtNum(y)}" stroke="#111" stroke-width="0.4"/>` +
      `<line x1="${fmtNum(x)}" y1="${fmtNum(y - arm)}" x2="${fmtNum(x)}" y2="${fmtNum(y + arm)}" stroke="#111" stroke-width="0.4"/>` +
      `<circle cx="${fmtNum(x)}" cy="${fmtNum(y)}" r="0.8" fill="none" stroke="#111" stroke-width="0.3"/>` +
      `<text x="${fmtNum(x + arm + 1.5)}" y="${fmtNum(y - arm - 1)}" font-size="3" font-family="sans-serif" fill="#111">${i + 1}</text>` +
      `</g>`;
  }).join('');
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" class="print-svg calib-svg" width="${fmtNum(sheet.width)}mm" height="${fmtNum(sheet.height)}mm" viewBox="0 0 ${fmtNum(sheet.width)} ${fmtNum(sheet.height)}" overflow="visible">` +
    `<rect x="0" y="0" width="${fmtNum(sheet.width)}" height="${fmtNum(sheet.height)}" fill="none" stroke="#bbb" stroke-width="0.2" stroke-dasharray="2 1"/>` +
    crosses + `</svg>`;
  return `<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<title>${escapeXml(title || '校准十字')}</title>
<style>${printPageCss(sheet)}
.toolbar { padding: 8px 12px; border-bottom: 1px solid #ddd; display: flex; gap: 12px; align-items: center; flex-wrap: wrap; }
.toolbar button { font-size: 14px; padding: 6px 16px; border-radius: 6px; border: 1px solid #2b6cb0; background: #2b6cb0; color: #fff; cursor: pointer; }
.note { font-size: 13px; color: #444; }
@media print { .toolbar { display: none !important; } }
</style>
</head>
<body>
<div class="toolbar">
  <button type="button" onclick="window.print()">打印三个校准十字</button>
  <span class="note">打印后用尺子量出每个十字中心相对纸张左上角的实际毫米坐标，回到工作台填入。</span>
</div>
<div class="print-sheet">${svg}</div>
</body>
</html>`;
}
