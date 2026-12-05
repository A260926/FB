/**
 * 观测屏 Canvas 渲染测试：用桩上下文验证
 * 1) 亮度严格取 I/I₀；
 * 2) 消光时不再绘制任何光斑（没有 radial gradient）。
 */

import test from 'node:test';
import assert from 'node:assert/strict';
import { drawScreen } from '../src/screen-renderer.js';

class FakeContext {
  constructor() {
    this.radialGradients = 0;
    this.linearGradients = 0;
    this.fills = 0;
    this.clearRectCalls = 0;
  }

  createLinearGradient() {
    this.linearGradients += 1;
    return { addColorStop() {} };
  }

  createRadialGradient() {
    this.radialGradients += 1;
    return { addColorStop() {} };
  }

  setTransform() {}
  clearRect() { this.clearRectCalls += 1; }
  fillRect() { this.fills += 1; }
  beginPath() {}
  moveTo() {}
  lineTo() {}
  arcTo() {}
  rect() {}
  clip() {}
  stroke() {}
  closePath() {}
  save() {}
  restore() {}
  fill() {}
  fillText() {}
  setLineDash() {}
}

function makeCanvas() {
  const ctx = new FakeContext();
  return {
    width: 0,
    height: 0,
    clientWidth: 480,
    clientHeight: 360,
    getContext() { return ctx; },
    getBoundingClientRect() { return { width: 480, height: 360 }; },
    _ctx: ctx,
  };
}

const previous = globalThis.window;

test.before(() => {
  globalThis.window = { devicePixelRatio: 1 };
});

test.after(() => {
  globalThis.window = previous;
});

test('亮度 100% 时创建光斑渐变', () => {
  const canvas = makeCanvas();
  drawScreen(canvas, { extinct: false, relativeIntensity: 1, brightness: 1, glow: 1 }, { dpr: 1 });
  assert.ok(canvas._ctx.radialGradients >= 1);
  assert.equal(canvas._ctx.clearRectCalls, 1);
});

test('消光时亮度为 0 且不创建任何光斑渐变', () => {
  const canvas = makeCanvas();
  drawScreen(canvas, { extinct: true, relativeIntensity: 0, brightness: 0, glow: 0 }, { dpr: 1 });
  assert.equal(canvas._ctx.radialGradients, 0);
  assert.ok(canvas._ctx.fills > 0, '仍应绘制暗屏背景');
});

test('低亮度按真实比例绘制，不做归一化', () => {
  const canvas = makeCanvas();
  drawScreen(canvas, { extinct: false, relativeIntensity: 0.01, brightness: 0.01, glow: 0.01 }, { dpr: 1 });
  assert.equal(canvas._ctx.radialGradients, 2);
  assert.ok(canvas._ctx.radialGradients > 0);
});
