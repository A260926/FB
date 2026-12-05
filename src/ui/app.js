// 工作台主控制器：把算法模块、三维 WebGL 视图与二维 Canvas 视图接起来。
// 关键不变量：每个裁片独立展开；移动某片锚点只重算该片与接缝差异，
// 其他裁片的二维坐标完全不动。锚点身份始终是网格顶点 id。

import { buildMesh } from '../mesh.js';
import { flattenIntrinsic, applyAnchorPose, reflectAcrossAnchorLine, edgeLengthReport } from '../flatten.js';
import { makeSeamFromPaths, seamGap2D } from '../panel.js';
import { createWorkspace, initializeAnchorTargets, serializeWorkspace, loadWorkspace, displayedSide } from '../state.js';
import { View3D } from './view3d.js';
import { View2D } from './view2d.js';

const STORAGE_KEY = 'shoe-last-workbench-v1';

class WorkbenchApp {
  constructor() {
    this.fixture = null;
    this.mesh = null;
    this.state = null;
    this.intrinsics = new Map(); // panelId -> 内在展开（与锚点摆放无关，只算一次）
    this.posed = new Map(); // panelId -> {positions, edges, pose}
    this.seams = [];
    this.activePanelId = 'A';
    this.view3d = new View3D(document.getElementById('gl'));
    this.view2d = new View2D(document.getElementById('canvas2d'), (pid, anchor, world, shift) =>
      this.moveAnchor(pid, anchor, world, shift)
    );
    this.view2d.activePanelId = this.activePanelId;
  }

  async init() {
    const res = await fetch('fixtures/workbench.json');
    if (!res.ok) throw new Error('夹具加载失败: ' + res.status);
    this.fixture = await res.json();
    const { vertices, triangles } = this.fixture.mesh;
    this.mesh = buildMesh(vertices, triangles);

    // 每片的内在展开只依赖锚点顶点身份，摆放到哪里都不变。
    for (const p of this.fixture.panels) {
      this.intrinsics.set(p.id, flattenIntrinsic(this.mesh, p.triangles, p.anchors));
    }
    this.seams = this.fixture.seams.map((s) =>
      makeSeamFromPaths(this.mesh, s.panelA, s.panelB, s.pathA, s.pathB)
    );

    this.state = createWorkspace(this.fixture);
    initializeAnchorTargets(this.state, this.intrinsics, { gap: 60 });

    this._setup3D();
    this._setupUI();
    this._restoreLocal();
    this.recomputeAll();
  }

  _setup3D() {
    const panelOfTri = new Map();
    const colors = new Map();
    for (const p of this.fixture.panels) {
      panelOfTri.set(p.id, p.triangles);
      colors.set(p.id, p.colorFront);
    }
    this.view3d.setMesh(this.mesh.vertices, this.mesh.triangles, panelOfTri, colors);
    const seamPaths = this.fixture.seams.flatMap((s) => [s.pathA, s.pathB]);
    const anchorIds = this.fixture.panels.flatMap((p) => p.anchors);
    this.view3d.setOverlays(this.mesh.vertices, seamPaths, anchorIds);
  }

  _setupUI() {
    const panelTabs = document.getElementById('panelTabs');
    panelTabs.innerHTML = '';
    for (const p of this.fixture.panels) {
      const btn = document.createElement('button');
      btn.textContent = p.id + ' · ' + p.name;
      btn.dataset.id = p.id;
      btn.className = 'tab' + (p.id === this.activePanelId ? ' active' : '');
      btn.addEventListener('click', () => this.setActivePanel(p.id));
      panelTabs.appendChild(btn);
    }
    document.getElementById('turnOver').addEventListener('click', () => this.toggleTurnOver());
    document.getElementById('resetPose').addEventListener('click', () => this.resetActivePose());
    document.getElementById('fit2d').addEventListener('click', () => { this.view2d.fitToContent(); this.view2d.render(); });
    document.getElementById('saveFile').addEventListener('click', () => this.saveToFile());
    document.getElementById('loadFile').addEventListener('click', () => document.getElementById('fileInput').click());
    document.getElementById('fileInput').addEventListener('change', (e) => this.loadFromFile(e));
    document.getElementById('resetAll').addEventListener('click', () => this.resetWorkspace());

    window.addEventListener('resize', () => {
      this.view3d.render();
      this.view2d.render();
    });
  }

  setActivePanel(id) {
    this.activePanelId = id;
    this.view2d.setActive(id);
    for (const btn of document.querySelectorAll('#panelTabs .tab')) {
      btn.classList.toggle('active', btn.dataset.id === id);
    }
    this._update3DHighlight();
    this._updateSidebar();
  }

