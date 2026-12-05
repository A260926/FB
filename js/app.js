// 应用控制器：工具状态、指针交互、求解编排、自由度/冲突展示、撤销与逐步回放。
import {
  createDraft, addJoint, addFixedHinge, addBar, addRail,
  assemble, solveDrag, reselectBranch, analyzeDOF, findRedundant,
  minimalConflictSet, cloneDraft, clonePose, History,
} from './model.js';
import { Renderer } from './view.js';
import { FIXTURES } from './fixtures.js';

const $ = (sel) => document.querySelector(sel);

export class App {
  constructor() {
    this.renderer = new Renderer($('#stage'));
    this.draft = createDraft();
    this.pose = new Map();
    this.tool = 'select';
    this.inputId = null;
    this.pinned = new Map();       // 被固定观察件 id -> 姿态
    this.history = new History(200);
    this.conflict = { bars: new Set(), joints: new Set(), message: '' };
    this.redundant = new Set();
    this.redundantInfo = [];
    this.lastResult = null;
    this.replay = { active: false, index: 0 };
    this.barFirst = null;           // 连杆工具第一次点选的铰
    this.drag = null;
    this.railAngle = 0;
    this.bindUI();
    this.loadFixture('four-bar');
  }

  // ---------- 历史与装配 ----------
  snapshot() {
    return {
      draft: cloneDraft(this.draft),
      pose: clonePose(this.pose),
      inputId: this.inputId,
      pinned: new Map(this.pinned),
    };
  }

  pushHistory() { this.history.push(this.snapshot()); this.updateUndoButton(); }

  undo() {
    const s = this.history.undo();
    if (!s) return;
    this.draft = s.draft;
    this.pose = s.pose;
    this.inputId = s.inputId;
    this.pinned = new Map(s.pinned);
    this.restoreFromSnapshot(true);
    this.updateUndoButton();
    this.flash('已撤销：恢复上一次装配支路与姿态', 'warn');
  }

  // 计算冗余表达与自由度（不改动姿态）
  computeRedundantAndDOF() {
    this.redundantInfo = findRedundant(this.draft);
    this.redundant = new Set(this.redundantInfo.filter((r) => r.kind === 'duplicate').map((r) => r.barId));
    const dofInfo = analyzeDOF(this.draft, this.pose);
    for (const meta of dofInfo.redundant) {
      if (meta.kind === 'bar') this.redundant.add(meta.refId);
    }
    return dofInfo;
  }

  // 结构变化（增删约束/载入示例）后重新整体装配。
  // extraRoots 传入当前输入铰/观察件位置，使重装配尽量沿用当前装配支路而不翻面。
  reassemble(refit = false) {
    const extra = new Map();
    if (this.inputId && this.pose.has(this.inputId)) extra.set(this.inputId, this.pose.get(this.inputId));
    for (const id of this.pinned.keys()) if (this.pose.has(id)) extra.set(id, this.pose.get(id));
    const result = assemble(this.draft, new Map(), extra);
    this.lastResult = result;
    if (result.ok) {
      this.pose = result.pose;
      this.conflict = { bars: new Set(), joints: new Set(), message: '' };
      this.replay.active = false;
    } else {
      // 矛盾：保留草稿，定位最小冲突集；姿态停在失败前最后一步
      this.pose = result.pose;
      const mc = minimalConflictSet(this.draft);
      this.conflict = {
        bars: new Set(mc.bars.length ? mc.bars : result.conflictBars),
        joints: new Set(mc.joints.length ? mc.joints : result.conflictJoints),
        message: result.message,
      };
      this.replay = { active: true, index: result.steps.length - 1 };
      this.flash(result.message + '。可在下方逐步查看失败前的有效姿态。', 'error');
    }
    const dofInfo = this.computeRedundantAndDOF();
    if (refit) this.renderer.fit(this.draft, this.pose);
    this.render(dofInfo);
    this.renderConstraintList();
    this.renderReplay();
  }

