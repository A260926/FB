/**
 * Workbench chrome and interaction wiring.
 *
 * The DOM layer is intentionally thin: all numerical decisions live in
 * src/ and are covered by node tests.  This file only translates input into
 * session calls and turns session state into text/canvas output.
 */

import { SYSTEM_LIST, referenceCurvePoints } from '../src/systems.js';
import { findEquilibria } from '../src/equilibria.js';
import { formatEigenvalue } from '../src/stability.js';
import { PhasePlaneRenderer } from './phase-plane.js';
import { BifurcationRenderer } from './bifurcation.js';

const CONTINUATION_TICK_MS = 70;
const INITIAL_IDS = ['A', 'B'];

export class WorkbenchApp {
  constructor(root, session) {
    this.root = root;
    this.session = session;
    this.visible = { A: true, B: true };
    this.continuationTimer = null;
    this.rafPending = false;
    this.hoverEquilibrium = null;
    this.equilibriumCache = null;
    this.equilibriumCacheKey = '';
    this.phase = new PhasePlaneRenderer(root.querySelector('#phase-canvas'));
    this.bifurcation = new BifurcationRenderer(root.querySelector('#branch-canvas'));
    this.bindControls();
    this.bindCanvas();
    this.resize();
    this.renderAll();
  }

  bindControls() {
    const q = (selector) => this.root.querySelector(selector);

    this.systemSelect = q('#system-select');
    for (const system of SYSTEM_LIST) {
      const option = document.createElement('option');
      option.value = system.id;
      option.textContent = `${system.name}（${system.shortName}）`;
      this.systemSelect.append(option);
    }
    this.systemSelect.value = this.session.systemId;
    this.systemSelect.addEventListener('change', () => {
      this.stopContinuation();
      this.session.setSystem(this.systemSelect.value);
      this.bifurcation.autoRange = true;
      this.equilibriumCache = null;
      this.renderAll();
    });

    this.muInput = q('#mu-input');
    this.muInput.addEventListener('input', () => {
      const value = Number(this.muInput.value);
      if (!Number.isFinite(value)) {
        this.muInput.setCustomValidity('需要有限数值');
        return;
      }
      this.muInput.setCustomValidity('');
      this.session.setMu(value);
      this.equilibriumCache = null;
      this.syncMuUi();
      this.scheduleRender();
    });
    // Re-sync after editing so a value clamped by the system range is shown.
    this.muInput.addEventListener('change', () => {
      this.syncMuUi(true);
    });

    this.muSlider = q('#mu-slider');
    this.muSlider.addEventListener('input', () => {
      this.session.setMu(Number(this.muSlider.value));
      this.equilibriumCache = null;
      this.syncMuUi();
      this.scheduleRender();
    });

    q('#reset-mu').addEventListener('click', () => {
      this.session.setMu(this.session.system.defaultMu);
      this.equilibriumCache = null;
      this.syncMuUi();
      this.scheduleRender();
    });

    this.initialInputs = {
      A: { x: q('#init-a-x'), y: q('#init-a-y') },
      B: { x: q('#init-b-x'), y: q('#init-b-y') },
    };
    for (const id of INITIAL_IDS) {
      for (const axis of ['x', 'y']) {
        this.initialInputs[id][axis].addEventListener('input', () => {
          this.applyInitialInputs(id, false);
        });
        this.initialInputs[id][axis].addEventListener('change', () => {
          this.applyInitialInputs(id, true);
        });
      }
    }

    q('#show-a').addEventListener('change', () => {
      this.visible.A = q('#show-a').checked;
      this.scheduleRender();
    });
    q('#show-b').addEventListener('change', () => {
      this.visible.B = q('#show-b').checked;
      this.scheduleRender();
    });

    q('#reset-initials').addEventListener('click', () => {
      this.session.resetInitialPoints();
      this.syncInitialInputs();
      this.scheduleRender();
    });

    q('#step-prev').addEventListener('click', () => {
      this.stopContinuation();
      const result = this.session.undoContinuation();
      if (!result.ok && result.failure) this.showFailure(result.failure, '回退');
      this.renderAll();
    });
    q('#step-next').addEventListener('click', () => {
      this.stopContinuation();
      const result = this.session.stepContinuation();
      if (!result.ok) this.showFailure(result.failure, '单步');
      this.renderAll();
    });
    q('#run-toggle').addEventListener('click', () => this.toggleContinuationRun());
    q('#reset-branch').addEventListener('click', () => {
      this.stopContinuation();
      this.session.clearContinuation();
      this.renderAll();
    });
    q('#continuation-ds').addEventListener('change', () => {
      const value = Number(this.root.querySelector('#continuation-ds').value);
      if (!Number.isFinite(value) || value <= 0) return;
      this.session.branchDs = Math.min(1, Math.max(1e-4, value));
      if (this.session.branch) this.session.branch.ds = this.session.branchDs;
    });
    q('#continuation-direction').addEventListener('change', (event) => {
      this.session.branchDirection = event.target.value === 'positive' ? 1 : -1;
    });
    q('#fit-branch').addEventListener('click', () => {
      if (this.session.branch) {
        this.bifurcation.fitToBranch(this.session.branch);
      } else {
        this.bifurcation.autoRange = true;
        this.bifurcation.setAutoRange(this.session.system);
      }
      this.scheduleRender();
    });

    this.root.addEventListener('keydown', (event) => {
      if (event.key === 'Escape') this.stopContinuation();
    });
  }

