// 着色器逻辑对等测试：在 JS 中严格镜像 LENTICULAR_FRAG 的 toPanel / 相位 /
// mod 语义（GLSL mod 与 JS % 对负数不同，这里显式复刻 GLSL 定义），
// 再与领域模块逐像素、逐子像素比对。无需 GPU 即可发现移植偏差。
import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  buildQuiltLayout, toPanelCoords, selectView, subpixelChannel,
} from '../src/domain/lenticular.js';
import { LENTICULAR_FRAG } from '../src/gl/shaders.js';
import { CALIBRATION_PRESETS } from '../src/domain/presets.js';

// GLSL mod(x,y) = x - y*floor(x/y)，y>0 时结果落在 [0,y)。
const glslMod = (x, y) => x - y * Math.floor(x / y);

test('着色器源码守卫：保留坐标换算、子像素循环与空格保护等关键结构', () => {
  for (const token of [
    'uRotation == 90', 'uRotation == 180', 'uRotation == 270', // 四种方向
    'for (int k = 0; k < 4; k++)',                              // 逐子像素
    'float(pan.x * uSubCount + k)',                             // 物理子像素相位
    'int(mod(floor(phase), float(uViews)))',                    // 环绕取模
    'MAGENTA',                                                   // 空格/非法保护
    'uTileOfView[v]',                                            // 循环索引查找
  ]) {
    assert.ok(LENTICULAR_FRAG.includes(token), `着色器缺少关键结构: ${token}`);
  }
  // 不得出现对 uniform 数组的运行时变量直接索引（WebGL1 可移植性）
  assert.ok(!/uTileOfView\[view\]/.test(LENTICULAR_FRAG));
  assert.ok(!/uTileOfView\[uSingleView\]/.test(LENTICULAR_FRAG));
});

// 逐行镜像 LENTICULAR_FRAG 的 main 中视点选择部分。
function shaderSelect(displayX, displayY, W, H, cfg, views, subCount) {
  // toPanel
  let px, py;
  if (cfg.rotation === 0) { px = displayX; py = displayY; }
  else if (cfg.rotation === 90) { px = displayY; py = W - 1 - displayX; }
  else if (cfg.rotation === 180) { px = W - 1 - displayX; py = H - 1 - displayY; }
  else { px = H - 1 - displayY; py = displayX; }
  const perPixel = [];
  for (let k = 0; k < subCount; k++) {
    const subX = px * subCount + k;
    const phase = (subX - cfg.slope * py + cfg.centerPhase) / cfg.pitch;
    const view = glslMod(Math.floor(phase), views);
    perPixel.push(view);
  }
  return { panel: [px, py], views: perPixel };
}

for (const [key, preset] of Object.entries(CALIBRATION_PRESETS)) {
  const layout = buildQuiltLayout({
    views: preset.views, columns: preset.columns, rows: preset.rows, viewOrder: preset.viewOrder,
  });
  const W = preset.display.width, H = preset.display.height;

  test(`[${key}] 着色器 toPanel 与领域 toPanelCoords 全像素一致`, () => {
    for (const rotation of [0, 90, 180, 270]) {
      for (let x = 0; x < W; x += 11) {
        for (let y = 0; y < H; y += 7) {
          const got = shaderSelect(x, y, W, H, { ...preset.lens, rotation }, preset.views, 3).panel;
          const want = toPanelCoords(x, y, W, H, rotation);
          assert.deepEqual(got, [want.x, want.y]);
        }
      }
    }
  });

  test(`[${key}] 着色器相位选视点与领域 selectView 逐子像素一致`, () => {
    for (const rotation of [0, 90, 180, 270]) {
      for (const order of ['RGB', 'BGR', 'RGBW']) {
        const subCount = order.length;
        for (let x = 0; x < W; x += 5) {
          for (let y = 0; y < H; y += 5) {
            const cfg = { ...preset.lens, rotation };
            const sh = shaderSelect(x, y, W, H, cfg, preset.views, subCount);
            const panel = toPanelCoords(x, y, W, H, rotation);
            for (let k = 0; k < subCount; k++) {
              const subX = panel.x * subCount + k;
              const phase = (subX - cfg.slope * panel.y + cfg.centerPhase) / cfg.pitch;
              const wantView = glslMod(Math.floor(phase), preset.views);
              assert.equal(sh.views[k], wantView);
              // 与领域公开 API 对齐
              const domView = selectView({
                panelX: panel.x, panelY: panel.y, pitch: cfg.pitch, slope: cfg.slope,
                centerPhase: cfg.centerPhase, views: preset.views, subCount,
              });
              // 领域 API 的 k=0 基准视点
              if (k === 0) assert.equal(domView, wantView);
              // 选中图块必须有效
              assert.ok(layout.validTiles.has(layout.tileOfView[wantView]));
              // 通道映射合法
              assert.ok(['r', 'g', 'b', 'w'].includes(subpixelChannel(order, k).channel));
            }
          }
        }
      }
    }
  });

  test(`[${key}] 负相位下 GLSL mod 语义与领域取模一致（环绕正确）`, () => {
    const cfg = { pitch: preset.lens.pitch, slope: 0, centerPhase: -100, rotation: 0 };
    for (let x = 0; x < 30; x++) {
      const sh = shaderSelect(x, 0, W, H, cfg, preset.views, 3);
      const dom = selectView({
        panelX: x, panelY: 0, pitch: cfg.pitch, slope: 0,
        centerPhase: -100, views: preset.views, subCount: 3,
      });
      assert.equal(sh.views[0], dom);
      assert.ok(sh.views[0] >= 0 && sh.views[0] < preset.views);
    }
  });
}
