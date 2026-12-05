/**
 * μ–x bifurcation diagram (branch view).
 *
 * Independently scrollable/zoomable.  The equilibrium branch drawn here is
 * the same object as the phase-plane branch; only the projection changes.
 */

import { COLORS } from './phase-plane.js';
import { STABILITY_COLORS } from '../src/stability.js';

const PADDING = { left: 50, right: 16, top: 16, bottom: 34 };

export class BifurcationRenderer {
  constructor(canvas) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.width = 1;
    this.height = 1;
    this.range = { muMin: -2, muMax: 2, xMin: -2.5, xMax: 2.5 };
    this.autoRange = true;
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

  plotArea() {
    return {
      x: PADDING.left,
      y: PADDING.top,
      width: Math.max(10, this.width - PADDING.left - PADDING.right),
      height: Math.max(10, this.height - PADDING.top - PADDING.bottom),
    };
  }

  setAutoRange(system) {
    const area = this.plotArea();
    const parameterRange = system.parameterRange;
    this.range = {
      muMin: parameterRange.min,
      muMax: parameterRange.max,
      xMin: -3,
      xMax: 3,
    };
    return area;
  }

  fitToBranch(branch) {
    const points = branch.points;
    const mus = points.map((point) => point.mu);
    const xs = points.map((point) => point.x);
    const muMin = Math.min(...mus);
    const muMax = Math.max(...mus);
    const xMin = Math.min(...xs);
    const xMax = Math.max(...xs);
    const padMu = Math.max((muMax - muMin) * 0.08, 0.05);
    const padX = Math.max((xMax - xMin) * 0.08, 0.05);
    this.range = {
      muMin: muMin - padMu,
      muMax: muMax + padMu,
      xMin: xMin - padX,
      xMax: xMax + padX,
    };
    this.autoRange = false;
  }

  setRange(range) {
    this.range = { ...range };
    this.autoRange = false;
  }

  muToScreen(mu, x) {
    const { range } = this;
    const area = this.plotArea();
    // Guard against a degenerate (zero-width) range from aggressive zooming.
    const spanMu = range.muMax - range.muMin;
    const spanX = range.xMax - range.xMin;
    const tx = spanMu > 0 ? (mu - range.muMin) / spanMu : 0.5;
    const ty = spanX > 0 ? (x - range.xMin) / spanX : 0.5;
    return {
      x: area.x + tx * area.width,
      y: area.y + area.height - ty * area.height,
    };
  }

  clear() {
    const ctx = this.ctx;
    ctx.fillStyle = COLORS.background;
    ctx.fillRect(0, 0, this.width, this.height);
  }

  drawGrid(system, branch) {
    const ctx = this.ctx;
    const area = this.plotArea();
    const { range } = this;
    const muStep = niceStep((range.muMax - range.muMin) / 6);
    const xStep = niceStep((range.xMax - range.xMin) / 6);

    ctx.save();
    ctx.strokeStyle = COLORS.grid;
    ctx.lineWidth = 1;
    ctx.font = '12px ui-monospace, Menlo, monospace';
    ctx.fillStyle = COLORS.tick;

    const startMu = Math.ceil(range.muMin / muStep) * muStep;
    for (let mu = startMu; mu <= range.muMax + 1e-9; mu += muStep) {
      const screen = this.muToScreen(mu, range.xMin);
      ctx.beginPath();
      ctx.moveTo(screen.x, area.y);
      ctx.lineTo(screen.x, area.y + area.height);
      ctx.stroke();
      ctx.fillText(formatTick(mu, muStep), screen.x + 2, area.y + area.height + 16);
    }
    const startX = Math.ceil(range.xMin / xStep) * xStep;
    for (let x = startX; x <= range.xMax + 1e-9; x += xStep) {
      const screen = this.muToScreen(range.muMin, x);
      ctx.beginPath();
      ctx.moveTo(area.x, screen.y);
      ctx.lineTo(area.x + area.width, screen.y);
      ctx.stroke();
      ctx.textAlign = 'right';
      ctx.fillText(formatTick(x, xStep), area.x - 6, screen.y + 4);
      ctx.textAlign = 'left';
    }
    ctx.strokeStyle = COLORS.axis;
    ctx.lineWidth = 1;
    if (range.muMin <= 0 && range.muMax >= 0) {
      const screen = this.muToScreen(0, range.xMin);
      ctx.beginPath();
      ctx.moveTo(screen.x, area.y);
      ctx.lineTo(screen.x, area.y + area.height);
      ctx.stroke();
    }
    if (range.xMin <= 0 && range.xMax >= 0) {
      const screen = this.muToScreen(range.muMin, 0);
      ctx.beginPath();
      ctx.moveTo(area.x, screen.y);
      ctx.lineTo(area.x + area.width, screen.y);
      ctx.stroke();
    }
    ctx.strokeRect(area.x + 0.5, area.y + 0.5, area.width - 1, area.height - 1);

    ctx.fillStyle = COLORS.muted;
    ctx.fillText(system.parameterName, area.x + area.width - 8, area.y + area.height + 30);
    ctx.textAlign = 'right';
    ctx.fillText(system.branchCoordinate, area.x - 30, area.y + 10);
    ctx.textAlign = 'left';
    ctx.restore();

    this.drawTheoryCurve(system, branch);
  }