  bindCanvas() {
    const canvas = this.phase.canvas;
    canvas.addEventListener('pointerdown', (event) => {
      const pointer = this.phase.pointerFromEvent(event);
      const hit = this.phase.hitTestInitial(pointer.x, pointer.y, this.session.initialPoints, INITIAL_IDS);
      if (hit) {
        this.phase.dragging = hit.id;
        this.session.setActiveInitial(hit.id);
        canvas.setPointerCapture(event.pointerId);
        canvas.style.cursor = 'grabbing';
        this.scheduleRender();
        return;
      }
      const equilibrium = this.equilibriumHit(pointer);
      if (equilibrium) {
        this.session.selectEquilibrium(equilibrium);
        this.renderAll();
      }
    });
    canvas.addEventListener('pointermove', (event) => {
      const pointer = this.phase.pointerFromEvent(event);
      if (this.phase.dragging) {
        const world = this.phase.screenToWorld(pointer.x, pointer.y);
        this.session.setInitialPoint(this.phase.dragging, world.x, world.y);
        this.syncInitialInputs();
        this.scheduleRender();
        return;
      }
      const hit = this.phase.hitTestInitial(pointer.x, pointer.y, this.session.initialPoints, INITIAL_IDS);
      const equilibrium = this.equilibriumHit(pointer);
      this.hoverEquilibrium = equilibrium ? equilibrium.index : null;
      canvas.style.cursor = hit || equilibrium ? 'grab' : 'default';
      this.scheduleRender();
    });
    canvas.addEventListener('pointerup', (event) => {
      if (this.phase.dragging) {
        this.phase.dragging = null;
        canvas.style.cursor = 'default';
        try {
          canvas.releasePointerCapture(event.pointerId);
        } catch {
          /* ignore */
        }
        this.scheduleRender();
      }
    });
    canvas.addEventListener('pointercancel', () => {
      this.phase.dragging = null;
    });

    const branchCanvas = this.bifurcation.canvas;
    let branchDrag = null;
    let branchHover = null;
    branchCanvas.addEventListener('pointerdown', (event) => {
      const pointer = this.pointerLocal(branchCanvas, event);
      const hit = this.branchHit(pointer);
      if (hit) {
        // Jump the parameter to the branch point itself; the branch remains
        // intact and the phase plane now shows that equilibrium.
        this.session.setMuUnclamped(hit.mu);
        const equilibria = this.equilibria();
        const nearest = equilibria.reduce((best, candidate) => {
          if (!best) return candidate;
          const distance = Math.abs(candidate.x - hit.x) + Math.abs(candidate.y - 0);
          const bestDistance = Math.abs(best.x - hit.x) + Math.abs(best.y - 0);
          return distance < bestDistance ? candidate : best;
        }, null);
        if (nearest) this.session.selectEquilibrium(nearest);
        this.syncMuUi(true);
        this.renderAll();
        return;
      }
      branchDrag = { x: pointer.x, y: pointer.y, range: { ...this.bifurcation.range } };
      branchCanvas.setPointerCapture(event.pointerId);
      branchCanvas.style.cursor = 'grabbing';
    });
    branchCanvas.addEventListener('pointermove', (event) => {
      const pointer = this.pointerLocal(branchCanvas, event);
      if (branchDrag) {
        const area = this.bifurcation.plotArea();
        const muPerPx = (branchDrag.range.muMax - branchDrag.range.muMin) / area.width;
        const xPerPx = (branchDrag.range.xMax - branchDrag.range.xMin) / area.height;
        const shiftMu = (pointer.x - branchDrag.x) * muPerPx;
        const shiftX = (pointer.y - branchDrag.y) * xPerPx;
        this.bifurcation.setRange({
          muMin: branchDrag.range.muMin - shiftMu,
          muMax: branchDrag.range.muMax - shiftMu,
          xMin: branchDrag.range.xMin + shiftX,
          xMax: branchDrag.range.xMax + shiftX,
        });
        this.scheduleRender();
        return;
      }
      branchHover = this.branchHit(pointer);
      branchCanvas.style.cursor = branchHover ? 'pointer' : 'grab';
      this.scheduleRender();
    });
    branchCanvas.addEventListener('pointerup', (event) => {
      branchDrag = null;
      branchCanvas.style.cursor = 'grab';
      try {
        branchCanvas.releasePointerCapture(event.pointerId);
      } catch {
        /* ignore */
      }
    });
    branchCanvas.addEventListener('pointerleave', () => {
      branchHover = null;
      this.scheduleRender();
    });
    branchCanvas.addEventListener(
      'wheel',
      (event) => {
        event.preventDefault();
        const pointer = this.pointerLocal(branchCanvas, event);
        const area = this.bifurcation.plotArea();
        const range = this.bifurcation.range;
        const focusMu = range.muMin + ((pointer.x - area.x) / area.width) * (range.muMax - range.muMin);
        const focusX = range.xMin + ((area.y + area.height - pointer.y) / area.height) * (range.xMax - range.xMin);
        const zoom = event.deltaY < 0 ? 0.8 : 1.25;
        this.bifurcation.setRange({
          muMin: focusMu - (focusMu - range.muMin) * zoom,
          muMax: focusMu + (range.muMax - focusMu) * zoom,
          xMin: focusX - (focusX - range.xMin) * zoom,
          xMax: focusX + (range.xMax - focusX) * zoom,
        });
        this.scheduleRender();
      },
      { passive: false },
    );

    this.resizeObserver = new ResizeObserver(() => this.resize());
    this.resizeObserver.observe(this.root.querySelector('#phase-wrap'));
    this.resizeObserver.observe(this.root.querySelector('#branch-wrap'));
    window.addEventListener('resize', () => this.resize());
  }