  // 拖拽锚点：anchor 0 平移整片（两个目标一起移）；anchor 1 只改第二点（旋转/锚距）。
  moveAnchor(panelId, anchor, world) {
    const ps = this.state.panels.find((p) => p.id === panelId);
    if (anchor === 0) {
      const dx = world[0] - ps.anchorTargets[0][0];
      const dy = world[1] - ps.anchorTargets[0][1];
      ps.anchorTargets[0] = [world[0], world[1]];
      ps.anchorTargets[1] = [ps.anchorTargets[1][0] + dx, ps.anchorTargets[1][1] + dy];
    } else {
      ps.anchorTargets[1] = [world[0], world[1]];
    }
    this.recompute([panelId]);
    this._persistLocal();
  }

  toggleTurnOver() {
    const ps = this._activeState();
    ps.turnedOver = !ps.turnedOver;
    this.recompute([ps.id]);
    this._persistLocal();
  }

  resetActivePose() {
    const ps = this._activeState();
    const intr = this.intrinsics.get(ps.id);
    const [idA, idB] = ps.anchorVertices;
    const q0 = intr.positions.get(idA);
    const q1 = intr.positions.get(idB);
    const len = Math.hypot(q1[0] - q0[0], q1[1] - q0[1]);
    const base = ps.anchorTargets[0];
    ps.anchorTargets = [[base[0], base[1]], [base[0] + len, base[1]]];
    ps.turnedOver = false;
    this.recompute([ps.id]);
    this._persistLocal();
  }

  resetWorkspace() {
    if (!window.confirm('清空本地保存并恢复初始摆放？')) return;
    localStorage.removeItem(STORAGE_KEY);
    this.state = createWorkspace(this.fixture);
    initializeAnchorTargets(this.state, this.intrinsics, { gap: 60 });
    this.recomputeAll();
  }

  _activeState() {
    return this.state.panels.find((p) => p.id === this.activePanelId);
  }

  // 只重算指定裁片及其接缝；其他裁片保持不变（独立性的落点）。
  recompute(panelIds) {
    for (const id of panelIds) {
      const ps = this.state.panels.find((p) => p.id === id);
      const intr = this.intrinsics.get(id);
      const pose = applyAnchorPose(intr, ps.anchorTargets[0], ps.anchorTargets[1]);
      const positions = ps.turnedOver
        ? reflectAcrossAnchorLine(pose.positions, ps.anchorTargets[0], ps.anchorTargets[1])
        : pose.positions;
      this.posed.set(id, {
        positions,
        edges: edgeLengthReport(this.mesh, this.fixture.panels.find((p) => p.id === id).triangles, positions),
        pose,
      });
    }
    this._refreshViews();
  }

  recomputeAll() {
    this.recompute(this.state.panels.map((p) => p.id));
  }

  _refreshViews() {
    const panels2d = this.state.panels.map((ps) => {
      const fp = this.fixture.panels.find((p) => p.id === ps.id);
      const intr = this.intrinsics.get(ps.id);
      return {
        id: ps.id,
        name: ps.name,
        visible: ps.visible,
        positions: this.posed.get(ps.id).positions,
        triIndices: fp.triangles,
        meshTriangles: this.mesh.triangles,
        triReport: intr.triReport,
        colors: { front: fp.colorFront, back: fp.colorBack },
        turnedOver: ps.turnedOver,
        anchors: ps.anchorVertices,
      };
    });
    this.view2d.setPanels(panels2d);
    this.view2d.activePanelId = this.activePanelId;
    this._refreshSeamLayer();
    this._update3DHighlight();
    this._updateSidebar();
  }

  _refreshSeamLayer() {
    const seam = this.seams[0];
    if (!seam) {
      this.view2d.setSeamLayer(null);
      return;
    }
    const posA = this.posed.get(seam.panelA).positions;
    const posB = this.posed.get(seam.panelB).positions;
    const report = seamGap2D(seam, posA, posB, 18);
    const layer = {
      gaps: report.gaps,
      pathA2: report.gaps.map((g) => g.point2A),
      pathB2: report.gaps.map((g) => g.point2B),
    };
    this.view2d.setSeamLayer(layer);
    this.seamReport = report;
  }

  _update3DHighlight() {
    const intr = this.intrinsics.get(this.activePanelId);
    const flipTris = intr.triReport.filter((r) => r.flip || r.conflict).map((r) => r.triIndex);
    this.view3d.setHighlightTriangles(flipTris);
    this.view3d.render();
  }

