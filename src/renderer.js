/**
 * Canvas 绘制层：只负责把计算好的方案画出来，不做任何精馏计算。
 */

import { equilibriumY, visibleSegments } from './core.js';
import { dataToScreen, visibleRange } from './view.js';

const COLORS = {
  ink: '#16202b',
  muted: '#65758b',
  grid: '#dfe6ee',
  gridStrong: '#c3cedb',
  axis: '#334155',
  equilibrium: '#0f766e',
  equilibriumGlow: 'rgba(15,118,110,0.10)',
  diagonal: '#aebccd',
  feed: '#8b5cf6',
  rectifying: '#d97706',
  stripping: '#e11d48',
  steps: '#1d4ed8',
  target: '#059669',
  pinch: '#b91c1c',
  preview: '#0891b2',
  ghost: 'rgba(100,116,139,0.46)',
  hover: 'rgba(22,32,43,0.42)',
  active: '#f97316',
  white: '#ffffff',
};

const MARGIN = { left: 64, right: 20, top: 20, bottom: 54 };

export function createRenderer(canvas) {
  const ctx = canvas.getContext('2d');
  let cssWidth = 0;
  let cssHeight = 0;
  let plot = { left: MARGIN.left, top: MARGIN.top, width: 1, height: 1 };

  function resize() {
    const rect = canvas.parentElement.getBoundingClientRect();
    cssWidth = Math.max(320, Math.floor(rect.width));
    cssHeight = Math.max(320, Math.floor(rect.height));
    const dpr = Math.min(3, Math.max(1, window.devicePixelRatio || 1));
    canvas.width = Math.round(cssWidth * dpr);
    canvas.height = Math.round(cssHeight * dpr);
    canvas.style.width = `${cssWidth}px`;
    canvas.style.height = `${cssHeight}px`;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    const side = Math.max(
      120,
      Math.min(cssWidth - MARGIN.left - MARGIN.right, cssHeight - MARGIN.top - MARGIN.bottom),
    );
    plot = {
      left: Math.max(MARGIN.left, (cssWidth - side) / 2 + 10),
      top: MARGIN.top,
      width: side,
      height: side,
    };
    return { cssWidth, cssHeight, plot };
  }

  function render(state) {
    if (cssWidth === 0) resize();
    const { view, plan, previous, preview, stage, hover } = state;
    ctx.clearRect(0, 0, cssWidth, cssHeight);
    ctx.fillStyle = '#fbfcfe';
    ctx.fillRect(0, 0, cssWidth, cssHeight);

    drawGridAndAxes(ctx, plot, view);
    ctx.save();
    ctx.beginPath();
    ctx.rect(plot.left, plot.top, plot.width, plot.height);
    ctx.clip();

    if (preview) drawPreview(ctx, plot, view, preview, plan);
    if (previous) drawGhost(ctx, plot, view, previous);
    if (plan) {
      drawTargets(ctx, plot, view, plan);
      drawEquilibrium(ctx, plot, view, plan.alpha, COLORS.equilibrium, 2.6);
      drawDiagonal(ctx, plot, view);
      drawFeedLine(ctx, plot, view, plan.xF);
      drawOperatingLines(ctx, plot, view, plan, false);
      drawStaircase(ctx, plot, view, plan, stage);
      drawMarkers(ctx, plot, view, plan, stage);
    } else {
      // 尚无可行方案时，仍画出候选 α 下的平衡线，保持页面可读。
      drawEquilibrium(ctx, plot, view, state.draftAlpha ?? 2, COLORS.equilibrium, 2.6);
      drawDiagonal(ctx, plot, view);
      if (state.draftXF) drawFeedLine(ctx, plot, view, state.draftXF);
    }
    drawHover(ctx, plot, view, hover);
    ctx.restore();

    drawFrame(ctx, plot);
    drawAxisTitles(ctx, plot);
    drawZoomBadge(ctx, plot, view);
  }

  return {
    render,
    resize,
    getPlot: () => plot,
  };
}

function tickStep(range) {
  const raw = range / 6;
  const magnitude = 10 ** Math.floor(Math.log10(raw));
  const normalized = raw / magnitude;
  let factor;
  if (normalized <= 1) factor = 1;
  else if (normalized <= 2) factor = 2;
  else if (normalized <= 2.5) factor = 2.5;
  else if (normalized <= 5) factor = 5;
  else factor = 10;
  return factor * magnitude;
}

function tickDecimals(step) {
  if (step >= 1) return 0;
  return Math.min(6, Math.max(0, Math.ceil(-Math.log10(step))));
}