  pointerLocal(canvas, event) {
    const rect = canvas.getBoundingClientRect();
    return { x: event.clientX - rect.left, y: event.clientY - rect.top };
  }

  branchHit(pointer) {
    if (!this.session.branch) return null;
    for (const entry of this.session.branch.entries) {
      const point = entry.point;
      const screen = this.bifurcation.muToScreen(point.mu, point.x);
      if (Math.hypot(screen.x - pointer.x, screen.y - pointer.y) < 8) {
        return { x: point.x, mu: point.mu };
      }
    }
    return null;
  }

  equilibriumHit(pointer) {
    const equilibria = this.equilibria();
    for (let index = 0; index < equilibria.length; index += 1) {
      const equilibrium = equilibria[index];
      if (!Number.isFinite(equilibrium.x) || !Number.isFinite(equilibrium.y)) continue;
      const screen = this.phase.worldToScreen(equilibrium.x, equilibrium.y);
      if (Math.hypot(screen.x - pointer.x, screen.y - pointer.y) <= 14) {
        return { ...equilibrium, index };
      }
    }
    return null;
  }

  applyInitialInputs(id, commit) {
    const inputs = this.initialInputs[id];
    const x = Number(inputs.x.value);
    const y = Number(inputs.y.value);
    if (!Number.isFinite(x) || !Number.isFinite(y)) {
      inputs.x.setCustomValidity('需要有限数值');
      inputs.y.setCustomValidity('需要有限数值');
      return;
    }
    inputs.x.setCustomValidity('');
    inputs.y.setCustomValidity('');
    this.session.setInitialPoint(id, x, y);
    this.session.setActiveInitial(id);
    if (commit) this.syncInitialInputs();
    this.scheduleRender();
  }