  // 撤销还原：保留快照中的姿态（精确恢复支路），只做诊断性分析，不采用重装配姿态
  restoreFromSnapshot(refit = false) {
    const extra = new Map();
    if (this.inputId && this.pose.has(this.inputId)) extra.set(this.inputId, this.pose.get(this.inputId));
    const diagnostic = assemble(this.draft, new Map(), extra);
    this.lastResult = diagnostic;
    if (diagnostic.ok) {
      this.conflict = { bars: new Set(), joints: new Set(), message: '' };
      this.replay.active = false;
    } else {
      const mc = minimalConflictSet(this.draft);
      this.conflict = {
        bars: new Set(mc.bars.length ? mc.bars : diagnostic.conflictBars),
        joints: new Set(mc.joints.length ? mc.joints : diagnostic.conflictJoints),
        message: diagnostic.message,
      };
      this.replay = { active: true, index: diagnostic.steps.length - 1 };
    }
    const dofInfo = this.computeRedundantAndDOF();
    if (refit) this.renderer.fit(this.draft, this.pose);
    this.render(dofInfo);
    this.renderConstraintList();
    this.renderReplay();
  }

  // 拖动后只同步分析与显示，不重新整体装配（保证支路连续、不翻面）
  syncAnalysis(refit = false) {
    this.lastResult = null;
    this.replay.active = false;
    const dofInfo = this.computeRedundantAndDOF();
    if (refit) this.renderer.fit(this.draft, this.pose);
    this.render(dofInfo);
    this.renderConstraintList();
    this.renderReplay();
  }

  render(dofInfo) {
    this.renderer.render({
      draft: this.draft,
      pose: this.pose,
      conflict: this.conflict,
      redundant: this.redundant,
      inputId: this.inputId,
      pinned: new Set(this.pinned.keys()),
      replayPose: this.replay.active ? this.lastResult.steps[this.replay.index] : null,
    });
    this.renderDOF(dofInfo || analyzeDOF(this.draft, this.pose));
  }

  renderDOF(info) {
    const el = $('#dof-number');
    el.textContent = String(Math.max(0, info.dof));
    el.className = 'dof-number ' + (this.conflict.bars.size ? 'over' : info.dof === 0 ? 'zero' : 'free');
    $('#dof-vars').textContent = String(info.variables);
    $('#dof-rows').textContent = String(info.constraints);
    $('#dof-rank').textContent = String(info.rank);
    $('#dof-redundant').textContent = String(info.redundant.length);
    const note = $('#dof-note');
    if (this.conflict.bars.size) {
      note.textContent = '存在互相矛盾的闭环约束（过约束），当前无可行姿态；冲突关系已高亮，杆长未被修改。';
    } else if (info.dof === 0) {
      note.textContent = '自由度为 0：机构被完全确定，无法再拖动（静定结构）。';
    } else if (info.redundant.length) {
      note.textContent = `自由度 ${info.dof}：另有 ${info.redundant.length} 条重复表达的冗余约束，它们不改变运动，也不构成矛盾。`;
    } else {
      note.textContent = `自由度 ${info.dof}：拖动橙色输入铰即可驱动整个机构。`;
    }
  }

  renderConstraintList() {
    const ul = $('#constraint-list');
    ul.innerHTML = '';
    const statusOf = (c) => {
      if (c.kind === 'bar') {
        if (this.conflict.bars.has(c.refId)) return 'conflict';
        if (this.redundant.has(c.refId)) return 'redundant';
      }
      return null;
    };
    for (const c of this.draft.constraints) {
      const li = document.createElement('li');
      const st = statusOf(c);
      if (st) li.classList.add(st);
      const tag = `<span class="tag ${c.kind}">${{ bar: '杆', fixed: '固定', rail: '滑轨' }[c.kind]}</span>`;
      const tag2 = st ? `<span class="tag status-${st}">${st === 'conflict' ? '冲突' : '冗余'}</span>` : '';
      li.innerHTML = tag + tag2 + c.detail;
      li.title = c.detail;
      ul.appendChild(li);
    }
    for (const r of this.redundantInfo) {
      if (r.kind !== 'conflicting-length') continue;
      const li = document.createElement('li');
      li.className = 'conflict';
      li.innerHTML = `<span class="tag status-conflict">冲突</span>${r.message}`;
      ul.appendChild(li);
    }
  }

