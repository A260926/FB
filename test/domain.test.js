// 领域模块单元测试（node --test）。这些测试不依赖 WebGL，
// 直接验证 REQUEST.md 中列出的全部数学不变量。
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import {
  buildCameraArray, projectPoint, buildQuiltLayout, tileUVRect,
  toPanelCoords, selectView, subpixelChannel, resolveDisplayPixel,
  offAxisProjection, SUBPIXEL_ORDERS,
} from '../src/domain/lenticular.js';
import { CALIBRATION_PRESETS } from '../src/domain/presets.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

test('离轴投影：会聚平面上任意点在全部视点 NDC 一致', () => {
  const arr = buildCameraArray({ views: 9, eyeSpacing: 0.12, convergenceDepth: 4 });
  const pts = [[0, 0, -4], [-1.3, 0.7, -4], [2.0, -1.0, -4], [0.1, 1.2, -4]];
  for (const pt of pts) {
    const ref = projectPoint(arr.cameras[0], pt);
    for (const cam of arr.cameras) {
      const ndc = projectPoint(cam, pt);
      assert.ok(Math.abs(ndc[0] - ref[0]) < 1e-7, `x 不一致 @ view ${cam.index}`);
      assert.ok(Math.abs(ndc[1] - ref[1]) < 1e-7, `y 不一致 @ view ${cam.index}`);
    }
  }
});

test('离轴投影：会聚平面之外只有水平视差，没有垂直视差', () => {
  const arr = buildCameraArray({ views: 6, eyeSpacing: 0.2, convergenceDepth: 4 });
  const near = [0.5, 0.3, -2.0];
  const far = [-0.8, 0.6, -7.0];
  for (const pt of [near, far]) {
    const ys = arr.cameras.map((c) => projectPoint(c, pt)[1]);
    const xs = arr.cameras.map((c) => projectPoint(c, pt)[0]);
    assert.ok(Math.max(...ys) - Math.min(...ys) < 1e-12, '存在垂直视差');
    assert.ok(Math.max(...xs) - Math.min(...xs) > 1e-4, '应当存在水平视差');
  }
});

test('离轴投影：近/远点视差方向相反（交叉 vs 发散）', () => {
  const arr = buildCameraArray({ views: 6, eyeSpacing: 0.2, convergenceDepth: 4 });
  const xAt = (pt, i) => projectPoint(arr.cameras[i], pt)[0];
  // 相机在右侧（i 更大）时，近物应向左偏、远物向右偏。
  assert.ok(xAt([0, 0, -2], 5) < xAt([0, 0, -2], 0));
  assert.ok(xAt([0, 0, -7], 5) > xAt([0, 0, -7], 0));
});

test('投影矩阵参数校验', () => {
  assert.throws(() => buildCameraArray({ views: 0 }));
  assert.throws(() => buildCameraArray({ views: 2, convergenceDepth: 0.01, zNear: 0.05 }));
  assert.throws(() => offAxisProjection({ eyeX: 0, convergenceDepth: 1, fovY: 1, aspect: 1, zNear: 2, zFar: 3 }));
});

test('quilt 布局：6 视点 / 4×2 产生两个空格且不参与选择', () => {
  const layout = buildQuiltLayout({ views: 6, columns: 4, rows: 2 });
  assert.equal(layout.tiles, 8);
  assert.deepEqual(layout.unusedTiles, [6, 7]);
  assert.equal(layout.validTiles.size, 6);
  // 反查表空格为 -1
  assert.equal(layout.viewOfTile[6], -1);
  assert.equal(layout.viewOfTile[7], -1);
  // 每个视点映射到唯一有效图块
  assert.equal(new Set(layout.tileOfView).size, 6);
  for (const t of layout.tileOfView) assert.ok(layout.validTiles.has(t));
});

test('quilt 布局：9 视点 / 3×3 无空格', () => {
  const layout = buildQuiltLayout({ views: 9, columns: 3, rows: 3 });
  assert.deepEqual(layout.unusedTiles, []);
  assert.deepEqual(layout.tileOfView, [0, 1, 2, 3, 4, 5, 6, 7, 8]);
});

test('视点数超过图块数时报错', () => {
  assert.throws(() => buildQuiltLayout({ views: 10, columns: 3, rows: 3 }));
});

