import { test } from 'node:test';
import assert from 'node:assert/strict';
import { GestureTracker } from '../src/core/gesture.mjs';
import { StrokeStore } from '../src/core/strokes.mjs';
import { observationsFromRecord } from '../src/core/sampling.mjs';
import { toPaperObservation } from '../src/core/ingest.mjs';

const rec = (pointerId, x, y, extra = {}) => ({ pointerId, x, y, pointerType: 'touch', ...extra });

test('GestureTracker：单指绘制，第二指进入手势后移动不再产生采样', () => {
  const g = new GestureTracker();
  assert.deepEqual(g.down(rec(1, 100, 100)), { action: 'begin-draw', pointerId: 1 });
  assert.equal(g.move(rec(1, 110, 100)).action, 'sample');

  // 第二根手指按下 → 捏合手势开始。此时第一指已移到 (110,100)，
  // 故起始间距 = |(300,100)-(110,100)| = 190，中点 (205,100)。
  const beginGesture = g.down(rec(2, 300, 100));
  assert.equal(beginGesture.action, 'begin-gesture');
  assert.equal(g.mode, 'gesture');
  assert.equal(g.drawPointerId, null);

  // 手势期间第一根手指（原绘制指针）的移动也不是采样。
  assert.equal(g.move(rec(1, 120, 100)).action, 'gesture');
  // 双指移动到 (120,100) 与 (350,100)：间距 230 → zoom=230/190；
  // 中点 (235,100) 相对起点右移 30。
  const info = g.move(rec(2, 350, 100));
  assert.equal(info.action, 'gesture');
  assert.ok(Math.abs(info.zoom - 230 / 190) < 1e-9, `zoom=${info.zoom}`);
  assert.ok(Math.abs(info.panDx - 30) < 1e-9);
  assert.ok(Math.abs(info.rotationDelta) < 1e-9);

  // 抬起一根手指：保持手势模式，剩余手指不能立刻画线。
  assert.equal(g.up(rec(1, 120, 100)).action, 'gesture-continue');
  assert.equal(g.mode, 'gesture');
  // 只剩一根手指时无法计算捏合，移动被忽略——关键是绝不能返回 sample。
  const loneMove = g.move(rec(2, 350, 100));
  assert.notEqual(loneMove.action, 'sample');
  assert.equal(loneMove.action, 'ignore');
  // 全部抬起才回到 idle。
  assert.equal(g.up(rec(2, 350, 100)).action, 'end-all');
  assert.equal(g.mode, 'idle');
});

test('GestureTracker：鼠标单指针始终是 draw，不被手势干扰', () => {
  const g = new GestureTracker();
  g.down(rec(1, 50, 50, { pointerType: 'mouse' }));
  assert.equal(g.move(rec(1, 60, 60, { pointerType: 'mouse' })).action, 'sample');
  assert.equal(g.up(rec(1, 60, 60, { pointerType: 'mouse' })).action, 'end-draw');
});

test('端到端接线模拟：双指缩放不会被记成笔画', () => {
  // 复刻 app.mjs 的事件接线（无 DOM 部分）。
  const store = new StrokeStore();
  const gestures = new GestureTracker();
  const view = { paperW: 1000, paperH: 720, vw: 1000, vh: 720, rotation: 0, zoom: 1, panX: 0, panY: 0 };
  const pressureMode = 'device';

  const handleDown = (r) => {
    const action = gestures.down(r);
    if (action.action === 'begin-draw') {
      store.begin({ pointerId: r.pointerId, rotation: 0, brushSize: 18 });
      for (const o of observationsFromRecord({ t: r.t ?? 0, x: r.x, y: r.y, pressure: r.pressure ?? 0.5 })) {
        store.add(toPaperObservation(o, view, pressureMode, 0.55));
      }
    } else if (action.action === 'begin-gesture') {
      // 第二指落下：提交当前笔画（此后缩放移动全部丢弃）。
      store.finish('complete', 'pinch-start');
    }
  };
  const handleMove = (r) => {
    const action = gestures.move(r);
    if (action.action === 'sample' && store.active) {
      for (const o of observationsFromRecord({ t: r.t ?? 0, x: r.x, y: r.y, pressure: r.pressure ?? 0.5 })) {
        store.add(toPaperObservation(o, view, pressureMode, 0.55));
      }
    }
    // action === 'gesture' 时 app 只改 view，不碰 store。
  };
  const handleUp = (r) => {
    if (store.active && store.active.meta.pointerId === r.pointerId) {
      store.finish('complete', 'pointerup');
    }
    gestures.up(r);
  };

  // 第一指画了两个点。
  handleDown({ pointerId: 1, x: 100, y: 200, t: 0, pressure: 0.5 });
  handleMove({ pointerId: 1, x: 140, y: 205, t: 10 });
  // 第二指落下缩放。
  handleDown({ pointerId: 2, x: 400, y: 200, t: 20 });
  // 缩放过程中两根手指大量移动（包括第一指冲到画布远处）。
  handleMove({ pointerId: 1, x: 900, y: 600, t: 30 });
  handleMove({ pointerId: 2, x: 600, y: 500, t: 30 });
  handleMove({ pointerId: 1, x: 950, y: 650, t: 40 });
  handleMove({ pointerId: 2, x: 650, y: 550, t: 40 });
  // 手指抬起。
  handleUp({ pointerId: 1, x: 950, y: 650, t: 50 });
  handleUp({ pointerId: 2, x: 650, y: 550, t: 50 });

  assert.equal(store.strokes.length, 1, '缩放手势只提交了缩放前的那一笔');
  const stroke = store.strokes[0];
  assert.equal(stroke.samples.length, 2, '缩放移动没有进入笔画');
  assert.deepEqual(
    stroke.samples.map((s) => [Math.round(s.x), Math.round(s.y)]),
    [
      [100, 200],
      [140, 205],
    ],
  );
  assert.ok(!stroke.samples.some((s) => s.x > 500), '缩放轨迹没有补成长线');
});