  // ---------- 逐步回放 ----------
  renderReplay() {
    const box = $('#replay');
    const r = this.lastResult;
    if (!r || !r.steps || r.steps.length < 2) { box.style.display = 'none'; return; }
    box.style.display = '';
    const slider = $('#replay-slider');
    slider.max = String(r.steps.length - 1);
    if (!this.replay.active) this.replay.index = r.steps.length - 1;
    slider.value = String(this.replay.index);
    $('#replay-info').textContent =
      `第 ${this.replay.index + 1} / ${r.steps.length} 步：${r.stepMeta[this.replay.index].note}`;
  }

  setReplay(index) {
    const r = this.lastResult;
    this.replay.active = true;
    this.replay.index = Math.max(0, Math.min(r.steps.length - 1, index));
    this.render();
    this.renderReplay();
  }

  // ---------- 工具与画布交互 ----------
  bindUI() {
    document.querySelectorAll('button.tool').forEach((btn) => {
      btn.addEventListener('click', () => this.setTool(btn.dataset.tool));
    });
    $('#btn-undo').addEventListener('click', () => this.undo());
    $('#btn-reselect').addEventListener('click', () => this.reselect());
    $('#btn-clear').addEventListener('click', () => {
      this.pushHistory();
      this.draft = createDraft(); this.pose = new Map(); this.pinned.clear();
      this.inputId = null; this.replay.active = false;
      this.conflict = { bars: new Set(), joints: new Set(), message: '' };
      this.syncAnalysis(true);
    });
    document.querySelectorAll('button.fixture').forEach((btn) => {
      btn.addEventListener('click', () => this.loadFixture(btn.dataset.fixture));
    });
    $('#rail-angle').addEventListener('input', (e) => {
      this.railAngle = Number(e.target.value) * Math.PI / 180;
      $('#rail-angle-val').textContent = e.target.value + '°';
    });
    const stage = $('#stage');
    stage.addEventListener('pointerdown', (e) => this.onPointerDown(e));
    window.addEventListener('pointermove', (e) => this.onPointerMove(e));
    window.addEventListener('pointerup', (e) => this.onPointerUp(e));
    stage.addEventListener('dblclick', (e) => this.onDoubleClick(e));
    $('#replay-slider').addEventListener('input', (e) => this.setReplay(Number(e.target.value)));
    $('#replay-prev').addEventListener('click', () => this.setReplay(this.replay.index - 1));
    $('#replay-next').addEventListener('click', () => this.setReplay(this.replay.index + 1));
    $('#banner-close').addEventListener('click', () => this.hideBanner());
  }

  setTool(tool) {
    this.tool = tool;
    this.barFirst = null;
    document.querySelectorAll('button.tool').forEach((b) => b.classList.toggle('active', b.dataset.tool === tool));
  }

  jointFromEvent(e) {
    const node = e.target.closest?.('[data-joint]');
    return node ? node.dataset.joint : null;
  }

  onPointerDown(e) {
    const world = this.renderer.toWorld(e.clientX, e.clientY);
    const jointId = this.jointFromEvent(e);
    this.hideBanner();

    if (this.tool === 'add-fixed') {
      this.pushHistory();
      addFixedHinge(this.draft, world.x, world.y);
      this.reassemble(true);
      return;
    }
    if (this.tool === 'add-rotary') {
      this.pushHistory();
      const id = addJoint(this.draft, world.x, world.y);
      if (!this.inputId) this.inputId = id;
      this.reassemble(true);
      return;
    }
    if (this.tool === 'add-rail') {
      if (!jointId) { this.flash('请先点选一个铰，再为它添加直线滑轨', 'warn'); return; }
      this.pushHistory();
      addRail(this.draft, jointId, this.railAngle);
      this.reassemble();
      return;
    }
    if (this.tool === 'add-bar') {
      if (!jointId) return;
      if (!this.barFirst) { this.barFirst = jointId; this.flash(`已选择铰 ${jointId}，再点另一个铰连成杆`, 'warn'); return; }
      if (this.barFirst === jointId) { this.barFirst = null; return; }
      this.pushHistory();
      try {
        addBar(this.draft, this.barFirst, jointId);
      } catch (err) { this.history.undo(); this.flash(err.message, 'error'); this.barFirst = null; return; }
      this.barFirst = null;
      this.reassemble();
      return;
    }

    // select 工具：拖动输入铰
    if (this.tool === 'select' && jointId) {
      const j = this.draft.joints.get(jointId);
      if (j.fixed) return;
      this.inputId = jointId;
      this.replay.active = false;
      // 历史在首次实际移动时才记录，避免"只点未拖"产生空撤销
      this.drag = { jointId, moved: false, committed: false };
      this.renderer.svg.setPointerCapture?.(e.pointerId);
      this.render();
    }
  }