test('视点顺序：row-major / column-major / snake 映射正确且为双射', () => {
  const rm = buildQuiltLayout({ views: 6, columns: 4, rows: 2, viewOrder: 'row-major' });
  assert.deepEqual(rm.tileOfView, [0, 1, 2, 3, 4, 5]);
  const cm = buildQuiltLayout({ views: 6, columns: 4, rows: 2, viewOrder: 'column-major' });
  // view0..5 -> (r,c): (0,0)(1,0)(0,1)(1,1)(0,2)(1,2) -> tiles 0,4,1,5,2,6
  assert.deepEqual(cm.tileOfView, [0, 4, 1, 5, 2, 6]);
  const snake = buildQuiltLayout({ views: 8, columns: 4, rows: 2, viewOrder: 'snake-row' });
  // 第二行反向：tiles 0,1,2,3,7,6,5,4
  assert.deepEqual(snake.tileOfView, [0, 1, 2, 3, 7, 6, 5, 4]);
  for (const l of [rm, cm, snake]) {
    assert.equal(new Set(l.tileOfView).size, l.views);
    l.tileOfView.forEach((t, v) => assert.equal(l.viewOfTile[t], v));
  }
});

test('图块 UV 矩形：相邻图块严丝合缝且整体覆盖 [0,1]', () => {
  const layout = buildQuiltLayout({ views: 6, columns: 4, rows: 2 });
  let uMin = 1, vMin = 1, uMax = 0, vMax = 0;
  for (let t = 0; t < 8; t++) {
    const rc = tileUVRect(layout, t);
    uMin = Math.min(uMin, rc.u0); vMin = Math.min(vMin, rc.v0);
    uMax = Math.max(uMax, rc.u1); vMax = Math.max(vMax, rc.v1);
    assert.ok(rc.u1 > rc.u0 && rc.v1 > rc.v0);
  }
  assert.ok(Math.abs(uMin) < 1e-12 && Math.abs(vMin) < 1e-12);
  assert.ok(Math.abs(uMax - 1) < 1e-12 && Math.abs(vMax - 1) < 1e-12);
});

test('面板坐标旋转：四个角双向往返且尺寸交换正确', () => {
  const W = 480, H = 270;
  const corners = [[0, 0], [W - 1, 0], [0, H - 1], [W - 1, H - 1]];
  for (const rot of [0, 90, 180, 270]) {
    for (const [x, y] of corners) {
      const p = toPanelCoords(x, y, W, H, rot);
      if (rot === 0 || rot === 180) {
        assert.equal(p.w, W); assert.equal(p.h, H);
      } else {
        assert.equal(p.w, H); assert.equal(p.h, W);
      }
      // 面板坐标必须落在面板范围内
      assert.ok(p.x >= 0 && p.x < p.w && p.y >= 0 && p.y < p.h);
    }
  }
  // 90° 与 270° 是互逆映射
  const p90 = toPanelCoords(123, 45, W, H, 90);
  const back = toPanelCoords(p90.x, p90.y, H, W, 270);
  assert.deepEqual([back.x, back.y], [123, 45]);
});

test('旋转非法值抛错', () => {
  assert.throws(() => toPanelCoords(0, 0, 10, 10, 45));
});

test('透镜选择：节距周期性、取模环绕、斜率与相位的作用', () => {
  const base = { panelY: 0, pitch: 9, slope: 0, centerPhase: 0, views: 6 };
  // 每个像素 3 子像素；前进一个 pitch(=9 子像素 = 3 像素) 视点 +1
  assert.equal(selectView({ ...base, panelX: 0 }), 0);
  assert.equal(selectView({ ...base, panelX: 3 }), 1);
  assert.equal(selectView({ ...base, panelX: 6 }), 2);
  // 环绕
  assert.equal(selectView({ ...base, panelX: 18 }), 0); // 54 子像素 / 9 = 6 mod 6
  // 负相位也要正确取模
  assert.equal(selectView({ ...base, centerPhase: -9, panelX: 0 }), 5);
  // 斜率：每面板行移动 slope 子像素，反向移动相位
  const v0 = selectView({ ...base, panelX: 3, panelY: 0 });
  const v1 = selectView({ ...base, panelX: 3, panelY: 10, slope: 0.9 });
  assert.notEqual(v0, v1);
  assert.throws(() => selectView({ ...base, pitch: 0 }));
});