  syncInitialInputs() {
    for (const id of INITIAL_IDS) {
      const point = this.session.initialPoints[id];
      this.initialInputs[id].x.value = point.x.toFixed(2);
      this.initialInputs[id].y.value = point.y.toFixed(2);
    }
  }

  syncMuUi(forceText = false) {
    const { mu, system } = this.session;
    this.muSlider.min = system.parameterRange.min;
    this.muSlider.max = system.parameterRange.max;
    this.muSlider.step = system.parameterRange.step;
    this.muSlider.value = mu;
    // While the user is typing a number, don't overwrite it; on change/commit
    // and on external updates reflect the clamped session value.
    if (forceText || document.activeElement !== this.muInput) {
      this.muInput.value = mu.toFixed(3);
    }
  }

  equilibria() {
    const key = `${this.session.systemId}:${this.session.mu.toFixed(12)}`;
    if (this.equilibriumCacheKey !== key || !this.equilibriumCache) {
      this.equilibriumCache = findEquilibria(this.session.system, this.session.mu);
      this.equilibriumCacheKey = key;
    }
    return this.equilibriumCache;
  }

  toggleContinuationRun() {
    if (this.session.branchRunning) {
      this.stopContinuation();
      this.renderAll();
      return;
    }
    // Resume only while the selection still matches the branch's seed.  A
    // different selected equilibrium means the student wants a new branch.
    if (!this.session.branch || this.selectionDiffersFromBranchSeed()) {
      const started = this.session.startContinuation({
        direction: this.session.branchDirection,
        ds: this.session.branchDs,
      });
      if (!started.ok) {
        this.showFailure({ reason: started.reason }, '启动延拓');
        this.renderAll();
        return;
      }
    }
    this.session.setBranchRunning(true);
    this.root.querySelector('#run-toggle').textContent = '暂停';
    this.root.querySelector('#run-toggle').dataset.running = 'true';
    this.continuationTimer = setInterval(() => this.continuationTick(), CONTINUATION_TICK_MS);
    this.scheduleRender();
  }

  selectionDiffersFromBranchSeed() {
    const branch = this.session.branch;
    const selected = this.session.selectedEquilibrium;
    if (!branch || !selected) return Boolean(branch);
    const seed = branch.entries[0].point;
    const tolerance = 1e-8;
    return (
      Math.abs(seed.x - selected.x) > tolerance ||
      Math.abs(seed.y - selected.y) > tolerance ||
      Math.abs(seed.mu - selected.mu) > tolerance
    );
  }

  continuationTick() {
    if (!this.session.branchRunning) {
      this.stopContinuation();
      return;
    }
    const result = this.session.stepContinuation();
    if (!result.ok) {
      this.stopContinuation();
      this.showFailure(result.failure, '延拓暂停');
    }
    this.scheduleRender();
  }

  stopContinuation() {
    if (this.continuationTimer) {
      clearInterval(this.continuationTimer);
      this.continuationTimer = null;
    }
    this.session.setBranchRunning(false);
    const toggle = this.root.querySelector('#run-toggle');
    if (toggle) {
      toggle.textContent = '继续延拓';
      delete toggle.dataset.running;
    }
  }

