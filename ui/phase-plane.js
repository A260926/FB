/**
 * Canvas rendering for the phase plane.
 *
 * World-to-screen conversion is centralised so hit testing (dragging initial
 * conditions) and drawing agree.
 */

import { STABILITY_COLORS } from '../src/stability.js';
import { TRAJECTORY_COLORS } from '../src/trajectory.js';

export const COLORS = Object.freeze({
  background: '#0e1726',
  grid: '#1b2b44',
  axis: '#50617d',
  tick: '#8595ad',
  trajectoryA: TRAJECTORY_COLORS[0],
  trajectoryB: TRAJECTORY_COLORS[1],
  initialA: '#40c057',
  initialB: '#ff922b',
  equilibrium: '#f8f9fa',
  branch: '#ffd43b',
  fold: '#f06595',
  hopf: '#22b8cf',
  limitCycle: '#adb5bd',
  text: '#e9ecef',
  muted: '#9aa7b8',
  criticalRing: '#7048e8',
});

const EQUILIBRIUM_RADIUS = 7;
const INITIAL_RADIUS = 8;
const HIT_RADIUS = 16;

export class PhasePlaneRenderer {
  constructor(canvas) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.view = { minX: -3.1, maxX: 3.1, minY: -3.1, maxY: 3.1 };
    this.width = 1;
    this.height = 1;
    this.padding = { left: 46, right: 18, top: 18, bottom: 36 };
    this.dragging = null;
    this.hoverHit = null;
  }

  resize(width, height, dpr) {
    this.width = width;
    this.height = height;
    this.canvas.width = Math.round(width * dpr);
    this.canvas.height = Math.round(height * dpr);
    this.canvas.style.width = `${width}px`;
    this.canvas.style.height = `${height}px`;
    this.ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  }

  setView(view) {
    this.view = view;
  }

  plotArea() {
    const { padding } = this;
    return {
      x: padding.left,
      y: padding.top,
      width: Math.max(10, this.width - padding.left - padding.right),
      height: Math.max(10, this.height - padding.top - padding.bottom),
    };
  }

  worldToScreen(x, y) {
    const { view } = this;
    const area = this.plotArea();
    return {
      x: area.x + ((x - view.minX) / (view.maxX - view.minX)) * area.width,
      y: area.y + area.height - ((y - view.minY) / (view.maxY - view.minY)) * area.height,
    };
  }

  screenToWorld(px, py) {
    const { view } = this;
    const area = this.plotArea();
    return {
      x: view.minX + ((px - area.x) / area.width) * (view.maxX - view.minX),
      y: view.minY + ((area.y + area.height - py) / area.height) * (view.maxY - view.minY),
    };
  }

  /** Canvas-local pointer coordinates from a DOM event. */
  pointerFromEvent(event) {
    const rect = this.canvas.getBoundingClientRect();
    return { x: event.clientX - rect.left, y: event.clientY - rect.top };
  }

  hitTestInitial(px, py, initialPoints, ids) {
    for (const id of ids) {
      const point = initialPoints[id];
      if (!point) continue;
      const screen = this.worldToScreen(point.x, point.y);
      if (Math.hypot(screen.x - px, screen.y - py) <= HIT_RADIUS) {
        return { kind: 'initial', id, point };
      }
    }
    return null;
  }

  clear() {
    const { ctx } = this;
    ctx.fillStyle = COLORS.background;
    ctx.fillRect(0, 0, this.width, this.height);
  }

  drawGrid() {
    const ctx = this.ctx;
    const area = this.plotArea();
    const { view } = this;
    const spanX = view.maxX - view.minX;
    const spanY = view.maxY - view.minY;
    const targetTicks = 8;
    const stepX = niceStep(spanX / targetTicks);
    const stepY = niceStep(spanY / targetTicks);

    ctx.save();
    ctx.strokeStyle = COLORS.grid;
    ctx.lineWidth = 1;
    ctx.font = '12px ui-monospace, SFMono-Regular, Menlo, monospace';
    ctx.fillStyle = COLORS.tick;

    const startX = Math.ceil(view.minX / stepX) * stepX;
    for (let x = startX; x <= view.maxX + 1e-9; x += stepX) {
      const screen = this.worldToScreen(x, 0);
      ctx.beginPath();
      ctx.moveTo(screen.x, area.y);
      ctx.lineTo(screen.x, area.y + area.height);
      ctx.stroke();
      ctx.fillText(formatTick(x, stepX), screen.x + 3, area.y + area.height + 16);
    }

    const startY = Math.ceil(view.minY / stepY) * stepY;
    for (let y = startY; y <= view.maxY + 1e-9; y += stepY) {
      const screen = this.worldToScreen(0, y);
      ctx.beginPath();
      ctx.moveTo(area.x, screen.y);
      ctx.lineTo(area.x + area.width, screen.y);
      ctx.stroke();
      ctx.textAlign = 'right';
      ctx.fillText(formatTick(y, stepY), area.x - 6, screen.y + 4);
      ctx.textAlign = 'left';
    }

    // Axes at the origin when the origin is in view.
    ctx.strokeStyle = COLORS.axis;
    ctx.lineWidth = 1;
    if (view.minX <= 0 && view.maxX >= 0) {
      const origin = this.worldToScreen(0, 0);
      ctx.beginPath();
      ctx.moveTo(origin.x, area.y);
      ctx.lineTo(origin.x, area.y + area.height);
      ctx.stroke();
    }
    if (view.minY <= 0 && view.maxY >= 0) {
      const origin = this.worldToScreen(0, 0);
      ctx.beginPath();
      ctx.moveTo(area.x, origin.y);
      ctx.lineTo(area.x + area.width, origin.y);
      ctx.stroke();
    }

    // Axis labels.
    ctx.fillStyle = COLORS.muted;
    ctx.fillText('x', area.x + area.width - 4, this.worldToScreen(0, 0).y - 8);
    ctx.fillText('y', this.worldToScreen(0, 0).x + 6, area.y + 10);
    ctx.strokeStyle = COLORS.axis;
    ctx.strokeRect(area.x + 0.5, area.y + 0.5, area.width - 1, area.height - 1);
    ctx.restore();
  }

  drawReferenceCurves(referenceCurves) {
    const ctx = this.ctx;
    for (const curve of referenceCurves) {
      if (!curve.points?.length) continue;
      ctx.save();
      ctx.strokeStyle = COLORS.limitCycle;
      ctx.lineWidth = 1.5;
      ctx.setLineDash([5, 5]);
      ctx.beginPath();
      curve.points.forEach((point, index) => {
        const screen = this.worldToScreen(point.x, point.y);
        if (index === 0) ctx.moveTo(screen.x, screen.y);
        else ctx.lineTo(screen.x, screen.y);
      });
      ctx.stroke();
      ctx.restore();

      // Label the closed orbit near its top-right so students can tie the
      // dashed ring to the annotation without hovering.
      const labelPoint = this.worldToScreen(curve.points[Math.floor(curve.points.length / 8)].x, curve.points[Math.floor(curve.points.length / 8)].y);
      ctx.save();
      ctx.fillStyle = COLORS.limitCycle;
      ctx.font = '11px ui-monospace, Menlo, monospace';
      ctx.fillText(curve.label, labelPoint.x + 6, labelPoint.y - 6);
      ctx.restore();
    }
  }

  drawTrajectory(trajectory, visible = true) {
    if (!visible) return;
    const ctx = this.ctx;
    ctx.save();
    ctx.strokeStyle = trajectory.color;
    ctx.lineWidth = 1.75;
    ctx.globalAlpha = 0.9;
    ctx.beginPath();
    let penDown = false;
    for (const segment of trajectory.backwardSegments ?? []) {
      const screen = this.worldToScreen(segment.x, segment.y);
      if (!penDown) {
        ctx.moveTo(screen.x, screen.y);
        penDown = true;
      } else {
        ctx.lineTo(screen.x, screen.y);
      }
    }
    const forward = trajectory.segments ?? [];
    forward.forEach((point) => {
      const screen = this.worldToScreen(point.x, point.y);
      if (!penDown) {
        ctx.moveTo(screen.x, screen.y);
        penDown = true;
      } else {
        ctx.lineTo(screen.x, screen.y);
      }
    });
    ctx.stroke();

    // Direction arrow at roughly two thirds along the forward path.
    if (forward.length > 6) {
      const i = Math.floor(forward.length * 0.66);
      const a = this.worldToScreen(forward[i - 1].x, forward[i - 1].y);
      const b = this.worldToScreen(forward[i].x, forward[i].y);
      drawArrowHead(ctx, a, b, trajectory.color);
    }
    ctx.restore();
  }

  drawInitialPoint(initial, active, isDragging) {
    const ctx = this.ctx;
    const screen = this.worldToScreen(initial.x, initial.y);
    ctx.save();
    if (active) {
      ctx.beginPath();
      ctx.strokeStyle = initial.color;
      ctx.lineWidth = 2;
      ctx.arc(screen.x, screen.y, INITIAL_RADIUS + 3, 0, Math.PI * 2);
      ctx.stroke();
    }
    ctx.beginPath();
    ctx.fillStyle = initial.color;
    ctx.arc(screen.x, screen.y, isDragging ? INITIAL_RADIUS + 2 : INITIAL_RADIUS, 0, Math.PI * 2);
    ctx.fill();
    ctx.fillStyle = '#0e1726';
    ctx.font = 'bold 11px ui-monospace, Menlo, monospace';
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    ctx.fillText(initial.id, screen.x, screen.y + 0.5);
    ctx.restore();
  }

  drawEquilibrium(equilibrium, selected, hovered) {
    const ctx = this.ctx;
    const screen = this.worldToScreen(equilibrium.x, equilibrium.y);
    const stability = equilibrium.stability;
    const color = stability?.color ?? STABILITY_COLORS.undetermined;
    const critical = stability?.critical ?? true;
    ctx.save();

    // Critical / undetermined points get a dashed warning ring so the state is
    // visible even when the fill colour is similar between systems.
    if (critical) {
      ctx.beginPath();
      ctx.setLineDash([4, 3]);
      ctx.strokeStyle = COLORS.criticalRing;
      ctx.lineWidth = 2;
      ctx.arc(screen.x, screen.y, EQUILIBRIUM_RADIUS + 6, 0, Math.PI * 2);
      ctx.stroke();
      ctx.setLineDash([]);
    }
    if (selected) {
      ctx.beginPath();
      ctx.strokeStyle = COLORS.branch;
      ctx.lineWidth = 2.5;
      ctx.arc(screen.x, screen.y, EQUILIBRIUM_RADIUS + 7, 0, Math.PI * 2);
      ctx.stroke();
    }
    if (hovered) {
      ctx.beginPath();
      ctx.strokeStyle = '#ffffff';
      ctx.lineWidth = 1.5;
      ctx.arc(screen.x, screen.y, EQUILIBRIUM_RADIUS + 10, 0, Math.PI * 2);
      ctx.stroke();
    }

    if (stability?.kind === 'saddle') {
      // Draw the two stable/unstable directions as small strokes for clarity,
      // but keep the fill consistent with the legend.
      ctx.fillStyle = color;
      ctx.beginPath();
      ctx.arc(screen.x, screen.y, EQUILIBRIUM_RADIUS, 0, Math.PI * 2);
      ctx.fill();
      ctx.strokeStyle = COLORS.background;
      ctx.lineWidth = 1.5;
      ctx.beginPath();
      ctx.moveTo(screen.x - EQUILIBRIUM_RADIUS * 0.7, screen.y - EQUILIBRIUM_RADIUS * 0.7);
      ctx.lineTo(screen.x + EQUILIBRIUM_RADIUS * 0.7, screen.y + EQUILIBRIUM_RADIUS * 0.7);
      ctx.moveTo(screen.x + EQUILIBRIUM_RADIUS * 0.7, screen.y - EQUILIBRIUM_RADIUS * 0.7);
      ctx.lineTo(screen.x - EQUILIBRIUM_RADIUS * 0.7, screen.y + EQUILIBRIUM_RADIUS * 0.7);
      ctx.stroke();
    } else if (stability?.kind === 'stable' || stability?.kind === 'unstable') {
      ctx.fillStyle = color;
      ctx.beginPath();
      ctx.arc(screen.x, screen.y, EQUILIBRIUM_RADIUS, 0, Math.PI * 2);
      ctx.fill();
      ctx.strokeStyle = '#ffffff';
      ctx.lineWidth = 1.25;
      if (stability.kind === 'stable') {
        ctx.beginPath();
        ctx.arc(screen.x, screen.y, EQUILIBRIUM_RADIUS, 0, Math.PI * 2);
        ctx.stroke();
      } else {
        ctx.beginPath();
        ctx.arc(screen.x, screen.y, EQUILIBRIUM_RADIUS + 2.5, 0, Math.PI * 2);
        ctx.stroke();
      }
    } else {
      ctx.fillStyle = color;
      ctx.beginPath();
      ctx.arc(screen.x, screen.y, EQUILIBRIUM_RADIUS, 0, Math.PI * 2);
      ctx.fill();
    }
    ctx.restore();
  }

  drawBranch(branch, direction) {
    if (!branch) return;
    const ctx = this.ctx;
    const entries = branch.entries;
    if (entries.length < 2) return;
    ctx.save();
    ctx.strokeStyle = COLORS.branch;
    ctx.lineWidth = 2.5;
    ctx.beginPath();
    entries.forEach((entry, index) => {
      const screen = this.worldToScreen(entry.point.x, entry.point.y);
      if (index === 0) ctx.moveTo(screen.x, screen.y);
      else ctx.lineTo(screen.x, screen.y);
    });
    ctx.stroke();

    // Small direction ticks along the branch.
    ctx.fillStyle = COLORS.branch;
    for (let i = 6; i < entries.length; i += 10) {
      const a = this.worldToScreen(entries[i - 1].point.x, entries[i - 1].point.y);
      const b = this.worldToScreen(entries[i].point.x, entries[i].point.y);
      drawArrowHead(ctx, a, b, COLORS.branch, 5);
    }

    for (const fold of branch.folds) {
      const screen = this.worldToScreen(fold.x, fold.y);
      ctx.beginPath();
      ctx.fillStyle = COLORS.fold;
      ctx.arc(screen.x, screen.y, 6, 0, Math.PI * 2);
      ctx.fill();
      ctx.strokeStyle = '#ffffff';
      ctx.lineWidth = 1;
      ctx.stroke();
    }
    for (const hopf of branch.hopfPoints) {
      const screen = this.worldToScreen(hopf.x, hopf.y);
      ctx.beginPath();
      ctx.fillStyle = COLORS.hopf;
      ctx.arc(screen.x, screen.y, 6, 0, Math.PI * 2);
      ctx.fill();
      ctx.strokeStyle = '#ffffff';
      ctx.lineWidth = 1;
      ctx.stroke();
    }

    const current = branch.current.point;
    const screen = this.worldToScreen(current.x, current.y);
    ctx.beginPath();
    ctx.strokeStyle = COLORS.branch;
    ctx.lineWidth = 2;
    ctx.arc(screen.x, screen.y, 10, 0, Math.PI * 2);
    ctx.stroke();
    ctx.restore();
  }

  drawStatus(text) {
    const ctx = this.ctx;
    ctx.save();
    ctx.font = '12px ui-monospace, Menlo, monospace';
    ctx.fillStyle = COLORS.muted;
    ctx.textAlign = 'right';
    ctx.fillText(text, this.width - this.padding.right, 14);
    ctx.restore();
  }

  drawLegend() {
    const ctx = this.ctx;
    const items = [
      ['稳定', STABILITY_COLORS.stable],
      ['鞍点', STABILITY_COLORS.saddle],
      ['不稳定', STABILITY_COLORS.unstable],
      ['临界 / 未决', STABILITY_COLORS.critical],
    ];
    ctx.save();
    ctx.font = '12px ui-monospace, Menlo, monospace';
    const area = this.plotArea();
    let x = area.x + 10;
    const y = area.y + 14;
    for (const [label, color] of items) {
      ctx.fillStyle = color;
      ctx.beginPath();
      ctx.arc(x + 4, y, 4, 0, Math.PI * 2);
      ctx.fill();
      ctx.fillStyle = COLORS.text;
      ctx.fillText(label, x + 12, y + 4);
      x += 20 + ctx.measureText(label).width;
    }
    ctx.restore();
  }
}

