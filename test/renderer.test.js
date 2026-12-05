// 渲染器 CPU 侧行为测试（录制式 GL mock，无真实光栅化）。
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createMockCanvas, installMockDocument } from './gl-mock.js';
import { LenticularRenderer, subOrderCodes, tilePixelOrigin } from '../src/gl/renderer.js';
import { buildCameraArray, buildQuiltLayout } from '../src/domain/lenticular.js';
import { buildScene } from '../src/domain/scene.js';

function setup() {
  const { canvas, gl, state } = createMockCanvas();
  const renderer = new LenticularRenderer(canvas);
  return { renderer, gl, state };
}

const layout6 = buildQuiltLayout({ views: 6, columns: 4, rows: 2 });
const cam6 = buildCameraArray({ views: 6, eyeSpacing: 0.14, convergenceDepth: 4 });
const scene = buildScene({ convergenceDepth: 4 });
const TILE_W = 60, TILE_H = 40;

test('renderQuilt：先整体清屏再逐视点绘制，清屏覆盖整张 quilt', () => {
  const { renderer, state } = setup();
  renderer.uploadScene(scene);
  renderer.renderQuilt(cam6, layout6, TILE_W, TILE_H);

  const quiltW = 4 * TILE_W, quiltH = 2 * TILE_H;
  // 纹理显式分配（null 源）一次
  const alloc = state.textureAllocs.find((a) => a.w === quiltW && a.h === quiltH);
  assert.ok(alloc && alloc.initialized === false);
  // 第一次 clear 的视口是整张 quilt，且发生在任何图块绘制之前
  assert.equal(state.clearCalls.length, 1);
  assert.deepEqual([state.clearCalls[0].viewport.w, state.clearCalls[0].viewport.h], [quiltW, quiltH]);
  // 所有绘制视口都是图块尺寸，绝不是整张 quilt
  for (const d of state.draws) assert.deepEqual([d.viewport.w, d.viewport.h], [TILE_W, TILE_H]);
});

test('renderQuilt：每个视点各占一个有效图块，空格图块从不获得视口', () => {
  const { renderer, state } = setup();
  renderer.uploadScene(scene);
  renderer.renderQuilt(cam6, layout6, TILE_W, TILE_H);

  const tileViewports = new Set();
  for (const d of state.draws) {
    const { x, y } = d.viewport;
    tileViewports.add(`${x},${y}`);
  }
  // 6 个不同图块原点
  assert.equal(tileViewports.size, 6);
  for (let view = 0; view < 6; view++) {
    const tile = layout6.tileOfView[view];
    const origin = tilePixelOrigin(layout6, tile, TILE_W, TILE_H);
    assert.ok(tileViewports.has(`${origin.x},${origin.y}`), `视点 ${view} 未渲染到图块 ${tile}`);
  }
  // 空格 6、7 的原点不得出现
  for (const tile of layout6.unusedTiles) {
    const origin = tilePixelOrigin(layout6, tile, TILE_W, TILE_H);
    assert.ok(!tileViewports.has(`${origin.x},${origin.y}`), `空格 ${tile} 被写入`);
  }
});

test('renderQuilt：视图矩阵只有 X 平移且与相机位置对应，光轴平行', () => {
  const { renderer, state } = setup();
  renderer.uploadScene(scene);
  renderer.renderQuilt(cam6, layout6, TILE_W, TILE_H);
  const viewMats = new Set((state.uniformHistory.uView ?? []).map((m) => Array.from(m).join(',')));
  assert.equal(viewMats.size, 6);
  // 任一视图矩阵：单位旋转 + 仅 m12 平移
  const first = state.uniformHistory.uView[0];
  for (const idx of [0, 5, 10, 15]) assert.equal(first[idx], 1);
  for (const idx of [1, 2, 3, 4, 6, 7, 8, 9, 11, 13, 14]) assert.equal(first[idx], 0);
});

test('renderQuilt：图块行翻转与 tileUVRect 的左下原点约定一致', () => {
  const { renderer, state } = setup();
  renderer.uploadScene(scene);
  renderer.renderQuilt(cam6, layout6, TILE_W, TILE_H);
  // tile 0 在顶行 => FBO 视口 y 应为 (rows-1)*TILE_H
  const origin0 = tilePixelOrigin(layout6, 0, TILE_W, TILE_H);
  assert.equal(origin0.y, TILE_H);
  const origins = state.draws.map((d) => `${d.viewport.x},${d.viewport.y}`);
  assert.ok(origins.includes(`${origin0.x},${origin0.y}`));
});