function drawGridAndAxes(ctx, plot, view) {
  const range = visibleRange(view);
  ctx.save();
  ctx.lineWidth = 1;
  const step = tickStep(view.width);
  const decimals = tickDecimals(step);
  const startX = Math.ceil(range.x0 / step) * step;
  const startY = Math.ceil(range.y0 / step) * step;

  ctx.font = '11.5px ui-monospace, SFMono-Regular, Menlo, monospace';
  ctx.fillStyle = COLORS.muted;

  for (let v = startX; v <= range.x1 + step * 1e-9; v += step) {
    const p = dataToScreen(view, plot, v, 0);
    ctx.strokeStyle = COLORS.grid;
    ctx.beginPath();
    ctx.moveTo(p.x, plot.top);
    ctx.lineTo(p.x, plot.top + plot.height);
    ctx.stroke();
    ctx.textAlign = 'center';
    ctx.textBaseline = 'top';
    ctx.fillText(formatTick(v, decimals), p.x, plot.top + plot.height + 7);
  }
  for (let v = startY; v <= range.y1 + step * 1e-9; v += step) {
    const p = dataToScreen(view, plot, 0, v);
    ctx.strokeStyle = COLORS.grid;
    ctx.beginPath();
    ctx.moveTo(plot.left, p.y);
    ctx.lineTo(plot.left + plot.width, p.y);
    ctx.stroke();
    ctx.textAlign = 'right';
    ctx.textBaseline = 'middle';
    ctx.fillText(formatTick(v, decimals), plot.left - 8, p.y);
  }

  // 强调 0 和 1 的边界轴线，即使在放大视图中也标出。
  ctx.strokeStyle = COLORS.gridStrong;
  for (const edge of [0, 1]) {
    if (edge >= range.x0 && edge <= range.x1) {
      const p = dataToScreen(view, plot, edge, 0);
      ctx.beginPath();
      ctx.moveTo(p.x, plot.top);
      ctx.lineTo(p.x, plot.top + plot.height);
      ctx.stroke();
    }
    if (edge >= range.y0 && edge <= range.y1) {
      const p = dataToScreen(view, plot, 0, edge);
      ctx.beginPath();
      ctx.moveTo(plot.left, p.y);
      ctx.lineTo(plot.left + plot.width, p.y);
      ctx.stroke();
    }
  }
  ctx.restore();
}

function formatTick(value, decimals) {
  const text = value.toFixed(decimals);
  if (text === '-0.00' || text === '-0.0' || text === '-0') return '0';
  return text;
}

function drawEquilibrium(ctx, plot, view, alpha, color, width, dashed = false) {
  if (!Number.isFinite(alpha) || alpha <= 1) return;
  const range = visibleRange(view);
  const x0 = Math.max(-0.2, range.x0 - 0.05);
  const x1 = Math.min(1.2, range.x1 + 0.05);
  const samples = 260;
  ctx.save();
  ctx.strokeStyle = color;
  ctx.lineWidth = width;
  if (dashed) ctx.setLineDash([6, 4]);
  ctx.beginPath();
  for (let i = 0; i <= samples; i += 1) {
    const x = x0 + ((x1 - x0) * i) / samples;
    const y = equilibriumY(alpha, x);
    const p = dataToScreen(view, plot, x, y);
    if (i === 0) ctx.moveTo(p.x, p.y);
    else ctx.lineTo(p.x, p.y);
  }
  ctx.stroke();
  ctx.restore();
}

function drawDiagonal(ctx, plot, view) {
  const range = visibleRange(view);
  ctx.save();
  ctx.strokeStyle = COLORS.diagonal;
  ctx.lineWidth = 1.3;
  ctx.setLineDash([7, 5]);
  ctx.beginPath();
  const p0 = dataToScreen(view, plot, Math.max(0, range.x0), Math.max(0, range.y0));
  const p1 = dataToScreen(view, plot, Math.min(1, range.x1), Math.min(1, range.y1));
  ctx.moveTo(p0.x, p0.y);
  ctx.lineTo(p1.x, p1.y);
  ctx.stroke();
  ctx.restore();
}