  showFailure(failure, contextLabel) {
    if (!failure) return;
    const panel = this.root.querySelector('#continuation-status');
    panel.dataset.state = 'failure';
    const last = failure.lastConvergedPoint;
    const tried = (failure.attempted ?? [])
      .map((attempt) => `ds=${formatNumber(attempt.ds)}：${attempt.reason}`)
      .join('；');
    panel.innerHTML = `
      <p class="status-title">${contextLabel}：失败，已停在最后一个收敛点</p>
      <p>原因：${escapeHtml(failure.reason ?? '未知')}</p>
      ${last ? `<p>最后收敛点 μ = ${formatNumber(last.mu, 6)}，x = ${formatNumber(last.x, 6)}，y = ${formatNumber(last.y, 6)}，弧长 s = ${formatNumber(last.arclength, 6)}</p>` : ''}
      ${failure.residual !== undefined ? `<p>该次尝试残差 max|F| = ${formatScientific(failure.residual)}</p>` : ''}
      ${tried ? `<p>已尝试步长：${escapeHtml(tried)}</p>` : ''}
      <p>可回退一步、减小步长后继续，或清除分支重新开始。</p>
    `;
  }

  resize() {
    const phaseWrap = this.root.querySelector('#phase-wrap');
    const branchWrap = this.root.querySelector('#branch-wrap');
    const dpr = Math.min(window.devicePixelRatio || 1, 2.5);
    const phaseWidth = phaseWrap.clientWidth || 520;
    const phaseHeight = phaseWrap.clientHeight || 520;
    this.phase.resize(phaseWidth, phaseHeight, dpr);
    const branchWidth = branchWrap.clientWidth || 520;
    const branchHeight = branchWrap.clientHeight || 280;
    this.bifurcation.resize(branchWidth, branchHeight, dpr);
    this.phase.setView(this.session.system.view);
    if (this.bifurcation.autoRange) this.bifurcation.setAutoRange(this.session.system);
    this.scheduleRender();
  }

  scheduleRender() {
    if (this.rafPending) return;
    this.rafPending = true;
    requestAnimationFrame(() => {
      this.rafPending = false;
      this.renderAll();
    });
  }

  renderAll() {
    this.renderHeader();
    this.renderPhasePlane();
    this.renderBranch();
    this.renderEquilibriaTable();
    this.renderVariableList();
    this.renderTrajectoryReadout();
    this.syncMuUi();
  }

  renderHeader() {
    const system = this.session.system;
    const q = (selector) => this.root.querySelector(selector);
    q('#system-name').textContent = system.name;
    q('#system-family').textContent = system.family;
    q('#equations').innerHTML = system.equations
      .map((equation) => `<li><code>${escapeHtml(equation)}</code></li>`)
      .join('');
    q('#system-note').textContent = system.note;
    q('#stability-tolerance').textContent = `临界带 |Re λ| ≤ ${formatScientific(1e-7)}`;

    const toggle = q('#run-toggle');
    if (!this.session.branchRunning) toggle.textContent = this.session.branch ? '继续延拓' : '开始延拓';
    toggle.disabled = !this.session.selectedEquilibrium && !this.session.branch;
  }

  renderPhasePlane() {
    this.phase.setView(this.session.system.view);
    this.phase.clear();
    this.phase.drawGrid();

    const reference = referenceCurvePoints(this.session.system, this.session.mu);
    this.phase.drawReferenceCurves(reference);

    const trajectories = this.session.getTrajectories();
    for (const trajectory of trajectories) {
      this.phase.drawTrajectory(trajectory, this.visible[trajectory.id]);
      if (this.visible[trajectory.id]) {
        this.phase.drawInitialPoint(
          this.session.initialPoints[trajectory.id],
          this.session.activeInitial === trajectory.id,
          this.phase.dragging === trajectory.id,
        );
      }
    }

    const equilibria = this.equilibria();
    const selected = this.session.selectedEquilibrium;
    equilibria.forEach((equilibrium, index) => {
      const isSelected =
        selected &&
        Math.abs(equilibrium.x - selected.x) < 1e-6 &&
        Math.abs(equilibrium.y - selected.y) < 1e-6;
      this.phase.drawEquilibrium(equilibrium, Boolean(isSelected), this.hoverEquilibrium === index);
    });

    this.phase.drawBranch(this.session.branch, this.session.branchDirection);
    this.phase.drawLegend();
    const h = this.session.trajectoryOptions.h;
    this.phase.drawStatus(`μ = ${formatNumber(this.session.mu, 4)}   RK4 h=${h}`);
  }

