// 不依赖浏览器的 Canvas 冒烟测试：用 Proxy 模拟 2D 上下文，
// 用三组真实仿真数据驱动全部绘制函数，验证数据形状契约与绘制路径不抛异常。
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { runSimulation, eyeFolds } from '../src/sim.mjs';
import { MATERIALS } from '../src/materials.mjs';
import { drawWaveform, drawEye, drawMse, drawCoeffs } from '../js/render.mjs';

globalThis.window = { devicePixelRatio: 1 };

function makeCtx() {
  const calls = [];
  const store = {};
  const ctx = new Proxy(store, {
    get(target, prop) {
      if (prop in target) return target[prop];
      return (...args) => { calls.push(String(prop)); };
    },
    set(target, prop, value) { target[prop] = value; return true; }
  });
  return { ctx, calls };
}

function makeCanvas(height = 240) {
  const { ctx, calls } = makeCtx();
  return {
    dataset: { height: String(height) },
    width: 0,
    height: 0,
    getBoundingClientRect: () => ({ width: 820 }),
    getContext: () => ctx,
    calls
  };
}

test('四个绘制函数在三组材料的真实数据下都能完成绘制', () => {
  for (const m of MATERIALS) {
    const r = runSimulation(m.params);
    const folds = eyeFolds(r);
    const wave = makeCanvas(280);
    const eye = makeCanvas(260);
    const mse = makeCanvas(200);
    const coef = makeCanvas(200);

    assert.doesNotThrow(() => drawWaveform(wave, r, 100));
    assert.doesNotThrow(() => drawEye(eye, folds,
      { startup: true, train: true, gap: true, decision: true }, r));
    assert.doesNotThrow(() => drawMse(mse, r));
    assert.doesNotThrow(() => drawCoeffs(coef, r));

    assert.ok(wave.calls.filter((c) => c === 'arc').length > r.stats.decisionCount,
      m.id + ' 波形图应为每个采样点画弧');
    assert.ok(eye.calls.includes('stroke'), m.id + ' 眼图应有折叠轨迹');
    assert.ok(mse.calls.includes('stroke'), m.id + ' 应画 MSE 曲线');
    assert.ok(coef.calls.includes('fillRect'), m.id + ' 应画系数柱');
  }
});

test('快照叠加路径与眼图区域过滤可用', () => {
  const r1 = runSimulation(MATERIALS[1].params);
  const r2 = runSimulation({ ...MATERIALS[1].params, phase: 1 });
  const f1 = eyeFolds(r1);
  const f2 = eyeFolds(r2);
  const wave = makeCanvas();
  const eye = makeCanvas();
  assert.doesNotThrow(() => drawWaveform(wave, r1, 0, r2));
  assert.doesNotThrow(() => drawEye(eye, f1,
    { startup: false, train: false, gap: false, decision: true }, r1, f2));

  // 只显示正式段时，折叠轨迹数应等于 decision 区域的窗数
  const decisionFolds = f1.filter((f) => f.region === 'decision').length;
  assert.ok(decisionFolds > 0);
  // 窗 m 从 decStart 到 N-2，共 N-1-decStart 个
  assert.equal(decisionFolds, r1.params.numSymbols - 1 - r1.regions.decStart);
});
