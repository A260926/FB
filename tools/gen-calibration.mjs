// 生成六视点 / 九视点校准材料（参考期望值由领域模块直接计算）。
// 用法：node tools/gen-calibration.mjs
// 输出 fixtures/calibration-6view.json 与 fixtures/calibration-9view.json，
// 覆盖三类测试：会聚平面投影一致、图块边缘采样、屏幕旋转后的视点选择。

import { writeFile, mkdir } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import {
  buildCameraArray, projectPoint, buildQuiltLayout, tileUVRect,
  toPanelCoords, selectView, subpixelChannel, resolveDisplayPixel,
} from '../src/domain/lenticular.js';
import { CALIBRATION_PRESETS } from '../src/domain/presets.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const outDir = path.join(root, 'fixtures');

function approx(x, p = 1e-9) { return Math.abs(x) < p ? 0 : Number(x.toFixed(9)); }

function buildMaterial(preset) {
  const cam = buildCameraArray({
    views: preset.views,
    eyeSpacing: preset.camera.eyeSpacing,
    convergenceDepth: preset.camera.convergenceDepth,
    fovY: (preset.camera.fovYDeg * Math.PI) / 180,
    aspect: preset.camera.aspect,
    zNear: preset.camera.zNear,
    zFar: preset.camera.zFar,
  });
  const layout = buildQuiltLayout({
    views: preset.views, columns: preset.columns, rows: preset.rows, viewOrder: preset.viewOrder,
  });

  // 1) 会聚平面投影一致性：平面上多个点在全部视点的 NDC 必须相同。
  const depth = preset.camera.convergenceDepth;
  const probePoints = [
    [0, 0.2, -depth], [-1.2, 0.8, -depth], [1.4, -0.6, -depth], [2.2, 1.1, -depth],
  ];
  const convergence = probePoints.map((pt) => {
    const ndc = cam.cameras.map((c) => projectPoint(c, pt).map(approx));
    const first = ndc[0];
    const consistent = ndc.every((p) => p.every((v, k) => Math.abs(v - first[k]) < 1e-7));
    return { point: pt, ndcByView: ndc, consistent };
  });

  // 对照组：会聚平面前方一点，NDC 必须随视点变化（存在水平视差，且 y 不变）。
  const offPlanePoint = [0.5, 0.3, -(depth - 1.5)];
  const offPlaneNdc = cam.cameras.map((c) => projectPoint(c, offPlanePoint).map(approx));
  const noVerticalParallax = offPlaneNdc.every((p) => Math.abs(p[1] - offPlaneNdc[0][1]) < 1e-9);
  const hasHorizontalParallax = new Set(offPlaneNdc.map((p) => p[0].toFixed(6))).size > 1;

  // 2) 图块边缘采样：每个有效图块的 UV 矩形 + 半纹素内缩后的安全采样区间。
  const quiltW = preset.columns * preset.tile.width;
  const quiltH = preset.rows * preset.tile.height;
  const tiles = [];
  for (let tile = 0; tile < layout.tiles; tile++) {
    const rc = tileUVRect(layout, tile);
    const halfTex = [0.5 / quiltW, 0.5 / quiltH];
    tiles.push({
      tile,
      view: layout.viewOfTile[tile],
      valid: layout.validTiles.has(tile),
      uvRect: [approx(rc.u0), approx(rc.v0), approx(rc.u1), approx(rc.v1)],
      safeUv: [
        approx(rc.u0 + halfTex[0]), approx(rc.v0 + halfTex[1]),
        approx(rc.u1 - halfTex[0]), approx(rc.v1 - halfTex[1]),
      ],
    });
  }

  // 3) 屏幕旋转：固定一组显示像素，给出四种方向下的面板坐标与所选视点。
  const { width: W, height: H } = preset.display;
  const samplePixels = [
    [0, 0], [W - 1, 0], [0, H - 1], [W - 1, H - 1],
    [Math.floor(W / 2), Math.floor(H / 2)], [Math.floor(W / 3), Math.floor(H / 3)],
  ];
  const rotations = [0, 90, 180, 270].map((rotation) => ({
    rotation,
    pixels: samplePixels.map(([x, y]) => {
      const panel = toPanelCoords(x, y, W, H, rotation);
      const view = selectView({
        panelX: panel.x, panelY: panel.y,
        pitch: preset.lens.pitch, slope: preset.lens.slope,
        centerPhase: preset.lens.centerPhase, views: preset.views,
      });
      const sub0 = subpixelChannel(preset.lens.subpixelOrder, 0);
      return { display: [x, y], panel: [panel.x, panel.y], view, firstChannel: sub0.channel };
    }),
  }));

  // 4) 子像素次序：完整通道映射表。
  const subpixelMap = preset.lens.subpixelOrder.split('').map((_, k) => ({
    subpixel: k, channel: subpixelChannel(preset.lens.subpixelOrder, k).channel,
  }));

  // 5) 一行扫描线的视点序列（旋转 0，中间行），用于检查透镜周期性与空格保护。
  const scanY = Math.floor(H / 2);
  const scanline = [];
  for (let x = 0; x < W; x += Math.max(1, Math.floor(W / 24))) {
    const r = resolveDisplayPixel({
      displayX: x, displayY: scanY, displayW: W, displayH: H, rotation: 0,
      pitch: preset.lens.pitch, slope: preset.lens.slope,
      centerPhase: preset.lens.centerPhase, layout,
      subpixelOrder: preset.lens.subpixelOrder, subpixelIndex: 0,
    });
    scanline.push({ x, view: r.view, tile: r.tile, valid: r.valid });
  }

  return {
    id: preset.id,
    preset,
    quilt: { width: quiltW, height: quiltH, tiles: layout.tiles, unusedTiles: layout.unusedTiles },
    layout: {
      tileOfView: layout.tileOfView,
      viewOfTile: layout.viewOfTile,
      validTiles: [...layout.validTiles].sort((a, b) => a - b),
    },
    convergenceCheck: {
      convergenceDepth: depth,
      points: convergence,
      offPlane: {
        point: offPlanePoint,
        ndcByView: offPlaneNdc,
        noVerticalParallax,
        hasHorizontalParallax,
      },
    },
    tileEdgeSampling: tiles,
    rotationCheck: rotations,
    subpixelMap,
    scanline,
  };
}

await mkdir(outDir, { recursive: true });
for (const [key, preset] of Object.entries(CALIBRATION_PRESETS)) {
  const material = buildMaterial(preset);
  const file = path.join(outDir, `calibration-${key === 'six' ? '6view' : '9view'}.json`);
  await writeFile(file, JSON.stringify(material, null, 2) + '\n');
  const convOk = material.convergenceCheck.points.every((p) => p.consistent);
  console.log(`WROTE ${path.relative(root, file)} views=${preset.views} convergenceConsistent=${convOk} unused=${material.quilt.unusedTiles}`);
}
