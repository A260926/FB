// 裸眼立体屏演示器 —— 纯领域数学模块。
// 本文件不依赖 DOM / WebGL，所有约定集中在此，便于在 Node 下做单元测试。
//
// 三类配置刻意分开，互不隐含：
//   1. quilt 布局：列数 columns、行数 rows、视点写入顺序 viewOrder；
//   2. 子像素采样：subpixelOrder（物理 RGB 次序）；
//   3. 透镜参数：节距 pitch、斜率 slope、中心相位 centerPhase。
// 屏幕方向 rotation 只改变“显示坐标 -> 物理面板坐标”的换算，
// 视点选择始终发生在物理面板坐标系中。

export const ROTATIONS = [0, 90, 180, 270];

// 常见的物理子像素排列，可在 UI 中切换。
export const SUBPIXEL_ORDERS = ['RGB', 'BGR', 'RGBW', 'BGGR'];

export const VIEW_ORDERS = ['row-major', 'column-major', 'snake-row'];

/**
 * 离轴（off-axis）针孔相机阵列。
 *
 * 所有相机的光轴互相平行、且都垂直于同一个会聚平面 z = -convergenceDepth，
 * 相机只沿 X 方向平移，不做 lookAt 旋转 —— 因此不会引入垂直视差，
 * 会聚平面上的点在全部视点中投影到同一归一化设备坐标。
 *
 * @param {number} views        视点数 N（横向视点）
 * @param {number} eyeSpacing   相邻相机间距（场景单位）
 * @param {number} convergenceDepth 会聚平面到相机基线的距离（>0）
 * @param {number} fovY         垂直视场角（弧度）
 * @param {number} aspect       宽高比 width/height
 * @param {number} zNear        近裁剪面
 * @param {number} zFar         远裁剪面
 */
export function buildCameraArray({
  views = 6,
  eyeSpacing = 0.12,
  convergenceDepth = 4,
  fovY = Math.PI / 4,
  aspect = 16 / 9,
  zNear = 0.05,
  zFar = 100,
} = {}) {
  if (!(views >= 1 && Number.isInteger(views))) throw new Error('views 必须是正整数');
  if (!(convergenceDepth > zNear)) throw new Error('会聚平面必须位于近裁剪面之后');
  const cameras = [];
  for (let i = 0; i < views; i++) {
    // 以中间视点为中心对称排布，偶数视点时居中于两个相机之间。
    const eyeX = (i - (views - 1) / 2) * eyeSpacing;
    cameras.push({
      index: i,
      eye: [eyeX, 0, 0],
      // 离轴投影：左右裁剪面相对相机偏移，使会聚平面保持零视差。
      projection: offAxisProjection({ eyeX, convergenceDepth, fovY, aspect, zNear, zFar }),
    });
  }
  return { cameras, views, eyeSpacing, convergenceDepth, fovY, aspect, zNear, zFar };
}

/**
 * 构造离轴透视投影矩阵（列主序，与 WebGL uniform Matrix4fv 一致）。
 *
 * 相机位于 (eyeX, 0, 0)、朝向 -Z。要让平面 z = -convergenceDepth 上的点
 * 在所有视点里 NDC 相同，相机的半视锥宽度需要按该平面平移 -eyeX：
 *   左/右裁剪面在相机空间中为 l = -top*a - shift, r = top*a - shift，
 *   其中 shift = eyeX * zNear / convergenceDepth。
 */
export function offAxisProjection({ eyeX, convergenceDepth, fovY, aspect, zNear, zFar }) {
  if (!(convergenceDepth > zNear) || !(zNear > 0) || !(zFar > zNear)) {
    throw new Error('裁剪面参数非法：要求 0 < zNear < convergenceDepth < zFar');
  }
  const top = Math.tan(fovY / 2) * zNear;
  const bottom = -top;
  const shift = (eyeX * zNear) / convergenceDepth;
  const left = -top * aspect - shift;
  const right = top * aspect - shift;
  return frustumMatrix(left, right, bottom, top, zNear, zFar);
}

// glFrustum 列主序矩阵。
function frustumMatrix(l, r, b, t, n, f) {
  const m = new Float32Array(16);
  m[0] = (2 * n) / (r - l);
  m[5] = (2 * n) / (t - b);
  m[8] = (r + l) / (r - l);
  m[9] = (t + b) / (t - b);
  m[10] = -(f + n) / (f - n);
  m[11] = -1;
  m[14] = -(2 * f * n) / (f - n);
  return m;
}