function drawArrowHead(ctx, from, to, color, size = 7) {
  const dx = to.x - from.x;
  const dy = to.y - from.y;
  const length = Math.hypot(dx, dy);
  if (length < 1e-6) return;
  const ux = dx / length;
  const uy = dy / length;
  const px = -uy;
  const py = ux;
  ctx.save();
  ctx.fillStyle = color;
  ctx.beginPath();
  ctx.moveTo(to.x, to.y);
  ctx.lineTo(to.x - ux * size + px * size * 0.45, to.y - uy * size + py * size * 0.45);
  ctx.lineTo(to.x - ux * size - px * size * 0.45, to.y - uy * size - py * size * 0.45);
  ctx.closePath();
  ctx.fill();
  ctx.restore();
}

function niceStep(raw) {
  if (!Number.isFinite(raw) || raw <= 0) return 1;
  const exponent = Math.floor(Math.log10(raw));
  const base = raw / 10 ** exponent;
  const snapped = base <= 1 ? 1 : base <= 2 ? 2 : base <= 5 ? 5 : 10;
  return snapped * 10 ** exponent;
}

function formatTick(value, step) {
  const decimals = Math.max(0, -Math.floor(Math.log10(step) + 1e-9));
  const rounded = Math.abs(value) < step * 0.5 ? 0 : value;
  return rounded.toFixed(decimals);
}