  /** Closed-form reference curve of the built-in system, if available. */
  drawTheoryCurve(system, branch) {
    const ctx = this.ctx;
    const { range } = this;
    if (system.id !== 'saddleNode' && system.id !== 'hopf') return;
    const samples = 240;
    ctx.save();
    ctx.strokeStyle = 'rgba(173, 181, 189, 0.45)';
    ctx.lineWidth = 1;
    ctx.setLineDash([6, 4]);

    const branches = [];
    if (system.id === 'saddleNode') {
      // x = +√μ and x = -√μ are two separate arms of the same curve; each
      // arm is only defined for μ ≥ 0, so they are drawn separately.
      const startMu = Math.max(0, range.muMin);
      for (const sign of [1, -1]) {
        if (range.muMax < startMu) continue;
        const arm = [];
        for (let i = 0; i <= samples; i += 1) {
          const mu = startMu + ((range.muMax - startMu) * i) / samples;
          arm.push({ mu, x: sign * Math.sqrt(mu) });
        }
        branches.push(arm);
      }
    } else {
      const line = [];
      for (let i = 0; i <= samples; i += 1) {
        const mu = range.muMin + ((range.muMax - range.muMin) * i) / samples;
        line.push({ mu, x: 0 });
      }
      branches.push(line);
    }

    for (const arm of branches) {
      ctx.beginPath();
      arm.forEach((point, index) => {
        const screen = this.muToScreen(point.mu, point.x);
        if (index === 0) ctx.moveTo(screen.x, screen.y);
        else ctx.lineTo(screen.x, screen.y);
      });
      ctx.stroke();
    }
    ctx.restore();

    // Hopf point marker in theory.
    if (system.id === 'hopf') {
      const screen = this.muToScreen(0, 0);
      ctx.save();
      ctx.beginPath();
      ctx.strokeStyle = COLORS.hopf;
      ctx.lineWidth = 2;
      ctx.arc(screen.x, screen.y, 7, 0, Math.PI * 2);
      ctx.stroke();
      ctx.restore();
    }

    // Fold marker on the closed-form parabola so the fold μ=0 is visible even
    // before any continuation has been run.
    if (system.id === 'saddleNode' && range.muMin <= 0 && range.muMax >= 0 && range.xMin <= 0 && range.xMax >= 0) {
      const screen = this.muToScreen(0, 0);
      ctx.save();
      ctx.beginPath();
      ctx.fillStyle = COLORS.fold;
      ctx.moveTo(screen.x, screen.y - 7);
      ctx.lineTo(screen.x + 7, screen.y + 5);
      ctx.lineTo(screen.x - 7, screen.y + 5);
      ctx.closePath();
      ctx.fill();
      ctx.strokeStyle = '#ffffff';
      ctx.lineWidth = 1;
      ctx.stroke();
      ctx.restore();
    }
  }

  drawBranch(branch) {
    if (!branch) return;
    const ctx = this.ctx;
    const entries = branch.entries;
    if (entries.length < 2) return;
    ctx.save();

    // Draw the branch as short coloured segments matching the stability at
    // each endpoint, so sign changes of Re λ are visible in location and
    // never from an arbitrary colour animation.
    for (let i = 1; i < entries.length; i += 1) {
      const a = entries[i - 1].point;
      const b = entries[i].point;
      const color = stabilityColor(b.stability);
      const sa = this.muToScreen(a.mu, a.x);
      const sb = this.muToScreen(b.mu, b.x);
      ctx.strokeStyle = color;
      ctx.lineWidth = 2.5;
      ctx.beginPath();
      ctx.moveTo(sa.x, sa.y);
      ctx.lineTo(sb.x, sb.y);
      ctx.stroke();
    }

    for (const fold of branch.folds) {
      const screen = this.muToScreen(fold.mu, fold.x);
      drawMarker(ctx, screen, COLORS.fold, 'fold');
    }
    for (const hopf of branch.hopfPoints) {
      const screen = this.muToScreen(hopf.mu, hopf.x);
      drawMarker(ctx, screen, COLORS.hopf, 'hopf');
    }

    const current = branch.current.point;
    const screen = this.muToScreen(current.mu, current.x);
    ctx.beginPath();
    ctx.strokeStyle = COLORS.branch;
    ctx.lineWidth = 2;
    ctx.arc(screen.x, screen.y, 10, 0, Math.PI * 2);
    ctx.stroke();

    ctx.fillStyle = COLORS.text;
    ctx.font = '12px ui-monospace, Menlo, monospace';
    ctx.fillText(
      `(${current.mu.toFixed(4)}, ${current.x.toFixed(4)})`,
      screen.x + 13,
      screen.y - 12,
    );
    ctx.restore();
  }

  drawEmptyHint(text) {
    const ctx = this.ctx;
    const area = this.plotArea();
    ctx.save();
    ctx.fillStyle = COLORS.muted;
    ctx.font = '13px ui-sans-serif, system-ui';
    ctx.textAlign = 'center';
    ctx.fillText(text, area.x + area.width / 2, area.y + area.height / 2);
    ctx.restore();
  }
}

function stabilityColor(stability) {
  if (!stability) return STABILITY_COLORS.undetermined;
  return STABILITY_COLORS[stability.kind] ?? STABILITY_COLORS.undetermined;
}

function drawMarker(ctx, screen, color, kind) {
  ctx.save();
  ctx.beginPath();
  ctx.fillStyle = color;
  if (kind === 'fold') {
    ctx.moveTo(screen.x, screen.y - 7);
    ctx.lineTo(screen.x + 7, screen.y + 5);
    ctx.lineTo(screen.x - 7, screen.y + 5);
    ctx.closePath();
  } else {
    ctx.arc(screen.x, screen.y, 6, 0, Math.PI * 2);
  }
  ctx.fill();
  ctx.strokeStyle = '#ffffff';
  ctx.lineWidth = 1;
  ctx.stroke();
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