function drawFeedLine(ctx, plot, view, xF, color = COLORS.feed) {
  if (!Number.isFinite(xF)) return;
  const range = visibleRange(view);
  if (xF < range.x0 - 0.02 || xF > range.x1 + 0.02) return;
  const top = dataToScreen(view, plot, xF, 1);
  const bottom = dataToScreen(view, plot, xF, 0);
  ctx.save();
  ctx.strokeStyle = color;
  ctx.lineWidth = 1.6;
  ctx.setLineDash([4, 4]);
  ctx.beginPath();
  ctx.moveTo(top.x, Math.max(plot.top, top.y));
  ctx.lineTo(bottom.x, Math.min(plot.top + plot.height, bottom.y));
  ctx.stroke();
  ctx.setLineDash([]);
  ctx.fillStyle = color;
  ctx.font = '600 11px system-ui, -apple-system, sans-serif';
  ctx.textAlign = 'left';
  ctx.textBaseline = 'top';
  ctx.fillText('进料线 x=xF', top.x + 5, plot.top + 7);
  ctx.restore();
}

function lineBetween(ctx, view, plot, from, to, color, width, dash = []) {
  const a = dataToScreen(view, plot, from[0], from[1]);
  const b = dataToScreen(view, plot, to[0], to[1]);
  ctx.save();
  ctx.strokeStyle = color;
  ctx.lineWidth = width;
  ctx.setLineDash(dash);
  ctx.beginPath();
  ctx.moveTo(a.x, a.y);
  ctx.lineTo(b.x, b.y);
  ctx.stroke();
  ctx.restore();
}

function drawOperatingLines(ctx, plot, view, plan, faint, dashed = false) {
  const alphaScale = faint ? 0.42 : 1;
  ctx.save();
  ctx.globalAlpha = alphaScale;
  if (dashed) {
    lineBetween(ctx, view, plot, [plan.xF, plan.feedPoint.y], [plan.xD, plan.xD], COLORS.rectifying, faint ? 1.4 : 2.4, [7, 5]);
    lineBetween(ctx, view, plot, [plan.xB, plan.xB], [plan.xF, plan.feedPoint.y], COLORS.stripping, faint ? 1.4 : 2.4, [7, 5]);
  } else {
    lineBetween(ctx, view, plot, [plan.xF, plan.feedPoint.y], [plan.xD, plan.xD], COLORS.rectifying, faint ? 1.4 : 2.4);
    lineBetween(ctx, view, plot, [plan.xB, plan.xB], [plan.xF, plan.feedPoint.y], COLORS.stripping, faint ? 1.4 : 2.4);
  }
  if (!faint) {
    const fp = dataToScreen(view, plot, plan.xF, plan.feedPoint.y);
    ctx.globalAlpha = 1;
    ctx.fillStyle = COLORS.rectifying;
    ctx.beginPath();
    ctx.arc(fp.x, fp.y, 4, 0, Math.PI * 2);
    ctx.fill();
  }
  ctx.restore();
}

function drawPreview(ctx, plot, view, preview, plan) {
  const alphaChanged =
    !plan || Math.abs(preview.alpha - plan.alpha) > 1e-9;
  if (alphaChanged) {
    drawEquilibrium(ctx, plot, view, preview.alpha, 'rgba(8,145,178,0.55)', 1.8, true);
  }
  if (!plan || Math.abs(preview.xF - plan.xF) > 1e-9) {
    drawFeedLine(ctx, plot, view, preview.xF, COLORS.preview);
  }
  ctx.save();
  ctx.globalAlpha = 0.9;
  lineBetween(
    ctx, view, plot, [preview.xF, preview.feedPoint.y], [preview.xD, preview.xD],
    COLORS.preview, 1.8, [5, 4],
  );
  lineBetween(
    ctx, view, plot, [preview.xB, preview.xB], [preview.xF, preview.feedPoint.y],
    COLORS.preview, 1.8, [5, 4],
  );
  ctx.restore();
}

function drawGhost(ctx, plot, view, previous) {
  const visible = visibleSegments(previous, previous.points.length);
  ctx.save();
  ctx.globalAlpha = 0.9;
  lineBetween(
    ctx, view, plot, [previous.xF, previous.feedPoint.y], [previous.xD, previous.xD],
    COLORS.ghost, 1.3, [5, 5],
  );
  lineBetween(
    ctx, view, plot, [previous.xB, previous.xB], [previous.xF, previous.feedPoint.y],
    COLORS.ghost, 1.3, [5, 5],
  );
  for (const segment of visible) {
    const a = dataToScreen(view, plot, segment.from[0], segment.from[1]);
    const b = dataToScreen(view, plot, segment.to[0], segment.to[1]);
    ctx.strokeStyle = COLORS.ghost;
    ctx.lineWidth = 1.1;
    ctx.setLineDash([]);
    ctx.beginPath();
    ctx.moveTo(a.x, a.y);
    ctx.lineTo(b.x, b.y);
    ctx.stroke();
  }
  ctx.restore();
}