  onPointerMove(e) {
    if (!this.drag) return;
    const world = this.renderer.toWorld(e.clientX, e.clientY);
    if (!this.drag.committed) { this.pushHistory(); this.drag.committed = true; }
    this.drag.moved = true;
    const pinned = new Map(this.pinned);
    const result = solveDrag(this.draft, this.pose, this.drag.jointId, world, pinned);
    if (result.ok) {
      this.pose = result.pose;
      this.pendingDead = null;
      $('#btn-reselect').style.display = 'none';
      if (result.deadPoint) {
        this.flash('经过死点（两圆相切/共线）：已沿当前连续支路通过，未翻面。', 'warn');
      }
      this.render();
    } else {
      this.flash(result.message + ' 可点击"重新选择支路"，或退回继续拖动。', 'error', true);
      this.pendingDead = { jointId: this.drag.jointId, pinned };
    }
  }

  onPointerUp() {
    if (this.drag) {
      const wasDrag = this.drag.committed;
      this.drag = null;
      // 松手不重新装配：保持拖动脉络的支路连续，只刷新自由度与约束诊断
      if (wasDrag) this.syncAnalysis();
    }
  }

  onDoubleClick(e) {
    const jointId = this.jointFromEvent(e);
    if (!jointId || this.tool !== 'select') return;
    const j = this.draft.joints.get(jointId);
    if (j.fixed) return;
    this.pushHistory();
    if (this.pinned.has(jointId)) {
      this.pinned.delete(jointId);
      this.flash(`已取消固定观察件 ${jointId}`, 'warn');
    } else {
      this.pinned.set(jointId, clonePose(this.pose).get(jointId));
      this.flash(`已固定观察件 ${jointId}：拖动其他杆时它保持不动`, 'warn');
    }
    this.render();
  }

  reselect() {
    if (!this.pendingDead && !this.inputId) return;
    const jointId = this.pendingDead?.jointId || this.inputId;
    const pinned = new Map(this.pinned);
    const r = reselectBranch(this.draft, this.pose, jointId, pinned);
    if (r.ok) {
      this.pose = r.pose;
      this.pendingDead = null;
      this.hideBanner();
      this.syncAnalysis();
      this.flash('已切换到另一装配支路，可继续沿新支路拖动。', 'warn');
    } else {
      this.flash('该位置另一支路也无解：' + r.message, 'error');
    }
  }

  // ---------- 示例 ----------
  loadFixture(name) {
    const builder = FIXTURES[name];
    if (!builder) return;
    const { draft, meta } = builder();
    this.draft = draft;
    this.inputId = meta.input;
    this.pinned.clear();
    this.pendingDead = null;
    this.replay = { active: false, index: 0 };
    this.barFirst = null;
    this.history.clear();
    this.updateUndoButton();
    this.hideBanner();
    this.conflict = { bars: new Set(), joints: new Set(), message: '' };
    this.reassemble(true);
    this.setTool('select');
    $('#meta-title').textContent = meta.title;
    $('#meta-desc').textContent = meta.description;
  }

  // ---------- 横幅与按钮 ----------
  flash(message, kind = 'warn', showReselect = false) {
    const banner = $('#banner');
    banner.className = 'banner show ' + kind;
    $('#banner-text').textContent = message;
    $('#btn-reselect').style.display = showReselect ? '' : 'none';
  }
  hideBanner() { $('#banner').className = 'banner'; }
  updateUndoButton() { $('#btn-undo').disabled = this.history.depth === 0; }
}