  renderBranch() {
    if (this.bifurcation.autoRange) {
      this.bifurcation.setAutoRange(this.session.system);
    }
    this.bifurcation.clear();
    this.bifurcation.drawGrid(this.session.system, this.session.branch);
    this.bifurcation.drawBranch(this.session.branch);
    if (!this.session.branch) {
      this.bifurcation.drawEmptyHint('选择平衡点后开始延拓，分支将在此显示');
    }
  }

  renderEquilibriaTable() {
    const tbody = this.root.querySelector('#equilibria-body');
    const equilibria = this.equilibria();
    const selected = this.session.selectedEquilibrium;
    const selectedIndex = selected ? this.session.getSelectedEquilibriumIndex() : null;
    tbody.innerHTML = '';
    if (!equilibria.length) {
      const row = tbody.insertRow();
      row.className = 'empty-row';
      const cell = row.insertCell();
      cell.colSpan = 6;
      cell.textContent = `当前 μ = ${formatNumber(this.session.mu)} 没有实平衡点`;
      return;
    }
    for (let index = 0; index < equilibria.length; index += 1) {
      const equilibrium = equilibria[index];
      const stability = equilibrium.stability;
      const row = tbody.insertRow();
      row.className = index === selectedIndex ? 'selected' : '';
      row.title = '点击选择为延拓起点（不会改变时间轨迹的初值）';
      row.addEventListener('click', () => {
        this.session.selectEquilibrium(equilibrium);
        this.renderAll();
      });
      const finished = equilibrium.ok !== false;
      const cells = [
        equilibrium.label ?? `${index}`,
        `(${formatNumber(equilibrium.x, 6)}, ${formatNumber(equilibrium.y, 6)})`,
        formatEigenvaluePair(stability?.eigenvalues),
        stabilityLabel(stability),
        formatScientific(equilibrium.residual),
        finished ? '已收敛' : `未收敛：${equilibrium.reason ?? '未知原因'}`,
      ];
      cells.forEach((value, cellIndex) => {
        const cell = row.insertCell();
        if (cellIndex === 3) {
          const badge = document.createElement('span');
          badge.className = `badge badge-${stability?.kind ?? 'undetermined'}`;
          badge.textContent = value;
          badge.style.borderColor = stability?.color ?? '';
          badge.style.color = stability?.color ?? '';
          cell.append(badge);
        } else {
          cell.textContent = value;
        }
      });
    }
  }

