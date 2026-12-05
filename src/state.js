// 工作台状态与保存/重开。
// 锚点身份以网格顶点 id 持久化（"边界重采样不更换锚点身份"），
// 二维目标位置只是该身份的摆放；重开后按 id 重新计算展开与接缝差异。

export const STATE_VERSION = 1;

// 由夹具建立初始工作区：每个裁片两个锚点，默认沿 +x 方向、间距取三维边长。
export function createWorkspace(fixture) {
  return {
    version: STATE_VERSION,
    fixtureId: fixture.id ?? null,
    panels: fixture.panels.map((p) => ({
      id: p.id,
      name: p.name,
      anchorVertices: p.anchors.slice(),
      // 目标位置在首次展开时由 initializeAnchorTargets 填充。
      anchorTargets: [null, null],
      materialSide: p.materialSide || 'front',
      // 翻片标记：true 表示纸样已沿锚点线镜像，当前展示材料反面。
      turnedOver: false,
      visible: true,
    })),
  };
}

// 翻片后实际朝向镜头的材料面。
export function displayedSide(panelState) {
  const base = panelState.materialSide === 'back' ? 'back' : 'front';
  if (!panelState.turnedOver) return base;
  return base === 'front' ? 'back' : 'front';
}

// 用内在展开的默认锚点距初始化目标位置（可给自定义原点与方向角）。
export function initializeAnchorTargets(state, intrinsicById, opts = {}) {
  const gap = opts.gap ?? 120;
  let yCursor = opts.y ?? 0;
  for (let pi = 0; pi < state.panels.length; pi++) {
    const ps = state.panels[pi];
    const intr = intrinsicById.get(ps.id);
    const [idA, idB] = ps.anchorVertices;
    const q0 = intr.positions.get(idA);
    const q1 = intr.positions.get(idB);
    const len = Math.hypot(q1[0] - q0[0], q1[1] - q0[1]);
    const x0 = opts.x ?? 0;
    ps.anchorTargets = [
      [x0, yCursor],
      [x0 + len, yCursor],
    ];
    // 裁片纵向粗略排开，避免初始重叠。
    yCursor += gap + panelSpan(intr) * 0.6;
  }
  return state;
}

function panelSpan(intr) {
  let minY = Infinity;
  let maxY = -Infinity;
  for (const [, p] of intr.positions) {
    minY = Math.min(minY, p[1]);
    maxY = Math.max(maxY, p[1]);
  }
  return maxY - minY;
}

export function serializeWorkspace(state) {
  return JSON.stringify({ ...state, version: STATE_VERSION }, null, 2);
}

// 从保存数据恢复工作区，并对照夹具校验身份关系。
// 抛错表示文件与当前夹具不兼容，而不是悄悄替换锚点。
export function loadWorkspace(fixture, saved) {
  const data = typeof saved === 'string' ? JSON.parse(saved) : saved;
  if (!data || data.version !== STATE_VERSION) {
    throw new Error('工作区文件版本不受支持');
  }
  const byId = new Map(fixture.panels.map((p) => [p.id, p]));
  const restored = [];
  for (const sp of data.panels) {
    const fp = byId.get(sp.id);
    if (!fp) throw new Error('保存数据引用了未知裁片: ' + sp.id);
    if (!Array.isArray(sp.anchorVertices) || sp.anchorVertices.length !== 2) {
      throw new Error('裁片 ' + sp.id + ' 的锚点身份缺失');
    }
    for (const vid of sp.anchorVertices) {
      if (!fixture.mesh.vertices[vid]) throw new Error('裁片 ' + sp.id + ' 的锚点顶点不存在: ' + vid);
      if (!fp.anchors.includes(vid)) throw new Error('裁片 ' + sp.id + ' 的锚点不属于该裁片');
    }
    if (!Array.isArray(sp.anchorTargets) || sp.anchorTargets.some((t) => !Array.isArray(t) || t.length !== 2)) {
      throw new Error('裁片 ' + sp.id + ' 的锚点位置缺失');
    }
    restored.push({
      id: fp.id,
      name: fp.name,
      anchorVertices: sp.anchorVertices.slice(),
      anchorTargets: sp.anchorTargets.map((t) => [t[0], t[1]]),
      materialSide: sp.materialSide === 'back' ? 'back' : 'front',
      turnedOver: sp.turnedOver === true,
      visible: sp.visible !== false,
    });
  }
  return { version: STATE_VERSION, fixtureId: data.fixtureId ?? null, panels: restored };
}
