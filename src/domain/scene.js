// 简单立体场景的程序化几何。纯数据生成（无 GL 依赖），
// 输出按图元组打包的位置/颜色数组，交给渲染层上传。
//
// 场景刻意布置三种深度，便于观察会聚效果：
//   - 会聚平面 z = -convergenceDepth 上的圆环与十字（零视差，所有视点应重合）；
//   - 前景立方体（比会聚平面更靠近相机，负/正视差方向可对照）；
//   - 背景立方体（比会聚平面更远）；
//   - 地面网格提供水平参照，检查是否存在垂直视差。

export function buildScene({ convergenceDepth = 4 } = {}) {
  const groups = [];

  // 地面网格（y 固定），覆盖近景到远景。
  groups.push(buildGrid(-1.4, -0.5, -(convergenceDepth * 2 + 2), 4.5));

  // 会聚平面标记：面向相机的圆环 + 十字，亮黄色。
  groups.push(buildRing({ cx: 0, cy: 0.2, z: -convergenceDepth, radius: 0.85, segments: 72, color: [1.0, 0.85, 0.15] }));
  groups.push(buildCross({ cx: 0, cy: 0.2, z: -convergenceDepth, size: 1.15, color: [1.0, 0.95, 0.5] }));

  // 前景立方体（暖色），位于会聚平面前方。
  groups.push(buildCube({
    center: [-1.5, 0.15, -(convergenceDepth - 1.7)], size: 0.95,
    base: [0.95, 0.32, 0.25],
  }));

  // 背景立方体（冷色），位于会聚平面后方。
  groups.push(buildCube({
    center: [1.55, -0.1, -(convergenceDepth + 2.1)], size: 1.15,
    base: [0.25, 0.45, 0.95],
  }));

  // 会聚平面两侧的小立柱，标出平面位置。
  groups.push(buildPole(-2.6, -convergenceDepth, [0.4, 1.0, 0.5]));
  groups.push(buildPole(2.6, -convergenceDepth, [0.4, 1.0, 0.5]));

  return {
    groups,
    landmarks: {
      convergence: { z: -convergenceDepth, label: '会聚平面（零视差）' },
      near: { z: -(convergenceDepth - 1.7), label: '前景立方体（交叉视差）' },
      far: { z: -(convergenceDepth + 2.1), label: '背景立方体（发散视差）' },
    },
  };
}

function makeGroup(mode, positions, colors) {
  return { mode, positions: new Float32Array(positions), colors: new Float32Array(colors) };
}

function buildGrid(y, zNear, zFar, halfWidth) {
  const pos = [], col = [];
  const c = [0.42, 0.46, 0.52];
  const push = (x1, z1, x2, z2) => {
    pos.push(x1, y, z1, x2, y, z2);
    col.push(...c, ...c);
  };
  for (let x = -halfWidth; x <= halfWidth + 1e-6; x += 0.5) push(x, zNear, x, zFar);
  const rows = Math.round((zNear - zFar) / 0.5);
  for (let i = 0; i <= rows; i++) {
    const z = zNear - i * 0.5;
    push(-halfWidth, z, halfWidth, z);
  }
  return makeGroup(0x0001 /* LINES */, pos, col);
}

function buildRing({ cx, cy, z, radius, segments, color }) {
  const pos = [], col = [];
  for (let i = 0; i < segments; i++) {
    const a0 = (i / segments) * Math.PI * 2;
    const a1 = ((i + 1) / segments) * Math.PI * 2;
    pos.push(cx + Math.cos(a0) * radius, cy + Math.sin(a0) * radius, z);
    pos.push(cx + Math.cos(a1) * radius, cy + Math.sin(a1) * radius, z);
    col.push(...color, ...color);
  }
  return makeGroup(0x0001, pos, col);
}

function buildCross({ cx, cy, z, size, color }) {
  const s = size / 2;
  const pos = [
    cx - s, cy, z, cx + s, cy, z,
    cx, cy - s, z, cx, cy + s, z,
  ];
  const col = [...color, ...color, ...color, ...color];
  return makeGroup(0x0001, pos, col);
}

function buildPole(x, z, color) {
  const pos = [x, -1.4, z, x, 1.4, z];
  const col = [...color, ...color];
  return makeGroup(0x0001, pos, col);
}

// 立方体：24 个顶点（每面 4 顶点），按面做简单明暗，颜色烘焙进顶点色。
function buildCube({ center, size, base }) {
  const [cx, cy, cz] = center;
  const s = size / 2;
  const faceShade = [0.72, 0.9, 0.6, 1.0, 0.5, 0.8]; // +x,-x,+y,-y,+z,-z
  const faces = [
    [[s, -s, s], [s, -s, -s], [s, s, -s], [s, s, s]],       // +x
    [[-s, -s, -s], [-s, -s, s], [-s, s, s], [-s, s, -s]],   // -x
    [[-s, s, s], [s, s, s], [s, s, -s], [-s, s, -s]],       // +y
    [[-s, -s, -s], [s, -s, -s], [s, -s, s], [-s, -s, s]],   // -y
    [[-s, -s, s], [s, -s, s], [s, s, s], [-s, s, s]],       // +z 朝相机
    [[s, -s, -s], [-s, -s, -s], [-s, s, -s], [s, s, -s]],   // -z
  ];
  const pos = [], col = [];
  faces.forEach((face, fi) => {
    const shade = faceShade[fi];
    // 每面拆两个三角形。
    const order = [0, 1, 2, 0, 2, 3];
    for (const vi of order) {
      const p = face[vi];
      pos.push(cx + p[0], cy + p[1], cz + p[2]);
      col.push(base[0] * shade, base[1] * shade, base[2] * shade);
    }
  });
  return makeGroup(0x0004 /* TRIANGLES */, pos, col);
}