function drawTargets(ctx, plot, view, plan) {
  const range = visibleRange(view);
  if (plan.xB >= range.x0 && plan.xB <= range.x1) {
    const bottom = dataToScreen(view, plot, plan.xB, 0);
    const top = dataToScreen(view, plot, plan.xB, 1);
    ctx.save();
    ctx.strokeStyle = 'rgba(5,150,105,0.5)';
    ctx.lineWidth = 1.2;
    ctx.setLineDash([2, 5]);
    ctx.beginPath();
    ctx.moveTo(bottom.x, top.y);
    ctx.lineTo(bottom.x, bottom.y);
    ctx.stroke();
    ctx.restore();
  }
}

function drawStaircase(ctx, plot, view, plan, stage) {
  const segments = visibleSegments(plan, stage);
  const currentStage = stage;
  ctx.save();
  for (const segment of segments) {
    const a = dataToScreen(view, plot, segment.from[0], segment.from[1]);
    const b = dataToScreen(view, plot, segment.to[0], segment.to[1]);
    const active = segment.stage === currentStage && segment.kind !== 'finish';
    ctx.strokeStyle = segment.kind === 'finish' ? COLORS.target : active ? COLORS.active : COLORS.steps;
    ctx.lineWidth = segment.kind === 'finish' ? 1.6 : active ? 3.4 : 2;
    ctx.setLineDash(segment.kind === 'finish' ? [4, 4] : []);
    ctx.beginPath();
    ctx.moveTo(a.x, a.y);
    ctx.lineTo(b.x, b.y);
    ctx.stroke();
    if (active) {
      ctx.fillStyle = COLORS.active;
      ctx.beginPath();
      ctx.arc(b.x, b.y, 3.6, 0, Math.PI * 2);
      ctx.fill();
    }
    if (segment.kind === 'horizontal' && segment.stage <= currentStage) {
      maybeStageLabel(ctx, view, plot, segment, a, b, active);
    }
  }
  ctx.restore();
}

function maybeStageLabel(ctx, view, plot, segment, a, b, active) {
  const pixelsPerUnit = plot.width / view.width;
  if (pixelsPerUnit < 240 && !active) return;
  const mx = (a.x + b.x) / 2;
  const my = (a.y + b.y) / 2;
  ctx.save();
  ctx.font = `${active ? '700' : '500'} 10.5px ui-monospace, Menlo, monospace`;
  ctx.textAlign = 'center';
  ctx.textBaseline = 'bottom';
  ctx.fillStyle = active ? COLORS.active : COLORS.muted;
  ctx.fillText(`${segment.stage}`, mx, my - 3);
  ctx.restore();
}

function drawMarkers(ctx, plot, view, plan, stage = plan.points.length) {
  const range = visibleRange(view);
  const inView = (x, y) => x >= range.x0 - 0.02 && x <= range.x1 + 0.02 && y >= range.y0 - 0.02 && y <= range.y1 + 0.02;

  marker(ctx, plot, view, plan.xD, plan.xD, COLORS.ink, `xD ${fmt(plan.xD, 3)}`, 'bottom');
  marker(ctx, plot, view, plan.xB, plan.xB, COLORS.ink, `xB ${fmt(plan.xB, 3)}`, 'top');
  marker(ctx, plot, view, plan.xF, plan.xF, COLORS.feed, `xF ${fmt(plan.xF, 3)}`, 'bottom');

  const fp = dataToScreen(view, plot, plan.xF, plan.feedPoint.y);
  if (inView(plan.xF, plan.feedPoint.y)) {
    ctx.save();
    ctx.fillStyle = COLORS.feed;
    ctx.beginPath();
    ctx.arc(fp.x, fp.y, 3.2, 0, Math.PI * 2);
    ctx.fill();
    ctx.font = '10.5px system-ui, sans-serif';
    ctx.fillStyle = COLORS.feed;
    ctx.textAlign = 'right';
    ctx.textBaseline = 'bottom';
    ctx.fillText('进料交点', fp.x - 6, fp.y - 4);
    ctx.restore();
  }

  if (plan.pinchPoint && stage >= plan.points.length && inView(plan.pinchPoint.x, plan.pinchPoint.y)) {
    const p = dataToScreen(view, plot, plan.pinchPoint.x, plan.pinchPoint.y);
    ctx.save();
    ctx.strokeStyle = COLORS.pinch;
    ctx.fillStyle = 'rgba(185,28,28,0.10)';
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.arc(p.x, p.y, 11, 0, Math.PI * 2);
    ctx.fill();
    ctx.stroke();
    ctx.setLineDash([2, 3]);
    ctx.beginPath();
    ctx.arc(p.x, p.y, 4, 0, Math.PI * 2);
    ctx.stroke();
    ctx.setLineDash([]);
    ctx.font = '700 11px system-ui, sans-serif';
    ctx.fillStyle = COLORS.pinch;
    ctx.textAlign = 'left';
    ctx.textBaseline = 'bottom';
    ctx.fillText('夹点', p.x + 14, p.y - 6);
    ctx.restore();
  }
}

