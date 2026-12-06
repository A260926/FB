// Canvas 2D 渲染：把 LIC 浮点灰度写入 ImageData，叠加退化区、
// 流线、终止标记与可拖动的格点张量手柄。不依赖任何可视化库。

import { eigSym2x2 } from './tensor.js';

/** 平台中立的 ImageData 构造：浏览器用全局 ImageData，Node 下退化为同构对象。 */
function createImageData(width, height) {
  if (typeof ImageData !== 'undefined') return new ImageData(width, height);
  return { width, height, data: new Uint8ClampedArray(width * height * 4) };
}

/** 场坐标 ↔ 像素坐标的比例（场域横跨 nx-1 / ny-1 个单位）。 */
export function makeTransform(width, height, field) {
  return {
    scaleX: (width - 1) / (field.nx - 1),
    scaleY: (height - 1) / (field.ny - 1),
    toPixel(x, y) {
      return { x: x * this.scaleX, y: y * this.scaleY };
    },
    toField(px, py) {
      return { x: px / this.scaleX, y: py / this.scaleY };
    },
  };
}

/** 灰度（0..1）写入 RGBA ImageData；退化像素用警示色覆盖。 */
export function licToImageData(lic, contrast = 1.0) {
  const { width, height, gray, degenerate } = lic;
  const image = createImageData(width, height);
  const data = image.data;
  for (let i = 0; i < gray.length; i++) {
    let g = gray[i];
    // 以 0.5 为中心做对比增强，保持边缘归一后的整体亮度不漂移。
    g = 0.5 + (g - 0.5) * contrast;
    g = Math.max(0, Math.min(1, g));
    const v = Math.round(g * 255);
    const k = i * 4;
    if (degenerate[i]) {
      // 退化区：暗灰底 + 琥珀色调，明确表示“此处没有可信主轴”。
      data[k] = Math.round(v * 0.55 + 176 * 0.45);
      data[k + 1] = Math.round(v * 0.55 + 96 * 0.45);
      data[k + 2] = Math.round(v * 0.55 + 16 * 0.45);
      data[k + 3] = 255;
    } else {
      data[k] = v;
      data[k + 1] = v;
      data[k + 2] = v;
      data[k + 3] = 255;
    }
  }
  return image;
}

/** 绘制全部流线；被选中的一条高亮，退化终止端画方块、边界终止端画菱形。 */
export function drawStreamlines(ctx, traces, transform, selectedIndex) {
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';
  traces.forEach((trace, i) => {
    if (trace.startOutOfBounds || trace.startDegenerate || trace.points.length < 2) return;
    const selected = i === selectedIndex;
    ctx.beginPath();
    trace.points.forEach((p, j) => {
      const q = transform.toPixel(p.x, p.y);
      if (j === 0) ctx.moveTo(q.x, q.y);
      else ctx.lineTo(q.x, q.y);
    });
    if (selected) {
      ctx.strokeStyle = 'rgba(22, 93, 255, 0.95)';
      ctx.lineWidth = 2.4;
    } else {
      ctx.strokeStyle = 'rgba(214, 40, 40, 0.6)';
      ctx.lineWidth = 1.3;
    }
    ctx.stroke();

    if (selected) {
      drawEndMarker(ctx, trace.forward, transform, '#0e42d2');
      drawEndMarker(ctx, trace.backward, transform, '#0e42d2');
      const s = transform.toPixel(trace.start.x, trace.start.y);
      ctx.fillStyle = '#ffd400';
      ctx.beginPath();
      ctx.arc(s.x, s.y, 4, 0, Math.PI * 2);
      ctx.fill();
    }
  });

  // 退化起点单独标记：说明该布种落在各向同性核心内。
  traces.forEach((trace) => {
    if (!trace.startDegenerate) return;
    const s = transform.toPixel(trace.start.x, trace.start.y);
    ctx.fillStyle = 'rgba(176, 96, 16, 0.95)';
    ctx.fillRect(s.x - 4, s.y - 4, 8, 8);
  });
}

