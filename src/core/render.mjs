// Canvas 渲染器：所有笔画几何都在纸面坐标系中绘制，
// 由 applyPaperTransform 统一施加 适配缩放 × 用户 zoom × 旋转 × 平移，
// 所以旋转视图后已保存笔迹与倾角朝向都随纸面正确变换，数据本身不变。

import { viewTransform, tiltVectorPaper } from './transform.mjs';
import { smoothStroke, brushWidth, boundsOf } from './smooth.mjs';

function applyPaperTransform(ctx, view) {
  const t = viewTransform(view);
  ctx.translate(t.cx, t.cy);
  ctx.rotate((t.rotation * Math.PI) / 180);
  ctx.scale(t.scale, t.scale);
  ctx.translate(-view.paperW / 2, -view.paperH / 2);
  return t;
}

/** 纸面底色 + 书法练习格（米字格 / 方格 / 无）。 */
function drawPaper(ctx, W, H, grid) {
  ctx.fillStyle = '#fbf6e9';
  ctx.fillRect(0, 0, W, H);

  // 浅色等距网格（任何模式都保留淡参考线）。
  ctx.save();
  ctx.strokeStyle = 'rgba(120, 96, 56, 0.14)';
  ctx.lineWidth = 1;
  ctx.beginPath();
  const step = 100;
  for (let x = step; x < W; x += step) {
    ctx.moveTo(x, 0);
    ctx.lineTo(x, H);
  }
  for (let y = step; y < H; y += step) {
    ctx.moveTo(0, y);
    ctx.lineTo(W, y);
  }
  ctx.stroke();
  ctx.restore();

  const margin = 28;
  const x0 = margin;
  const y0 = margin;
  const x1 = W - margin;
  const y1 = H - margin;

  ctx.save();
  ctx.strokeStyle = 'rgba(168, 116, 52, 0.55)';
  ctx.lineWidth = 2.5;
  ctx.strokeRect(x0, y0, x1 - x0, y1 - y0);

  if (grid === 'mi') {
    // 米字格：中线十字 + 两条对角虚线。
    ctx.strokeStyle = 'rgba(180, 120, 60, 0.4)';
    ctx.lineWidth = 1.6;
    ctx.setLineDash([10, 8]);
    ctx.beginPath();
    ctx.moveTo((x0 + x1) / 2, y0);
    ctx.lineTo((x0 + x1) / 2, y1);
    ctx.moveTo(x0, (y0 + y1) / 2);
    ctx.lineTo(x1, (y0 + y1) / 2);
    ctx.moveTo(x0, y0);
    ctx.lineTo(x1, y1);
    ctx.moveTo(x1, y0);
    ctx.lineTo(x0, y1);
    ctx.stroke();
    ctx.setLineDash([]);
  } else if (grid === 'grid') {
    ctx.strokeStyle = 'rgba(180, 120, 60, 0.32)';
    ctx.lineWidth = 1.4;
    ctx.setLineDash([6, 6]);
    ctx.beginPath();
    const cols = 10;
    const rows = 7;
    for (let i = 1; i < cols; i += 1) {
      const x = x0 + ((x1 - x0) * i) / cols;
      ctx.moveTo(x, y0);
      ctx.lineTo(x, y1);
    }
    for (let j = 1; j < rows; j += 1) {
      const y = y0 + ((y1 - y0) * j) / rows;
      ctx.moveTo(x0, y);
      ctx.lineTo(x1, y);
    }
    ctx.stroke();
    ctx.setLineDash([]);
  }
  ctx.restore();
}

/**
 * 构造变宽笔带的左右边界多边形（单条 fill 路径，避免逐段半透明重叠）。
 * widthAt(i) 返回该样本处的纸面笔宽。
 */
function ribbonPath(ctx, pts, widthAt) {
  const n = pts.length;
  const left = new Array(n);
  const right = new Array(n);
  for (let i = 0; i < n; i += 1) {
    const p = pts[i];
    const prev = pts[i - 1] ?? p;
    const next = pts[i + 1] ?? p;
    let tx = next.x - prev.x;
    let ty = next.y - prev.y;
    const len = Math.hypot(tx, ty);
    if (len < 1e-6) {
      // 重复时间戳/重合点：沿用上一有效方向，否则退化为竖直法线。
      const fallback = left[i - 1] ? { x: left[i - 1].nx, y: left[i - 1].ny } : { x: 0, y: 1 };
      tx = fallback.x;
      ty = fallback.y;
    } else {
      tx /= len;
      ty /= len;
    }
    // 法线（y 向下坐标系中 (-ty, tx)）
    const nx = -ty;
    const ny = tx;
    const hw = Math.max(0.4, widthAt(i) / 2);
    left[i] = { x: p.x + nx * hw, y: p.y + ny * hw, nx, ny };
    right[i] = { x: p.x - nx * hw, y: p.y - ny * hw };
  }
  ctx.beginPath();
  ctx.moveTo(left[0].x, left[0].y);
  for (let i = 1; i < n; i += 1) ctx.lineTo(left[i].x, left[i].y);
  for (let i = n - 1; i >= 0; i -= 1) ctx.lineTo(right[i].x, right[i].y);
  ctx.closePath();
  return { left, right };
}