/**
 * 会聚平面一致性（可测试的核心性质）：
 * 同一会聚平面上的世界点，经任意视点的视图+投影变换后，NDC 的 x/y 必须相同，
 * 且与居中视点的针孔投影结果一致。返回各视点的 NDC 便于断言。
 */
export function projectPoint(camera, point) {
  // 视图：相机只有 X 平移，view 坐标 = (worldX - eyeX, worldY, worldZ)
  const vx = point[0] - camera.eye[0];
  const vy = point[1];
  const vz = point[2];
  const m = camera.projection;
  // 列主序：clip = M * vec4(v,1)
  const cx = m[0] * vx + m[4] * vy + m[8] * vz + m[12];
  const cy = m[1] * vx + m[5] * vy + m[9] * vz + m[13];
  const cz = m[2] * vx + m[6] * vy + m[10] * vz + m[14];
  const cw = m[3] * vx + m[7] * vy + m[11] * vz + m[15];
  return [cx / cw, cy / cw, cz / cw];
}

/**
 * Quilt 布局：views 个视点写入 columns*rows 个图块。
 * 当 views 不能整除图块数时，末尾图块为空格 —— 空格不写入、不参与视点选择，
 * 渲染时用 clear 色填充，采样端通过 validTiles 集合排除，杜绝读到未初始化纹理。
 *
 * viewOrder 只决定“视点编号 -> 图块序号”的映射，与物理采样完全解耦。
 */
export function buildQuiltLayout({ views, columns, rows, viewOrder = 'row-major' }) {
  if (!VIEW_ORDERS.includes(viewOrder)) throw new Error('未知视点顺序: ' + viewOrder);
  const tiles = columns * rows;
  if (views > tiles) throw new Error('视点数超过 quilt 图块数');
  const tileOfView = new Array(views);
  for (let v = 0; v < views; v++) tileOfView[v] = mapViewToTile(v, columns, rows, viewOrder);
  const validTiles = new Set(tileOfView);
  const unusedTiles = [];
  for (let t = 0; t < tiles; t++) if (!validTiles.has(t)) unusedTiles.push(t);
  // 反向映射：图块 -> 视点（空格为 -1）
  const viewOfTile = new Array(tiles).fill(-1);
  for (let v = 0; v < views; v++) viewOfTile[tileOfView[v]] = v;
  return { views, columns, rows, tiles, viewOrder, tileOfView, viewOfTile, validTiles, unusedTiles };
}

function mapViewToTile(view, columns, rows, order) {
  switch (order) {
    case 'row-major':
      return view; // 逐行：tile = r*columns + c
    case 'column-major': {
      const c = Math.floor(view / rows);
      const r = view % rows;
      return r * columns + c;
    }
    case 'snake-row': {
      const r = Math.floor(view / columns);
      const cInRow = view % columns;
      const c = r % 2 === 0 ? cInRow : columns - 1 - cInRow;
      return r * columns + c;
    }
    default:
      throw new Error('未知视点顺序: ' + order);
  }
}

/** 图块序号 -> quilt 归一化 UV 矩形（左下角原点，与 WebGL 纹理坐标同向）。 */
export function tileUVRect(layout, tile) {
  const r = Math.floor(tile / layout.columns);
  const c = tile % layout.columns;
  const w = 1 / layout.columns;
  const h = 1 / layout.rows;
  // 行号自下而上：第 0 行在底部。
  const bottomRow = layout.rows - 1 - r;
  return { u0: c * w, v0: bottomRow * h, u1: (c + 1) * w, v1: (bottomRow + 1) * h };
}

/**
 * 显示坐标 -> 物理面板坐标。
 *
 * 旋转显示方向（设备安装方向）时，必须先把屏幕像素位置换算到物理面板坐标系，
 * 再做透镜相位计算；不能把最终成品图像旋转了事，否则透镜斜率/节距会跟着错。
 *
 * @param {number} x 显示坐标 x（像素，左上原点），范围 [0, displayW)
 * @param {number} y 显示坐标 y
 * @param {number} rotation 0|90|180|270，物理面板相对显示方向的顺时针旋转
 * @returns {{x:number,y:number,w:number,h:number}} 物理面板坐标（左上原点）及面板尺寸
 */
