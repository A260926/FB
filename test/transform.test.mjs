import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  PAPER_W,
  PAPER_H,
  normalizeDeg,
  paperToScreen,
  screenToPaper,
  tiltVectorScreen,
  tiltVectorPaper,
  rotationComponents,
} from '../src/core/transform.mjs';

const baseView = (over = {}) => ({
  paperW: PAPER_W,
  paperH: PAPER_H,
  vw: 1000,
  vh: 720,
  rotation: 0,
  zoom: 1,
  panX: 0,
  panY: 0,
  ...over,
});

const approx = (actual, expected, eps = 1e-9) => {
  assert.ok(
    Math.abs(actual - expected) <= eps,
    `expected ${actual} ≈ ${expected} (eps ${eps})`,
  );
};

test('rotation normalization and matrix convention', () => {
  assert.equal(normalizeDeg(90), 90);
  assert.equal(normalizeDeg(-90), 270);
  assert.equal(normalizeDeg(360), 0);
  assert.equal(normalizeDeg(NaN), 0);
  // 90° 顺时针：纸面右方向 (1,0) 映射到屏幕下方向 (0,1)。
  // 1000x720 视口容纳旋转后的 720x1000 纸面，fit scale = 0.72。
  const m = rotationComponents(90);
  approx(m.cos, 0);
  approx(m.sin, 1);
  const right = paperToScreen({ x: PAPER_W / 2 + 100, y: PAPER_H / 2 }, baseView({ rotation: 90 }));
  const center = paperToScreen({ x: PAPER_W / 2, y: PAPER_H / 2 }, baseView({ rotation: 90 }));
  approx(right.x - center.x, 0, 1e-6);
  approx(right.y - center.y, 72, 1e-6);
});

test('rotation 0 is identity landing (rotation before)', () => {
  const view = baseView({ rotation: 0 });
  // 1000x720 纸面在 1000x720 视口、0° 时 fit=1，中心重合。
  for (const p of [
    { x: 120, y: 300 },
    { x: 700, y: 250 },
    { x: 999, y: 719 },
  ]) {
    const s = paperToScreen(p, view);
    approx(s.x, p.x);
    approx(s.y, p.y);
    const back = screenToPaper(s, view);
    approx(back.x, p.x);
    approx(back.y, p.y);
  }
});

test('rotation 90 landing point is converted and round-trips (rotation after)', () => {
  const view90 = baseView({ rotation: 90 });
  // 90° 时纸面宽高互换：fit = min(1000/720, 720/1000) = 0.72。
  // 取纸面点 P=(700,250)，相对纸面中心 (500,360) 的 q=(200,-110)。
  // M(90)·q = (110, 200)；屏幕中心 (500,360)，scale 0.72。
  const P = { x: 700, y: 250 };
  const S = paperToScreen(P, view90);
  approx(S.x, 500 + 0.72 * 110, 1e-9); // 579.2
  approx(S.y, 360 + 0.72 * 200, 1e-9); // 504

  // 同一物理屏幕落点 S 在旋转 90 视图下被反算回纸面 P。
  const back = screenToPaper(S, view90);
  approx(back.x, P.x, 1e-9);
  approx(back.y, P.y, 1e-9);

  // 旋转回 0° 后，保存的纸面坐标 P 落在它“本来”的位置 (700,250)。
  const S0 = paperToScreen(P, baseView({ rotation: 0 }));
  approx(S0.x, 700);
  approx(S0.y, 250);

  // 关键不变量：无论旋转多少度，screenToPaper→paperToScreen 闭合。
  for (const deg of [0, 90, 180, 270, 45, -37]) {
    const v = baseView({ rotation: deg, zoom: 1.3, panX: 12, panY: -8 });
    const screen = { x: 333.7, y: 481.2 };
    const paper = screenToPaper(screen, v);
    const again = paperToScreen(paper, v);
    approx(again.x, screen.x, 1e-8);
    approx(again.y, screen.y, 1e-8);
  }
});

test('saved strokes stay in paper coordinates across rotation (data untouched)', () => {
  const stroke = { id: 'x', samples: [{ x: 700, y: 250, p: 0.6, tx: 0, ty: 45 }] };
  const before = JSON.stringify(stroke);
  for (const deg of [0, 90, 180, 270]) {
    // 渲染换算只读取数据，不修改。
    paperToScreen(stroke.samples[0], baseView({ rotation: deg }));
  }
  assert.equal(JSON.stringify(stroke), before);
});

test('tilt brush orientation converts with the same inverse rotation', () => {
  // 屏幕帧倾角 (tiltX=0, tiltY=45) → 屏幕倾侧向量 (0, sin45°)。
  const vs = tiltVectorScreen(0, 45);
  approx(vs.x, 0, 1e-12);
  approx(vs.y, Math.sin(Math.PI / 4), 1e-12);

  // 旋转 0°：纸面朝向与屏幕一致。
  const vp0 = tiltVectorPaper(0, 45, 0);
  approx(vp0.x, 0, 1e-12);
  approx(vp0.y, Math.SQRT1_2, 1e-12);

  // 画布顺时针转 90° 显示后，屏幕上向下的倾侧方向在纸面帧中变为向右：
  // v_paper = M(-90)·(0, s) = (s, 0)。
  const vp90 = tiltVectorPaper(0, 45, 90);
  approx(vp90.x, Math.SQRT1_2, 1e-12);
  approx(vp90.y, 0, 1e-12);

  // 正向旋转回去应还原屏幕向量（渲染时 ctx.rotate 用同一矩阵）。
  const back = {
    x: Math.cos(Math.PI / 2) * vp90.x - Math.sin(Math.PI / 2) * vp90.y,
    y: Math.sin(Math.PI / 2) * vp90.x + Math.cos(Math.PI / 2) * vp90.y,
  };
  approx(back.x, vs.x, 1e-12);
  approx(back.y, vs.y, 1e-12);

  // 垂直握笔（tilt=0）任何旋转下朝向向量都是 0，不会产生 NaN。
  const vertical = tiltVectorPaper(0, 0, 90);
  assert.ok(Number.isFinite(vertical.x) && Number.isFinite(vertical.y));
  approx(vertical.x, 0);
  approx(vertical.y, 0);
});

test('tilt conversion for 180° flips both components', () => {
  const vp = tiltVectorPaper(30, -20, 180);
  const vs = tiltVectorScreen(30, -20);
  approx(vp.x, -vs.x, 1e-12);
  approx(vp.y, -vs.y, 1e-12);
});