function fillRibbon(ctx, pts, widthAt, fillStyle) {
  if (pts.length === 0) return;
  ctx.fillStyle = fillStyle;
  if (pts.length === 1) {
    ctx.beginPath();
    ctx.arc(pts[0].x, pts[0].y, Math.max(0.6, widthAt(0) / 2), 0, Math.PI * 2);
    ctx.fill();
    return;
  }
  ribbonPath(ctx, pts, widthAt);
  ctx.fill();
  // 端点圆帽，保证起收笔圆润（笔锋由宽度变化本身表达）。
  for (const [idx, p] of [
    [0, pts[0]],
    [pts.length - 1, pts[pts.length - 1]],
  ]) {
    ctx.beginPath();
    ctx.arc(p.x, p.y, Math.max(0.6, widthAt(idx) / 2), 0, Math.PI * 2);
    ctx.fill();
  }
}

/** 倾角笔刷朝向标记：纸面帧椭圆 + 沿倾侧向量的方向线。 */
function drawTiltMarkers(ctx, stroke) {
  const samples = stroke.samples;
  if (!samples.length) return;
  const stride = Math.max(1, Math.ceil(samples.length / 48));
  ctx.save();
  for (let i = 0; i < samples.length; i += stride) {
    const s = samples[i];
    const v = tiltVectorPaper(s.tx ?? 0, s.ty ?? 0, stroke.rotation ?? 0);
    const mag = Math.min(1, Math.hypot(v.x, v.y) / Math.SQRT2);
    const angle = Math.atan2(v.y, v.x);
    const w = brushWidth(s, stroke.brushSize);
    const rx = w * 0.62 * (1 + 0.55 * mag);
    const ry = w * 0.62 * (1 - 0.22 * mag);
    ctx.beginPath();
    ctx.ellipse(s.x, s.y, rx, ry, angle, 0, Math.PI * 2);
    ctx.fillStyle = 'rgba(225, 29, 72, 0.16)';
    ctx.fill();
    ctx.strokeStyle = 'rgba(190, 18, 60, 0.85)';
    ctx.lineWidth = 1.4;
    ctx.stroke();
    const len = w * 0.9;
    ctx.beginPath();
    ctx.moveTo(s.x - Math.cos(angle) * len * 0.5, s.y - Math.sin(angle) * len * 0.5);
    ctx.lineTo(s.x + Math.cos(angle) * len * 0.5, s.y + Math.sin(angle) * len * 0.5);
    ctx.strokeStyle = 'rgba(190, 18, 60, 0.9)';
    ctx.lineWidth = 1.6;
    ctx.lineCap = 'round';
    ctx.stroke();
  }
  ctx.restore();
}

function drawSamplePoints(ctx, stroke, highlightIndex = -1) {
  const samples = stroke.samples;
  const stride = Math.max(1, Math.ceil(samples.length / 80));
  ctx.save();
  for (let i = 0; i < samples.length; i += stride) {
    const s = samples[i];
    ctx.beginPath();
    ctx.arc(s.x, s.y, 2.6, 0, Math.PI * 2);
    ctx.fillStyle = 'rgba(180, 83, 9, 0.92)';
    ctx.fill();
    ctx.lineWidth = 0.8;
    ctx.strokeStyle = 'rgba(255, 255, 255, 0.9)';
    ctx.stroke();
  }
  if (highlightIndex >= 0 && samples[highlightIndex]) {
    const s = samples[highlightIndex];
    ctx.beginPath();
    ctx.arc(s.x, s.y, 9, 0, Math.PI * 2);
    ctx.strokeStyle = '#dc2626';
    ctx.lineWidth = 2.6;
    ctx.stroke();
    ctx.beginPath();
    ctx.arc(s.x, s.y, 3.4, 0, Math.PI * 2);
    ctx.fillStyle = '#dc2626';
    ctx.fill();
  }
  ctx.restore();
}