function marker(ctx, plot, view, x, y, color, label, align) {
  const range = visibleRange(view);
  if (x < range.x0 - 0.02 || x > range.x1 + 0.02 || y < range.y0 - 0.02 || y > range.y1 + 0.02) return;
  const p = dataToScreen(view, plot, x, y);
  ctx.save();
  ctx.fillStyle = color;
  ctx.beginPath();
  ctx.arc(p.x, p.y, 3.4, 0, Math.PI * 2);
  ctx.fill();
  ctx.font = '600 10.5px ui-monospace, Menlo, monospace';
  ctx.textAlign = 'right';
  ctx.textBaseline = align === 'bottom' ? 'bottom' : 'top';
  ctx.fillText(label, p.x - 6, align === 'bottom' ? p.y - 5 : p.y + 6);
  ctx.restore();
}

function drawHover(ctx, plot, view, hover) {
  if (!hover || !Number.isFinite(hover.x) || !Number.isFinite(hover.y)) return;
  const range = visibleRange(view);
  if (hover.x < range.x0 || hover.x > range.x1 || hover.y < range.y0 || hover.y > range.y1) return;
  const p = dataToScreen(view, plot, hover.x, hover.y);
  ctx.save();
  ctx.strokeStyle = COLORS.hover;
  ctx.lineWidth = 1;
  ctx.setLineDash([3, 3]);
  ctx.beginPath();
  ctx.moveTo(plot.left, p.y);
  ctx.lineTo(p.x, p.y);
  ctx.lineTo(p.x, plot.top + plot.height);
  ctx.stroke();
  ctx.setLineDash([]);
  ctx.fillStyle = COLORS.ink;
  ctx.beginPath();
  ctx.arc(p.x, p.y, 2.6, 0, Math.PI * 2);
  ctx.fill();
  ctx.restore();
}

function drawFrame(ctx, plot) {
  ctx.save();
  ctx.strokeStyle = COLORS.axis;
  ctx.lineWidth = 1.4;
  ctx.strokeRect(plot.left, plot.top, plot.width, plot.height);
  ctx.restore();
}

function drawAxisTitles(ctx, plot) {
  ctx.save();
  ctx.fillStyle = COLORS.ink;
  ctx.font = '12px system-ui, -apple-system, sans-serif';
  ctx.textAlign = 'center';
  ctx.textBaseline = 'top';
  ctx.fillText('液相组成 x（轻组分摩尔分数）', plot.left + plot.width / 2, plot.top + plot.height + 32);
  ctx.translate(plot.left - 44, plot.top + plot.height / 2);
  ctx.rotate(-Math.PI / 2);
  ctx.textBaseline = 'middle';
  ctx.fillText('气相组成 y', 0, 0);
  ctx.restore();
}

function drawZoomBadge(ctx, plot, view) {
  const scale = 1 / view.width;
  const text = scale <= 1.01 ? '全图' : `放大 ${scale.toFixed(scale < 10 ? 1 : 0)}×`;
  ctx.save();
  ctx.font = '600 10.5px ui-monospace, Menlo, monospace';
  const width = ctx.measureText(text).width + 14;
  ctx.fillStyle = 'rgba(22,32,43,0.75)';
  roundRect(ctx, plot.left + plot.width - width - 8, plot.top + 8, width, 20, 6);
  ctx.fill();
  ctx.fillStyle = '#fff';
  ctx.textAlign = 'center';
  ctx.textBaseline = 'middle';
  ctx.fillText(text, plot.left + plot.width - width / 2 - 8, plot.top + 18);
  ctx.restore();
}

function roundRect(ctx, x, y, w, h, r) {
  ctx.beginPath();
  ctx.moveTo(x + r, y);
  ctx.arcTo(x + w, y, x + w, y + h, r);
  ctx.arcTo(x + w, y + h, x, y + h, r);
  ctx.arcTo(x, y + h, x, y, r);
  ctx.arcTo(x, y, x + w, y, r);
  ctx.closePath();
}

function fmt(value, digits = 3) {
  return Number(value).toFixed(digits).replace(/0+$/, '').replace(/\.$/, '');
}