  renderVariableList() {
    const q = (selector) => this.root.querySelector(selector);
    const branch = this.session.branch;
    if (!branch) {
      q('#branch-empty').hidden = false;
      q('#branch-table').hidden = true;
      q('#branch-summary').innerHTML =
        '尚未延拓。先在平衡点表中选择起点，再用“单步”或“开始延拓”沿分支推进。';
      q('#fold-list').innerHTML = '';
      return;
    }
    q('#branch-empty').hidden = true;
    q('#branch-table').hidden = false;
    const tbody = q('#branch-body');
    tbody.innerHTML = '';
    const entries = [...branch.entries];
    for (let index = Math.max(0, entries.length - 14); index < entries.length; index += 1) {
      const entry = entries[index];
      const point = entry.point;
      const row = tbody.insertRow();
      if (index === entries.length - 1) row.className = 'current';
      const cells = [
        index,
        formatNumber(point.mu, 6),
        formatNumber(point.x, 6),
        formatNumber(point.y, 6),
        formatNumber(point.arclength, 6),
        formatScientific(point.residual),
        stabilityLabel(point.stability),
      ];
      cells.forEach((value) => {
        const cell = row.insertCell();
        cell.textContent = value;
      });
    }
    const summary = branch.summary();
    q('#branch-summary').textContent =
      `共 ${summary.points} 个收敛点；μ ∈ [${formatNumber(summary.muMin, 4)}, ${formatNumber(summary.muMax, 4)}]；` +
      `最大残差 ${formatScientific(summary.maxResidual)}；` +
      `折叠点 ${summary.folds} 个；Hopf 点 ${summary.hopfPoints} 个。`;
    const foldList = q('#fold-list');
    foldList.innerHTML = '';
    for (const fold of branch.folds) {
      foldList.append(
        specialItem(
          '折叠点',
          `μ=${formatNumber(fold.mu, 8)}，x=${formatNumber(fold.x, 8)}，det J=${formatScientific(fold.detJxy)}，残差 ${formatScientific(fold.residual)}${fold.refined ? '' : `（未完全细化：${fold.reason ?? '未知'}）`}`,
          fold.stability,
        ),
      );
    }
    for (const hopf of branch.hopfPoints) {
      foldList.append(
        specialItem(
          'Hopf 点',
          `μ=${formatNumber(hopf.mu, 8)}，x=${formatNumber(hopf.x, 8)}，Re λ=${formatScientific(hopf.eigenvalues[0]?.re ?? 0)}，虚部 ±${formatNumber(Math.abs(hopf.eigenvalues[0]?.im ?? 0), 6)}`,
          hopf.stability,
        ),
      );
    }
    if (branch.lastFailure) {
      this.showFailure(branch.lastFailure, '延拓');
    } else {
      const status = q('#continuation-status');
      status.dataset.state = 'ok';
      status.innerHTML = `<p class="status-title">延拓正常</p><p>步长 ds = ${formatNumber(this.session.branch?.ds ?? this.session.branchDs, 4)}，最后一次修正残差 ${formatScientific(branch.current.point.residual)}。</p>`;
    }
  }

  renderTrajectoryReadout() {
    const list = this.root.querySelector('#trajectory-list');
    list.innerHTML = '';
    const trajectories = this.session.getTrajectories();
    for (const trajectory of trajectories) {
      const card = document.createElement('div');
      card.className = 'trajectory-card';
      card.dataset.id = trajectory.id;
      const initial = trajectory.initial;
      const last = trajectory.segments[trajectory.segments.length - 1];
      const converged = trajectory.convergesTo;
      const limitText = !converged
        ? '未检测到明确吸引子'
        : converged.type === 'cycle'
          ? `趋近 ${escapeHtml(converged.label)}（μ = ${formatNumber(this.session.mu, 3)}）`
          : `趋近平衡点 ${escapeHtml(converged.label)}`;
      card.innerHTML = `
        <div class="trajectory-title"><span class="dot" style="background:${trajectory.color}"></span>初值 ${trajectory.id}
          <span class="identity">时间轨迹身份：初值 (${formatNumber(initial.x, 3)}, ${formatNumber(initial.y, 3)})</span>
        </div>
        <p>前向 ${trajectory.forwardTime} 时间单位；末点 (${formatNumber(last?.x, 3)}, ${formatNumber(last?.y, 3)})</p>
        <p>${limitText}</p>
      `;
      list.append(card);
    }
  }
}

function escapeHtml(value) {
  return String(value)
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;');
}

function formatNumber(value, digits = 4) {
  if (!Number.isFinite(value)) return '—';
  if (Math.abs(value) < 1e-12) return '0';
  return value.toFixed(digits);
}

function formatScientific(value) {
  if (!Number.isFinite(value)) return '—';
  if (value === 0) return '0';
  return value.toExponential(2).replace('e', '×10^');
}

function formatEigenvaluePair(eigenvalues) {
  if (!eigenvalues || eigenvalues.length < 2) return '—';
  return `λ₁=${formatEigenvalue(eigenvalues[0])}；λ₂=${formatEigenvalue(eigenvalues[1])}`;
}

function stabilityLabel(stability) {
  if (!stability) return '未决';
  if (stability.critical) return `${stability.label}（临界带内）`;
  return stability.label;
}

function specialItem(title, body, stability) {
  const item = document.createElement('p');
  item.className = 'special-item';
  const badge = document.createElement('span');
  badge.className = `badge badge-${stability?.kind ?? 'undetermined'}`;
  badge.textContent = title;
  if (stability?.color) badge.style.color = stability.color;
  item.append(badge, ` ${body}`);
  return item;
}
