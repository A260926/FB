// 生成浏览器工作台使用的离线夹具 fixtures/workbench.json。
//
// 几何设计：
//  - 一条沿 x 方向的折面纸带，x=50 处有铰链折角；
//  - 纸带沿 y=0 分成两个裁片，A 在 y<0 侧、B 在 y>0 侧；
//  - 两侧在同一条三维接缝曲线上，但各自使用不同的采样站：
//    A 侧接缝站 [0,25,50,75,100]，B 侧 [0,50,100] —— 采样密度不同，
//    对位只能按弧长，不能按顶点序号；
//  - 第三个裁片是双曲率鞍面网格，内在等边长展开必然出现负面积三角形，
//    作为“会翻转的锚点例子”。
//
// 运行：node tools/generate-fixtures.mjs
// 参考值由 src/ 下的生产算法直接算出并写入 JSON，测试独立重算比对。

import { writeFile, mkdir } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { buildMesh } from '../src/mesh.js';
import { flattenIntrinsic, applyAnchorPose, edgeLengthReport } from '../src/flatten.js';
import { makeSeamFromPaths, seamCorrespondence } from '../src/panel.js';
import { cumulativeLengths } from '../src/curve.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const HINGE = 50;
const SLOPE = 0.6;
const WIDTH = 20;

// 接缝与整条纸带共用的高度函数：x<=50 平面，x>50 绕铰链折起。
function zfold(x) {
  return x <= HINGE ? 0 : SLOPE * (x - HINGE);
}

function buildStripPanel(prefix, stations, railY, vertices, triangles) {
  const base = vertices.length;
  const seam = [];
  const outer = [];
  for (const x of stations) {
    seam.push(vertices.length);
    vertices.push([x, 0, zfold(x)]);
  }
  for (const x of stations) {
    outer.push(vertices.length);
    vertices.push([x, railY, zfold(x)]);
  }
  // 每个站间四边形拆成两个三角形，平面段法向保持 +z 手性。
  const triStart = triangles.length;
  for (let i = 0; i < stations.length - 1; i++) {
    const s0 = seam[i];
    const s1 = seam[i + 1];
    const o0 = outer[i];
    const o1 = outer[i + 1];
    if (railY < 0) {
      triangles.push([s0, o0, s1], [s1, o0, o1]);
    } else {
      triangles.push([s0, s1, o0], [s1, o1, o0]);
    }
  }
  return { seam, outer, first: base, triStart, triCount: triangles.length - triStart };
}

// 负曲率扇形：中心顶点 O 的各三角形面角之和 > 360°，
// 内在等边长展开绕 O 生长一周后无法闭合，最后一个三角形必然出现负面积。
// 这是“会翻转的锚点例子”：锚点固定 O 与第一个环点，翻转由几何本身决定。
function buildFlipFan(vertices, triangles) {
  const R = 10;
  const m = 6;
  const h = 6;
  const center = vertices.length;
  vertices.push([0, 0, 0]);
  const ring = [];
  for (let i = 0; i < m; i++) {
    const ang = (i / m) * Math.PI * 2;
    ring.push(vertices.length);
    // 环点交替上下，保证中心面角和明显超过一周。
    vertices.push([R * Math.cos(ang), R * Math.sin(ang), i % 2 === 0 ? h : -h]);
  }
  const start = triangles.length;
  for (let i = 0; i < m; i++) {
    triangles.push([center, ring[i], ring[(i + 1) % m]]);
  }
  return { center, ring, start, count: triangles.length - start };
}

const vertices = [];
const triangles = [];

const stationsA = [0, 25, 50, 75, 100];
const stationsB = [0, 50, 100];
const panelA = buildStripPanel('A', stationsA, -WIDTH, vertices, triangles);
const rangeA = [panelA.triStart, panelA.triStart + panelA.triCount];
const panelB = buildStripPanel('B', stationsB, WIDTH, vertices, triangles);
const rangeB = [panelB.triStart, panelB.triStart + panelB.triCount];
const fanInfo = buildFlipFan(vertices, triangles);
const rangeS = [rangeB[1], triangles.length];

const range = ([lo, hi]) => Array.from({ length: hi - lo }, (_, k) => lo + k);
const trisA = range(rangeA);
const trisB = range(rangeB);
const trisFan = range(rangeS);

const mesh = buildMesh(vertices, triangles);

// 两个纸带裁片的默认锚点：各自接缝起点 + 外缘起点（间距 20）。
const anchorsA = [panelA.seam[0], panelA.outer[0]];
const anchorsB = [panelB.seam[0], panelB.outer[0]];
// 翻转扇形锚点取中心 O 与第一个环点，固定后绕 O 生长，闭合处翻转。
const anchorsFan = [fanInfo.center, fanInfo.ring[0]];