function drawInterruptedMark(ctx, stroke) {
  const last = stroke.samples[stroke.samples.length - 1];
  if (!last) return;
  ctx.save();
  ctx.beginPath();
  ctx.arc(last.x, last.y, Math.max(10, stroke.brushSize * 0.75), 0, Math.PI * 2);
  ctx.strokeStyle = '#dc2626';
  ctx.lineWidth = 3;
  ctx.setLineDash([7, 6]);
  ctx.stroke();
  ctx.setLineDash([]);
  // 中断叉号
  const r = Math.max(7, stroke.brushSize * 0.42);
  ctx.beginPath();
  ctx.moveTo(last.x - r, last.y - r);
  ctx.lineTo(last.x + r, last.y + r);
  ctx.moveTo(last.x + r, last.y - r);
  ctx.lineTo(last.x - r, last.y + r);
  ctx.strokeStyle = '#dc2626';
  ctx.lineWidth = 3.2;
  ctx.lineCap = 'round';
  ctx.stroke();
  ctx.restore();
}

function drawSelectionBox(ctx, stroke) {
  const b = boundsOf(stroke.samples);
  if (!b) return;
  const pad = Math.max(14, stroke.brushSize);
  ctx.save();
  ctx.strokeStyle = 'rgba(37, 99, 235, 0.8)';
  ctx.lineWidth = 2;
  ctx.setLineDash([12, 8]);
  ctx.strokeRect(b.minX - pad, b.minY - pad, b.w + pad * 2, b.h + pad * 2);
  ctx.restore();
}

/**
 * 渲染一帧场景。
 * @param {CanvasRenderingContext2D} ctx（调用方已设置 dpr 变换，坐标用 CSS 像素）
 * @param {object} args
 */
export function renderScene(ctx, args) {
  const {
    vw,
    vh,
    paperW = 1000,
    paperH = 720,
    rotation = 0,
    zoom = 1,
    panX = 0,
    panY = 0,
    strokes = [],
    options = {},
    selectedStrokeId = null,
    highlight = null, // { strokeIndex, sampleIndex } 回放逐样本高亮
  } = args;

  // 桌面底色（CSS 像素空间）。
  ctx.save();
  ctx.fillStyle = '#e7dfca';
  ctx.fillRect(0, 0, vw, vh);
  ctx.restore();

  const view = { paperW, paperH, vw, vh, rotation, zoom, panX, panY };
  ctx.save();
  applyPaperTransform(ctx, view);

  drawPaper(ctx, paperW, paperH, options.grid === 'none' ? 'none' : options.grid || 'mi');

  strokes.forEach((stroke, si) => {
    if (!stroke || !Array.isArray(stroke.samples) || stroke.samples.length === 0) return;
    const base = stroke.brushSize ?? options.brushSize ?? 18;

    if (selectedStrokeId && stroke.id === selectedStrokeId) drawSelectionBox(ctx, stroke);

    // 1) 原始轨迹：压力/倾角驱动的墨色笔带（保留原始样本形态）。
    const ink = stroke.status === 'interrupted' ? 'rgba(28, 25, 23, 0.72)' : stroke.color || '#1c1917';
    fillRibbon(ctx, stroke.samples, (i) => brushWidth(stroke.samples[i], base, options), ink);

    // 单点笔画（点画）已由 ribbon 的圆点覆盖。

    // 2) 可开关的平滑叠加笔迹（独立于原始数据，逐笔计算，绝不跨段）。
    if (options.showSmooth && stroke.samples.length >= 2) {
      const smoothed = smoothStroke(stroke, { steps: 8 });
      fillRibbon(
        ctx,
        smoothed,
        (i) => brushWidth(smoothed[i], base * 0.92, options),
        'rgba(37, 99, 235, 0.42)',
      );
      // 平滑中心线，让“平滑轨迹”一眼可辨。
      ctx.save();
      ctx.beginPath();
      ctx.moveTo(smoothed[0].x, smoothed[0].y);
      for (let i = 1; i < smoothed.length; i += 1) ctx.lineTo(smoothed[i].x, smoothed[i].y);
      ctx.strokeStyle = 'rgba(30, 64, 175, 0.85)';
      ctx.lineWidth = 1.6;
      ctx.lineJoin = 'round';
      ctx.lineCap = 'round';
      ctx.stroke();
      ctx.restore();
    }

    // 3) 倾角笔刷朝向标记。
    if (options.showTilt) drawTiltMarkers(ctx, stroke);

    // 4) 原始采样点。
    let hi = -1;
    if (highlight && highlight.strokeIndex === si) hi = highlight.sampleIndex;
    if (options.showPoints || hi >= 0) drawSamplePoints(ctx, stroke, hi);

    // 5) 中断标记。
    if (stroke.status === 'interrupted') drawInterruptedMark(ctx, stroke);
  });

  ctx.restore();
}
