import test from 'node:test';
import assert from 'node:assert/strict';
import {
  MIN_VIEW_WIDTH,
  clampView,
  createView,
  dataToScreen,
  focusView,
  isFullView,
  panView,
  screenToData,
  zoomAtData,
} from '../src/view.js';

const plot = { left: 40, top: 10, width: 500, height: 500 };

test('全视图映射对角线与原点', () => {
  const view = createView();
  assert.equal(isFullView(view), true);
  const origin = dataToScreen(view, plot, 0, 0);
  assert.equal(origin.x, plot.left);
  assert.equal(origin.y, plot.top + plot.height);
  const unit = dataToScreen(view, plot, 1, 1);
  assert.equal(unit.x, plot.left + plot.width);
  assert.equal(unit.y, plot.top);
  const back = screenToData(view, plot, unit.x, unit.y);
  assert.ok(Math.abs(back.x - 1) < 1e-12 && Math.abs(back.y - 1) < 1e-12);
});

test('缩放围绕鼠标锚点保持不动', () => {
  const before = screenToData(createView(), plot, 320, 260);
  const view = zoomAtData(createView(), before.x, before.y, 2);
  const after = dataToScreen(view, plot, before.x, before.y);
  assert.ok(Math.abs(after.x - 320) < 1e-9);
  assert.ok(Math.abs(after.y - 260) < 1e-9);
  assert.equal(view.width, 0.5);
});

test('缩放窗口宽度被限制，且窗口不越出单位正方形', () => {
  let view = createView();
  for (let i = 0; i < 100; i += 1) view = zoomAtData(view, 1, 1, 2);
  assert.equal(view.width, MIN_VIEW_WIDTH);
  assert.ok(view.x0 <= 1 - MIN_VIEW_WIDTH + 1e-12);
  assert.ok(view.y0 <= 1 - MIN_VIEW_WIDTH + 1e-12);
  for (let i = 0; i < 100; i += 1) view = zoomAtData(view, 0, 0, 0.5);
  assert.equal(view.width, 1);
  assert.equal(view.x0, 0);
  assert.equal(view.y0, 0);
});

test('平移方向与边界钳制', () => {
  const view = zoomAtData(focusView(0.5, 0.5, 0.4), 0.5, 0.5, 1);
  const panned = panView(view, 100, 0, plot);
  assert.ok(panned.x0 < view.x0);
  const leftClamped = panView(view, -10000, 0, plot);
  assert.equal(leftClamped.x0, 1 - leftClamped.width);
  const topClamped = panView(view, 0, 10000, plot);
  assert.equal(topClamped.y0, 1 - topClamped.width);
  const rightClamped = panView(view, 10000, 0, plot);
  assert.equal(rightClamped.x0, 0);
  const bottomClamped = panView(view, 0, -10000, plot);
  assert.equal(bottomClamped.y0, 0);
});

test('focusView 以目标点为中心', () => {
  const view = focusView(0.3, 0.7, 0.2);
  assert.equal(view.width, 0.2);
  const center = dataToScreen(view, plot, 0.3, 0.7);
  assert.ok(Math.abs(center.x - (plot.left + plot.width / 2)) < 1e-9);
  assert.ok(Math.abs(center.y - (plot.top + plot.height / 2)) < 1e-9);
  assert.equal(clampView(view).width, view.width);
});