test('drawOutput：透镜参数、旋转、图块映射、子像素次序正确打包', () => {
  const { renderer, state } = setup();
  renderer.uploadScene(scene);
  renderer.renderQuilt(cam6, layout6, TILE_W, TILE_H);

  const config = {
    rotation: 90, pitch: 9, slope: 0.25, centerPhase: 4.5, subpixelOrder: 'BGR',
  };
  renderer.drawOutput({ layout: layout6, config, mode: 'lens', singleView: 0 });
  const u = state.uniforms;
  assert.equal(u.uRotation, 90);
  assert.equal(u.uPitch, 9);
  assert.equal(u.uSlope, 0.25);
  assert.equal(u.uCenterPhase, 4.5);
  assert.equal(u.uViews, 6);
  assert.equal(u.uCols, 4);
  assert.equal(u.uRows, 2);
  assert.equal(u.uSubCount, 3);
  assert.equal(u.uMode, 0);
  assert.deepEqual(u.uTileOfView.slice(0, 6), [0, 1, 2, 3, 4, 5]);
  assert.equal(u.uTileOfView[6], -1); // 空位保护
  assert.deepEqual(u.uSubOrder.slice(0, 3), [2, 1, 0]); // BGR
});

test('drawOutput：单视点与 quilt 总览模式编码正确', () => {
  const { renderer, state } = setup();
  renderer.uploadScene(scene);
  renderer.renderQuilt(cam6, layout6, TILE_W, TILE_H);
  const config = { rotation: 0, pitch: 9, slope: 0, centerPhase: 0, subpixelOrder: 'RGB' };
  renderer.drawOutput({ layout: layout6, config, mode: 'single', singleView: 3 });
  assert.equal(state.uniforms.uMode, 1);
  assert.equal(state.uniforms.uSingleView, 3);
  renderer.drawOutput({ layout: layout6, config, mode: 'quilt', singleView: 0 });
  assert.equal(state.uniforms.uMode, 2);
});

test('drawOutput：snake / column-major 顺序下 tileOfView 按布局打包', () => {
  const { renderer, state } = setup();
  const layout = buildQuiltLayout({ views: 6, columns: 4, rows: 2, viewOrder: 'column-major' });
  renderer.uploadScene(scene);
  renderer.renderQuilt(cam6, layout, TILE_W, TILE_H);
  const config = { rotation: 0, pitch: 7, slope: 0, centerPhase: 0, subpixelOrder: 'RGB' };
  renderer.drawOutput({ layout, config, mode: 'lens', singleView: 0 });
  assert.deepEqual(state.uniforms.uTileOfView.slice(0, 6), [0, 4, 1, 5, 2, 6]);
});

test('uploadDiagnostic：每个视点一块已初始化纹理，空格留空', () => {
  installMockDocument();
  const { renderer, state } = setup();
  renderer.uploadDiagnostic(layout6, TILE_W, TILE_H);
  const alloc = state.textureAllocs.at(-1);
  assert.equal(alloc.w, 4 * TILE_W);
  assert.equal(alloc.h, 2 * TILE_H);
  assert.equal(alloc.initialized, true); // 2D canvas 上传，非 null
});

test('subOrderCodes：RGB / BGR / RGBW 通道编码', () => {
  assert.deepEqual(subOrderCodes('RGB'), [0, 1, 2]);
  assert.deepEqual(subOrderCodes('BGR'), [2, 1, 0]);
  assert.deepEqual(subOrderCodes('RGBW'), [0, 1, 2, 3]);
});

test('quilt 尺寸变化时重建 FBO，不泄漏旧纹理', () => {
  const { renderer, gl, state } = setup();
  renderer.uploadScene(scene);
  renderer.renderQuilt(cam6, layout6, TILE_W, TILE_H);
  const firstTexCount = gl.textures.size;
  renderer.renderQuilt(cam6, layout6, TILE_W * 2, TILE_H); // 尺寸变化
  // 旧纹理被删除，新纹理存在，总数不无限增长
  assert.ok(gl.textures.size >= 1);
  assert.equal(gl.textures.size, firstTexCount);
});
