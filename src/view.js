/**
 * 纯视图变换：数据坐标 [0,1]² ↔ 像素坐标。
 * 绘图区始终是正方形，因此横向与纵向的缩放倍数一致，几何不失真。
 */

export const MIN_VIEW_WIDTH = 0.015;
export const MAX_VIEW_WIDTH = 1;

export function createView() {
  return { x0: 0, y0: 0, width: 1 };
}

export function clampView(view) {
  const width = Math.min(MAX_VIEW_WIDTH, Math.max(MIN_VIEW_WIDTH, view.width));
  return {
    x0: Math.min(Math.max(view.x0, 0), 1 - width),
    y0: Math.min(Math.max(view.y0, 0), 1 - width),
    width,
  };
}

export function isFullView(view) {
  return view.width >= MAX_VIEW_WIDTH - 1e-12 && view.x0 <= 1e-12 && view.y0 <= 1e-12;
}

/**
 * 以数据坐标 (anchorX, anchorY) 为不动点缩放。
 * factor > 1 放大，factor < 1 缩小。
 */
export function zoomAtData(view, anchorX, anchorY, factor) {
  const nextWidth = Math.min(
    MAX_VIEW_WIDTH,
    Math.max(MIN_VIEW_WIDTH, view.width / factor),
  );
  const relX = (anchorX - view.x0) / view.width;
  const relY = (anchorY - view.y0) / view.width;
  return clampView({
    x0: anchorX - relX * nextWidth,
    y0: anchorY - relY * nextWidth,
    width: nextWidth,
  });
}

/**
 * 按屏幕像素位移平移视图。拖动内容向右，视图窗口向左。
 */
export function panView(view, dxPixels, dyPixels, plot) {
  return clampView({
    x0: view.x0 - (dxPixels / plot.width) * view.width,
    y0: view.y0 + (dyPixels / plot.height) * view.width,
    width: view.width,
  });
}

export function dataToScreen(view, plot, x, y) {
  return {
    x: plot.left + ((x - view.x0) / view.width) * plot.width,
    y: plot.top + plot.height - ((y - view.y0) / view.width) * plot.height,
  };
}

export function screenToData(view, plot, sx, sy) {
  return {
    x: view.x0 + ((sx - plot.left) / plot.width) * view.width,
    y: view.y0 + ((plot.top + plot.height - sy) / plot.height) * view.width,
  };
}

/**
 * 与窗口尺寸无关的缩放比例。窗口越窄，放大倍数越高。
 */
export function zoomFactor(view) {
  return 1 / view.width;
}

export function visibleRange(view) {
  return { x0: view.x0, x1: view.x0 + view.width, y0: view.y0, y1: view.y0 + view.width };
}

/**
 * 把视图定位到某个数据点附近，width 为希望看到的窗口宽度。
 */
export function focusView(x, y, width = 0.18) {
  const w = Math.min(MAX_VIEW_WIDTH, Math.max(MIN_VIEW_WIDTH, width));
  return clampView({ x0: x - w / 2, y0: y - w / 2, width: w });
}
