import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { renderScene } from '../src/core/render.mjs';
import { compileReplay, strokesAtCursor } from '../src/core/replay.mjs';
import { StrokeStore } from '../src/core/strokes.mjs';
import { toPaperObservation } from '../src/core/ingest.mjs';
import { observationsFromRecord } from '../src/core/sampling.mjs';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

/**
 * 最小 CanvasRenderingContext2D 替身：所有绘制方法为 no-op 并计数，
 * 用于在 Node 下跑通渲染管线（坐标/宽度/路径构造的真实计算），
 * 保证浏览器里不会因运行时错误白屏。
 */
function createMockCtx() {
  const calls = { fill: 0, stroke: 0, beginPath: 0, arc: 0, ellipse: 0, fillRect: 0, strokeRect: 0 };
  const target = {
    canvas: { width: 1000, height: 720 },
  };
  const noop = (...args) => {
    for (const a of args) {
      if (typeof a === 'number' && !Number.isFinite(a)) {
        throw new Error(`Canvas 调用收到非有限数值: ${args.join(', ')}`);
      }
    }
  };
  const ctx = new Proxy(target, {
    get(t, prop) {
      if (prop === 'canvas') return t.canvas;
      if (typeof prop !== 'string') return undefined;
      if (prop in calls) {
        return (...args) => {
          calls[prop] += 1;
          noop(...args);
        };
      }
      // 任何未显式计数的 Canvas 方法都按 no-op 处理（属性写入走 set 陷阱）。
      return (...args) => noop(...args);
    },
    set(t, prop, value) {
      t[prop] = value;
      return true;
    },
  });
  return { ctx, calls };
}

test('renderScene 对回放各游标与全部开关组合不抛错且产出绘制调用', async () => {
  const script = JSON.parse(await readFile(path.join(root, 'fixtures', 'replay-events.json'), 'utf8'));
  const compiled = compileReplay(script);

  const optionSets = [
    { showSmooth: true, showPoints: false, showTilt: false, grid: 'mi' },
    { showSmooth: false, showPoints: true, showTilt: true, grid: 'grid' },
    { showSmooth: true, showPoints: true, showTilt: true, grid: 'none' },
  ];

  for (const rotation of [0, 90, 180, 270]) {
    const compiledR = rotation === 0 ? compiled : compileReplay(script, { rotation });
    for (const options of optionSets) {
      for (const cursor of [0, 6, 7, 10, 11, 12]) {
        const { ctx, calls } = createMockCtx();
        const strokes = strokesAtCursor(compiledR, cursor);
        const entry = cursor >= 0 ? compiledR.flat[cursor] : null;
        assert.doesNotThrow(() => {
          renderScene(ctx, {
            vw: 900, vh: 640,
            paperW: compiledR.view.paperW,
            paperH: compiledR.view.paperH,
            rotation: compiledR.view.rotation,
            zoom: 1.1, panX: 4, panY: -3,
            strokes,
            options,
            highlight: entry ? { strokeIndex: entry.strokeIndex, sampleIndex: entry.sampleIndex } : null,
          });
        }, `rotation=${rotation} options=${JSON.stringify(options)} cursor=${cursor}`);
        assert.ok(calls.beginPath > 0, '应当构造路径');
        assert.ok(calls.fill + calls.stroke > 0, '应当有绘制输出');
      }
    }
  }
});

test('renderScene 处理空笔画、单点笔画与进行中笔画', () => {
  const { ctx } = createMockCtx();
  assert.doesNotThrow(() => renderScene(ctx, { vw: 800, vh: 600, strokes: [], options: {} }));

  const store = new StrokeStore();
  store.begin({ brushSize: 18, color: '#1c1917', rotation: 0 });
  const view = { paperW: 1000, paperH: 720, vw: 800, vh: 600, rotation: 0, zoom: 1 };
  store.add(toPaperObservation(observationsFromRecord({ t: 0, x: 400, y: 300, pressure: 0.7 })[0], view));
  const active = store.active.toRenderStroke();
  assert.equal(active.samples.length, 1);
  assert.doesNotThrow(() => renderScene(ctx, {
    vw: 800, vh: 600, strokes: [active], options: { showSmooth: true, showTilt: true, showPoints: true, grid: 'mi' },
  }));

  const dot = store.finish('complete', 'pointerup');
  const { ctx: ctx2 } = createMockCtx();
  assert.doesNotThrow(() => renderScene(ctx2, { vw: 800, vh: 600, strokes: [dot], options: { showSmooth: true } }));
});
