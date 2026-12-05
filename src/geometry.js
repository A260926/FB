// 纯几何工具：点/矩形判定、线段距离、胶囊相交与镜像变换。
// 坐标约定：刻石面坐标系，x 向右、y 向下，单位与字形轮廓一致。

export function clamp(v, lo, hi) {
  return Math.max(lo, Math.min(hi, v));
}

export function pointInRect(x, y, r) {
  return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

// 点到线段的距离
export function distancePointToSegment(px, py, x1, y1, x2, y2) {
  const dx = x2 - x1;
  const dy = y2 - y1;
  const lenSq = dx * dx + dy * dy;
  if (lenSq === 0) return Math.hypot(px - x1, py - y1);
  const t = clamp(((px - x1) * dx + (py - y1) * dy) / lenSq, 0, 1);
  return Math.hypot(px - (x1 + t * dx), py - (y1 + t * dy));
}

// 线段（带宽度，视作胶囊体）是否与矩形相交
export function capsuleIntersectsRect(a, b, width, r) {
  const half = width / 2;
  const cx = clamp((a.x + b.x) / 2, r.x, r.x + r.w);
  const cy = clamp((a.y + b.y) / 2, r.y, r.y + r.h);
  if (distancePointToSegment(cx, cy, a.x, a.y, b.x, b.y) <= half) return true;
  const corners = [
    [r.x, r.y], [r.x + r.w, r.y],
    [r.x + r.w, r.y + r.h], [r.x, r.y + r.h],
  ];
  return corners.some(([x, y]) => distancePointToSegment(x, y, a.x, a.y, b.x, b.y) <= half);
}

// 印面 -> 纸面：沿竖直中轴只镜像一次（x -> W - x），y 不变。
// 朱文/白文只改变取色区域，绝不改变这个变换，因此不会二次翻转。
export function mirrorPointX(x, y, width) {
  return { x: width - x, y };
}

export function mirrorRectX(r, width) {
  return { x: width - (r.x + r.w), y: r.y, w: r.w, h: r.h };
}

export function mirrorStroke(s, width) {
  return { ...s, rect: mirrorRectX(s.rect, width) };
}