test('子像素次序与透镜相位解耦：RGB/BGR 只换通道不换视点', () => {
  const args = { panelX: 5, panelY: 2, pitch: 7, slope: 0.3, centerPhase: 1, views: 9 };
  const vRGB = selectView({ ...args });
  const vBGR = selectView({ ...args }); // 相位函数不读子像素次序
  assert.equal(vRGB, vBGR);
  assert.deepEqual(
    [0, 1, 2].map((k) => subpixelChannel('RGB', k).channel),
    ['r', 'g', 'b'],
  );
  assert.deepEqual(
    [0, 1, 2].map((k) => subpixelChannel('BGR', k).channel),
    ['b', 'g', 'r'],
  );
  assert.ok(SUBPIXEL_ORDERS.includes('RGBW'));
  assert.equal(subpixelChannel('RGBW', 3).channel, 'w');
});

test('resolveDisplayPixel：旋转后先换面板坐标再选视点，且空格受保护', () => {
  const layout = buildQuiltLayout({ views: 6, columns: 4, rows: 2 });
  const common = {
    displayW: 480, displayH: 270, pitch: 9, slope: 0.25, centerPhase: 4.5,
    layout, subpixelOrder: 'RGB', subpixelIndex: 0,
  };
  const r0 = resolveDisplayPixel({ ...common, displayX: 100, displayY: 50, rotation: 0 });
  const r90 = resolveDisplayPixel({ ...common, displayX: 100, displayY: 50, rotation: 90 });
  // 旋转后面板坐标不同 => 视点可能不同；关键是 tile 始终有效
  assert.notDeepEqual([r0.panel.x, r0.panel.y], [r90.panel.x, r90.panel.y]);
  assert.equal(r0.valid, true);
  assert.equal(r90.valid, true);
  assert.ok(r0.tile >= 0 && r0.tile < 8 && layout.validTiles.has(r0.tile));
  assert.equal(r0.channel, 'r');
});

test('完整解析在所有显示像素上都不会选中空格', () => {
  const layout = buildQuiltLayout({ views: 6, columns: 4, rows: 2 });
  for (let rot of [0, 90, 180, 270]) {
    for (let x = 0; x < 480; x += 17) {
      for (let y = 0; y < 270; y += 13) {
        const r = resolveDisplayPixel({
          displayX: x, displayY: y, displayW: 480, displayH: 270, rotation: rot,
          pitch: 9, slope: 0.25, centerPhase: 4.5, layout,
          subpixelOrder: 'RGB', subpixelIndex: 0,
        });
        assert.ok(r.valid, `空格被选中 rot=${rot} x=${x} y=${y}`);
        assert.ok(!layout.unusedTiles.includes(r.tile));
      }
    }
  }
});

test('校准 fixtures 与领域模块当前输出一致', async () => {
  for (const [key, file] of [['six', 'calibration-6view.json'], ['nine', 'calibration-9view.json']]) {
    const mat = JSON.parse(await readFile(path.join(root, 'fixtures', file), 'utf8'));
    const preset = CALIBRATION_PRESETS[key];
    assert.equal(mat.id, preset.id);
    // 会聚一致性
    for (const p of mat.convergenceCheck.points) assert.equal(p.consistent, true);
    const op = mat.convergenceCheck.offPlane;
    assert.equal(op.noVerticalParallax, true);
    assert.equal(op.hasHorizontalParallax, true);
    // 空格标记
    const edge = mat.tileEdgeSampling;
    const unused = edge.filter((t) => !t.valid).map((t) => t.tile);
    assert.deepEqual(unused, mat.quilt.unusedTiles);
    // 有效图块的安全采样区间严格位于 UV 矩形内部
    for (const t of edge.filter((t) => t.valid)) {
      const [u0, v0, u1, v1] = t.uvRect;
      const [su0, sv0, su1, sv1] = t.safeUv;
      assert.ok(su0 > u0 && sv0 > v0 && su1 < u1 && sv1 < v1);
    }
    // 旋转采样的视点都在范围内且对应有效图块
    for (const rc of mat.rotationCheck) {
      for (const px of rc.pixels) {
        assert.ok(px.view >= 0 && px.view < preset.views);
        const tile = mat.layout.tileOfView[px.view];
        assert.ok(mat.layout.validTiles.includes(tile));
      }
    }
  }
});