function drawEndMarker(ctx, side, transform, color) {
  if (!side || side.points.length === 0) return;
  const end = side.points[side.points.length - 1];
  const q = transform.toPixel(end.x, end.y);
  ctx.fillStyle = color;
  ctx.beginPath();
  if (side.stop === 'degenerate') {
    // 退化终止：方块。
    ctx.rect(q.x - 3.5, q.y - 3.5, 7, 7);
  } else if (side.stop === 'boundary') {
    // 边界终止：菱形。
    ctx.moveTo(q.x, q.y - 4);
    ctx.lineTo(q.x + 4, q.y);
    ctx.lineTo(q.x, q.y + 4);
    ctx.lineTo(q.x - 4, q.y);
    ctx.closePath();
  } else {
    ctx.arc(q.x, q.y, 3, 0, Math.PI * 2);
  }
  ctx.fill();
}

/**
 * 绘制格点张量手柄：一条沿主轴的双向线段 + 中心圆点。
 * 线段长度随各向异性变化；正在编辑的格点高亮。
 */
export function drawTensorHandles(ctx, field, transform, activeIndex) {
  for (let iy = 0; iy < field.ny; iy++) {
    for (let ix = 0; ix < field.nx; ix++) {
      const k = iy * field.nx + ix;
      const t = field.cells[k];
      const e = eigSym2x2(t.a, t.b, t.c);
      const c = transform.toPixel(ix, iy);
      const len = 6 + 10 * Math.min(1, e.anisotropy);
      const dx = e.v1.x * len;
      const dy = e.v1.y * len;

      ctx.beginPath();
      ctx.moveTo(c.x - dx, c.y - dy);
      ctx.lineTo(c.x + dx, c.y + dy);
      ctx.strokeStyle = k === activeIndex ? 'rgba(255, 212, 0, 0.95)' : 'rgba(0, 120, 80, 0.55)';
      ctx.lineWidth = k === activeIndex ? 2.4 : 1.4;
      ctx.stroke();

      ctx.beginPath();
      ctx.arc(c.x, c.y, k === activeIndex ? 4 : 2.6, 0, Math.PI * 2);
      ctx.fillStyle = k === activeIndex ? '#ffd400' : 'rgba(0, 90, 60, 0.8)';
      ctx.fill();
    }
  }
}

/**
 * 前后两张 LIC 纹理的差异图：灰度差放大后以红色热力显示，无差异处为深色。
 * 纯函数，不接触 DOM，供页面与自动化测试共用。
 */
export function diffImageData(licA, licB) {
  if (licA.width !== licB.width || licA.height !== licB.height) {
    throw new Error('差异图要求两张 LIC 尺寸一致');
  }
  const image = createImageData(licA.width, licA.height);
  const d = image.data;
  for (let i = 0; i < licA.gray.length; i++) {
    const diff = Math.min(1, Math.abs(licA.gray[i] - licB.gray[i]) * 4);
    const k = i * 4;
    d[k] = Math.round(40 + 215 * diff);
    d[k + 1] = Math.round(20 + 20 * diff);
    d[k + 2] = Math.round(30 + 30 * diff);
    d[k + 3] = 255;
  }
  return image;
}

/** 找到距像素点最近的格点索引（场索引），超出容差返回 -1。 */
export function pickGridPoint(px, py, field, transform, tolerance = 12) {
  let best = -1;
  let bestD = tolerance;
  for (let iy = 0; iy < field.ny; iy++) {
    for (let ix = 0; ix < field.nx; ix++) {
      const q = transform.toPixel(ix, iy);
      const d = Math.hypot(q.x - px, q.y - py);
      if (d < bestD) {
        bestD = d;
        best = iy * field.nx + ix;
      }
    }
  }
  return best;
}
