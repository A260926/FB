// 纸面坐标系与屏幕坐标系之间的换算。
//
// 约定（全项目统一，测试以此为准）：
// - 纸面坐标 paper：逻辑画布，所有已保存笔画都保存在这个坐标系里，旋转视图不改数据。
// - 屏幕坐标 screen：Canvas CSS 像素坐标，原点在 canvas 左上角，x 向右、y 向下。
// - rotation 表示“把纸面顺时针旋转多少度后显示”（与 CanvasRenderingContext2D.rotate
//   的正方向一致：在 y 向下的坐标系里，正角度视觉上顺时针）。
// - 纸面点 p 相对纸面中心 q = p - paperCenter，经 M(rotation) 旋转并按 scale 缩放、
//   平移到视图中心：screen = viewCenter + scale * M(θ) * q。
// - 逆变换 screenToPaper 使用 M(-θ)。
// - PointerEvent 的 tiltX/tiltY 是设备相对屏幕坐标轴报告的倾角（笔垂直时为 0），
//   先按本模块定义的约定映射成屏幕平面内的倾侧向量，再用同一个逆旋转换到纸面坐标系。

export const PAPER_W = 1000;
export const PAPER_H = 720;

/** 归一化到 [0, 360)；非有限值按 0 处理。 */
export function normalizeDeg(deg) {
  if (!Number.isFinite(deg)) return 0;
  return ((deg % 360) + 360) % 360;
}

/**
 * 画布坐标系（x 右、y 下）中的旋转矩阵 M(θ)：
 *   x' = cosθ·x - sinθ·y
 *   y' = sinθ·x + cosθ·y
 * 正 θ 在视觉上为顺时针（例如 θ=90° 时纸面右边转到屏幕下边）。
 */
export function rotationComponents(deg) {
  const a = (normalizeDeg(deg) * Math.PI) / 180;
  return { cos: Math.cos(a), sin: Math.sin(a) };
}

export function rotatePoint(p, deg) {
  const { cos: c, sin: s } = rotationComponents(deg);
  return { x: c * p.x - s * p.y, y: s * p.x + c * p.y };
}

/** 旋转向量（与旋转点同矩阵；向量没有平移项）。 */
export const rotateVector = rotatePoint;

/** 反向旋转向量/点。 */
export function inverseRotateVector(v, deg) {
  return rotatePoint(v, -deg);
}

/**
 * 计算纸面在当前旋转/视口下的适配缩放（不含用户捏合 zoom）。
 * 90°/270° 时纸面宽高互换。
 */
export function fitScale(view) {
  const { paperW: W, paperH: H, vw, vh } = view;
  const { sin } = rotationComponents(view.rotation ?? 0);
  const swapped = Math.abs(sin) > 0.5;
  const rotatedW = swapped ? H : W;
  const rotatedH = swapped ? W : H;
  if (!(vw > 0) || !(vh > 0) || !(rotatedW > 0) || !(rotatedH > 0)) return 1;
  return Math.min(vw / rotatedW, vh / rotatedH);
}

/** 推导完整视图变换参数。 */
export function viewTransform(view) {
  const fit = fitScale(view);
  const zoom = Number.isFinite(view.zoom) && view.zoom > 0 ? view.zoom : 1;
  return {
    scale: fit * zoom,
    cx: view.vw / 2 + (Number.isFinite(view.panX) ? view.panX : 0),
    cy: view.vh / 2 + (Number.isFinite(view.panY) ? view.panY : 0),
    paperCx: view.paperW / 2,
    paperCy: view.paperH / 2,
    rotation: normalizeDeg(view.rotation ?? 0),
  };
}

/** 纸面坐标 → Canvas CSS 像素坐标（指针落点、渲染都走这里）。 */
export function paperToScreen(p, view) {
  const t = viewTransform(view);
  const qx = p.x - t.paperCx;
  const qy = p.y - t.paperCy;
  const r = rotatePoint({ x: qx, y: qy }, t.rotation);
  return { x: t.cx + t.scale * r.x, y: t.cy + t.scale * r.y };
}

/** Canvas CSS 像素坐标 → 纸面坐标（PointerEvent 落点入库走这里）。 */
export function screenToPaper(s, view) {
  const t = viewTransform(view);
  const dx = (s.x - t.cx) / t.scale;
  const dy = (s.y - t.cy) / t.scale;
  const q = rotatePoint({ x: dx, y: dy }, -t.rotation);
  return { x: q.x + t.paperCx, y: q.y + t.paperCy };
}

/**
 * 倾角约定：tiltX/tiltY 为笔轴相对表面法线沿屏幕 X/Y 轴的倾角（度，-90..90）。
 * 用笔轴在表面上的投影方向作为笔刷朝向向量，分量取 sin(倾角)：
 * 垂直握笔时 (0,0)，倾斜越大向量越长。返回的是屏幕坐标系中的单位量级向量。
 */
export function tiltVectorScreen(tiltX, tiltY) {
  const ax = ((Number.isFinite(tiltX) ? tiltX : 0) * Math.PI) / 180;
  const ay = ((Number.isFinite(tiltY) ? tiltY : 0) * Math.PI) / 180;
  return { x: Math.sin(ax), y: Math.sin(ay) };
}

/**
 * 把设备报告的屏幕帧倾角换算到纸面帧：与落点坐标做同一个逆旋转。
 * 保存的笔画/笔刷朝向因此始终位于纸面坐标系，旋转视图后渲染会自动转回屏幕。
 */
export function tiltVectorPaper(tiltX, tiltY, rotationDeg) {
  return inverseRotateVector(tiltVectorScreen(tiltX, tiltY), rotationDeg);
}

/** 纸面帧笔刷朝向角（Canvas ellipse/line 可用，弧度，y 向下）。 */
export function brushAnglePaper(tiltX, tiltY, rotationDeg) {
  const v = tiltVectorPaper(tiltX, tiltY, rotationDeg);
  return Math.atan2(v.y, v.x);
}