export function toPanelCoords(x, y, displayW, displayH, rotation) {
  if (!ROTATIONS.includes(rotation)) throw new Error('rotation 必须是 0/90/180/270');
  let px, py, pw, ph;
  switch (rotation) {
    case 0:
      px = x; py = y; pw = displayW; ph = displayH; break;
    case 90:
      // 显示 (x,y) -> 面板：面板宽=显示高。顺时针安装 90°。
      px = y; py = displayW - 1 - x; pw = displayH; ph = displayW; break;
    case 180:
      px = displayW - 1 - x; py = displayH - 1 - y; pw = displayW; ph = displayH; break;
    case 270:
      px = displayH - 1 - y; py = x; pw = displayH; ph = displayW; break;
  }
  return { x: px, y: py, w: pw, h: ph };
}

/**
 * 透镜视点选择（柱状透镜，透镜条纹沿面板 Y 方向延伸，沿面板 X 周期重复）。
 *
 * 相位以物理子像素为单位：
 *   phase = (panelX / subpixelWidth - slope * panelY + centerPhase) / pitch
 * 视点数 = floor(phase) mod N，再按 validTiles 保护。
 *
 * @param {object} params
 * @param {number} params.panelX       物理面板像素 x（左上原点）
 * @param {number} params.panelY       物理面板像素 y
 * @param {number} params.pitch        透镜节距（以“子像素”为单位）
 * @param {number} params.slope        透镜斜率（每面板行偏移的子像素数，斜条纹）
 * @param {number} params.centerPhase  中心相位（面板原点处的相位偏移，子像素单位）
 * @param {number} params.views        视点数 N
 * @param {number} [params.subCount]   每像素物理子像素数（RGB/BGR=3，RGBW/BGGR=4）
 * @returns {number} 视点编号 [0, N)
 */
export function selectView({ panelX, panelY, pitch, slope, centerPhase, views, subCount = 3 }) {
  if (!(pitch > 0)) throw new Error('透镜节距必须为正');
  // 子像素宽 = 1/subCount 像素，相位以物理子像素为单位推进。
  const subpixelX = panelX * subCount;
  const phase = (subpixelX - slope * panelY + centerPhase) / pitch;
  const k = Math.floor(phase);
  return ((k % views) + views) % views;
}

/**
 * 单个物理子像素的采样描述。
 *
 * 子像素次序与 quilt 布局分开配置：RGB/BGR/... 只决定该像素内第 k 个子像素
 * 取哪个颜色通道，不影响透镜相位（相位始终按物理 R-G-B 空间位置推进）。
 *
 * @returns {{channel:'r'|'g'|'b', subpixelIndex:number}}
 */
export function subpixelChannel(subpixelOrder, k) {
  const order = SUBPIXEL_ORDERS.includes(subpixelOrder) ? subpixelOrder : 'RGB';
  const ch = order[k % order.length];
  return { channel: ch.toLowerCase(), subpixelIndex: k, four: order.length === 4 };
}

/**
 * 一次完整的“显示像素 -> （面板坐标、子像素、视点、quilt UV）”解析，
 * 供 WebGL 着色器在 CPU 侧对照测试，也供诊断视图使用。
 *
 * 空格保护：若选中的图块不在 validTiles 中（理论上 selectView 只返回
 * [0,views)，而 tileOfView 覆盖全部视点，这里仍做防御），返回 valid=false。
 */
export function resolveDisplayPixel(params) {
  const {
    displayX, displayY, displayW, displayH, rotation,
    pitch, slope, centerPhase, layout, subpixelOrder, subpixelIndex,
  } = params;
  const panel = toPanelCoords(displayX, displayY, displayW, displayH, rotation);
  const subCount = subpixelOrder.length;
  const view = selectView({
    panelX: panel.x, panelY: panel.y, pitch, slope, centerPhase,
    views: layout.views, subCount,
  });
  const tile = layout.tileOfView[view];
  const valid = layout.validTiles.has(tile);
  const rect = tileUVRect(layout, tile);
  const { channel } = subpixelChannel(subpixelOrder, subpixelIndex);
  return { panel, view, tile, valid, tileRect: rect, channel };
}