function panelSummary(id, name, tris, anchors, materialSide, expectFlip) {
  const intrinsic = flattenIntrinsic(mesh, tris, anchors);
  const pose = applyAnchorPose(intrinsic, [0, 0], [
    Math.hypot(
      intrinsic.positions.get(anchors[1])[0] - intrinsic.positions.get(anchors[0])[0],
      intrinsic.positions.get(anchors[1])[1] - intrinsic.positions.get(anchors[0])[1],
    ),
    0,
  ]);
  const edges = edgeLengthReport(mesh, tris, pose.positions);
  const lenRatios = edges.map((e) => e.ratio);
  return {
    intrinsic,
    pose,
    def: {
      id,
      name,
      triangles: tris,
      anchors,
      materialSide,
      expectFlip,
      colorFront: id === 'A' ? '#2f6fdd' : id === 'B' ? '#1f9d6b' : '#b0651f',
      colorBack: id === 'A' ? '#9db8ef' : id === 'B' ? '#9fdcc2' : '#e3b58c',
    },
    reference: {
      triCount: tris.length,
      negativeAreaCount: intrinsic.triReport.filter((r) => r.flip).length,
      conflictCount: intrinsic.triReport.filter((r) => r.conflict).length,
      minEdgeRatio: Math.min(...lenRatios),
      maxEdgeRatio: Math.max(...lenRatios),
      signedAreas: intrinsic.triReport.map((r) => Number(r.signedArea2.toFixed(9))),
    },
  };
}

const sumA = panelSummary('A', '左侧裁片（密采样接缝）', trisA, anchorsA, 'front', false);
const sumB = panelSummary('B', '右侧裁片（疏采样接缝）', trisB, anchorsB, 'front', false);
const sumS = panelSummary('S', '翻转扇形裁片（负曲率示例）', trisFan, anchorsFan, 'front', true);

// 接缝：两侧是同一物理折线的独立顶点链。
const seam = makeSeamFromPaths(mesh, 'A', 'B', panelA.seam, panelB.seam);
const corrTable = [];
for (const sA of seam.cumA) {
  const c = seamCorrespondence(seam, sA);
  corrTable.push({
    sA: Number(sA.toFixed(9)),
    t: Number(c.t.toFixed(9)),
    sB: Number(c.sB.toFixed(9)),
    pointA: c.pointA.map((x) => Number(x.toFixed(9))),
    pointB: c.pointB.map((x) => Number(x.toFixed(9))),
    coincide: distance3(c.pointA, c.pointB) < 1e-9,
  });
}

function distance3(a, b) {
  return Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

const fixture = {
  version: 1,
  units: 'mm',
  generatedBy: 'tools/generate-fixtures.mjs',
  mesh: { vertices, triangles },
  panels: [sumA.def, sumB.def, sumS.def],
  seams: [
    {
      id: seam.id,
      panelA: 'A',
      panelB: 'B',
      pathA: seam.pathA,
      pathB: seam.pathB,
      lengthA: Number(seam.lengthA.toFixed(9)),
      lengthB: Number(seam.lengthB.toFixed(9)),
    },
  ],
  reference: {
    seamLength: Number(seam.lengthA.toFixed(9)),
    seamSamplesA: cumulativeLengths(seam.pointsA).map((x) => Number(x.toFixed(9))),
    seamSamplesB: cumulativeLengths(seam.pointsB).map((x) => Number(x.toFixed(9))),
    seamCorrespondence: corrTable,
    panels: {
      A: sumA.reference,
      B: sumB.reference,
      S: sumS.reference,
    },
  },
};

await mkdir(path.join(root, 'fixtures'), { recursive: true });
await writeFile(path.join(root, 'fixtures', 'workbench.json'), JSON.stringify(fixture, null, 2) + '\n');
console.log('wrote fixtures/workbench.json');
console.log('verts=' + vertices.length + ' tris=' + triangles.length);
console.log(
  'seam lengthA=' + fixture.reference.seamLength +
  ' samplesA=' + JSON.stringify(fixture.reference.seamSamplesA) +
  ' samplesB=' + JSON.stringify(fixture.reference.seamSamplesB),
);
console.log(
  'flip panel negative=' + sumS.reference.negativeAreaCount +
  ' conflict=' + sumS.reference.conflictCount +
  ' ratioRange=[' + sumS.reference.minEdgeRatio.toFixed(4) + ',' + sumS.reference.maxEdgeRatio.toFixed(4) + ']',
);
console.log(
  'developable A ratioRange=[' + sumA.reference.minEdgeRatio.toFixed(6) + ',' + sumA.reference.maxEdgeRatio.toFixed(6) + ']' +
  ' negative=' + sumA.reference.negativeAreaCount,
);