  _updateSidebar() {
    const ps = this._activeState();
    const intr = this.intrinsics.get(ps.id);
    const posed = this.posed.get(ps.id);
    const flips = intr.triReport.filter((r) => r.flip);
    const conflicts = intr.triReport.filter((r) => r.conflict);
    const ratios = posed.edges.map((e) => e.ratio);
    const side = displayedSide(ps);

    const rows = intr.triReport
      .map((r) => {
        const cls = r.flip ? 'neg' : r.conflict ? 'warn' : '';
        return `<tr class="${cls}"><td>${r.triIndex}</td><td>${r.signedArea2.toFixed(3)}</td><td>${(r.signedAreaRatio * 100).toFixed(1)}%</td><td>${r.flip ? '⚠ 翻转' : r.conflict ? '闭合冲突' : '正常'}</td></tr>`;
      })
      .join('');

    const seam = this.seams[0];
    let seamHtml = '<p class="muted">无接缝</p>';
    if (seam && this.seamReport) {
      const involved = seam.panelA === ps.id || seam.panelB === ps.id;
      seamHtml = `
        <p>接缝 <b>${seam.panelA} ↔ ${seam.panelB}</b>（两侧采样 ${seam.pathA.length} 站 / ${seam.pathB.length} 站，对位按弧长）</p>
        <p>当前二维接缝偏差：最大 <b>${this.seamReport.max.toFixed(3)}</b>，平均 ${this.seamReport.mean.toFixed(3)}</p>
        <p class="${involved ? '' : 'muted'}">${involved ? '移动本片锚点会实时改变该差异；另一片保持独立。' : '本片不参与该接缝。'}</p>`;
    }

    document.getElementById('sidebar').innerHTML = `
      <h3>${ps.name}</h3>
      <p>材料面：<b class="${side === 'back' ? 'back-badge' : 'front-badge'}">${side === 'back' ? '反面（翻片）' : '正面'}</b>
      &nbsp; 翻片标记：<b>${ps.turnedOver ? '开' : '关'}</b></p>
      <p>锚点顶点 id：${ps.anchorVertices.join(' / ')}（身份持久化，不随重采样改变）</p>
      <p>锚点目标距误差：${posed.pose.anchorLengthError.toFixed(3)}（不为 0 时拒绝缩放，仅刚体摆放）</p>
      <p>边长比 min/max：${Math.min(...ratios).toFixed(4)} / ${Math.max(...ratios).toFixed(4)}</p>
      <p class="${flips.length ? 'danger' : 'muted'}">翻转三角形：${flips.length} 个；闭合冲突：${conflicts.length} 个。负面积保留符号，绝不取绝对值。</p>
      ${seamHtml}
      <h4>逐三角形带符号面积</h4>
      <table><thead><tr><th>三角形</th><th>二维带符号面积</th><th>面积比</th><th>状态</th></tr></thead><tbody>${rows}</tbody></table>`;
  }

  // ---- 保存 / 重开 ----
  saveToFile() {
    const blob = new Blob([serializeWorkspace(this.state)], { type: 'application/json' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = 'workbench-state.json';
    a.click();
    URL.revokeObjectURL(a.href);
  }

  async loadFromFile(event) {
    const file = event.target.files[0];
    if (!file) return;
    try {
      const text = await file.text();
      this.state = loadWorkspace(this.fixture, text);
      this.recomputeAll();
      this._persistLocal();
      this._flash('已读取工作区文件，接边关系按锚点顶点 id 重建');
    } catch (err) {
      window.alert('工作区文件无效：' + err.message);
    }
    event.target.value = '';
  }

  _persistLocal() {
    try {
      localStorage.setItem(STORAGE_KEY, serializeWorkspace(this.state));
    } catch {
      // 隐私模式等场景下 localStorage 不可用，文件保存仍可用。
    }
  }

  _restoreLocal() {
    try {
      const text = localStorage.getItem(STORAGE_KEY);
      if (!text) return;
      this.state = loadWorkspace(this.fixture, text);
      this._flash('已从浏览器本地存储恢复上次工作区');
    } catch {
      localStorage.removeItem(STORAGE_KEY);
    }
  }

  _flash(msg) {
    const el = document.getElementById('flash');
    el.textContent = msg;
    el.classList.add('show');
    setTimeout(() => el.classList.remove('show'), 3000);
  }
}

export const app = new WorkbenchApp();
export const appReady = app.init().catch((err) => {
  document.body.insertAdjacentHTML = document.body.insertAdjacentHTML || (() => {});
  document.body.insertAdjacentHTML('beforeend', '<pre style="color:#c00;padding:1rem">' + (err.stack || err) + '</pre>');
  throw err;
});
