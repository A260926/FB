/**
 * 观测屏 Canvas 2D 渲染 —— 只负责亮度显示。
 * 亮度严格取 I/I₀；消光时亮度为 0，不添加任何“看到一点光”的噪声。
 */

export function drawScreen(canvas, brightnessInfo, options = {}) {
  const ctx = canvas.getContext('2d');
  if (!ctx) return;
  const dpr = options.dpr || Math.min(window.devicePixelRatio || 1, 2);
  const rect = canvas.getBoundingClientRect();
  const cssWidth = Math.max(1, rect.width || canvas.clientWidth || 320);
  const cssHeight = Math.max(1, rect.height || canvas.clientHeight || 240);
  const width = Math.round(cssWidth * dpr);
  const height = Math.round(cssHeight * dpr);

  if (canvas.width !== width || canvas.height !== height) {
    canvas.width = width;
    canvas.height = height;
  }

  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, cssWidth, cssHeight);

  const brightness = brightnessInfo.brightness;
  const insetX = cssWidth * 0.1;
  const insetY = cssHeight * 0.12;
  const screenX = insetX;
  const screenY = insetY;
  const screenW = cssWidth - insetX * 2;
  const screenH = cssHeight - insetY * 2;

  // 外围暗场
  const backdrop = ctx.createLinearGradient(0, 0, 0, cssHeight);
  backdrop.addColorStop(0, '#070b12');
  backdrop.addColorStop(1, '#030509');
  ctx.fillStyle = backdrop;
  ctx.fillRect(0, 0, cssWidth, cssHeight);

  // 屏幕边框
  ctx.save();
  ctx.strokeStyle = 'rgba(120, 165, 200, 0.35)';
  ctx.lineWidth = 1.25;
  roundRect(ctx, screenX, screenY, screenW, screenH, 6);
  ctx.stroke();

  // 屏幕底色（完全消光时近乎全黑）
  const base = ctx.createLinearGradient(screenX, screenY, screenX, screenY + screenH);
  base.addColorStop(0, '#0a1119');
  base.addColorStop(1, '#060a10');
  ctx.fillStyle = base;
  ctx.fillRect(screenX + 1, screenY + 1, screenW - 2, screenH - 2);

  if (brightness > 0.0005) {
    const cx = screenX + screenW / 2;
    const cy = screenY + screenH / 2;
    const radius = Math.min(screenW, screenH) * (0.34 + 0.16 * Math.sqrt(brightness));
    const glow = ctx.createRadialGradient(cx, cy, 0, cx, cy, radius);
    const alpha = Math.min(1, 0.16 + 0.84 * brightness);
    glow.addColorStop(0, `rgba(255, 253, 238, ${alpha})`);
    glow.addColorStop(0.32, `rgba(255, 236, 200, ${alpha * 0.72})`);
    glow.addColorStop(0.7, `rgba(190, 214, 255, ${alpha * 0.16})`);
    glow.addColorStop(1, 'rgba(20, 30, 50, 0)');
    ctx.fillStyle = glow;
    ctx.fillRect(screenX + 1, screenY + 1, screenW - 2, screenH - 2);

    // 中心亮斑
    const core = ctx.createRadialGradient(cx, cy, 0, cx, cy, Math.max(2, radius * 0.2));
    core.addColorStop(0, `rgba(255, 255, 255, ${Math.min(1, 0.35 + 0.65 * brightness)})`);
    core.addColorStop(1, 'rgba(255, 245, 220, 0)');
    ctx.fillStyle = core;
    ctx.fillRect(screenX + 1, screenY + 1, screenW - 2, screenH - 2);
  }

  // 屏幕细栅格
  ctx.save();
  ctx.beginPath();
  ctx.rect(screenX + 1, screenY + 1, screenW - 2, screenH - 2);
  ctx.clip();
  ctx.strokeStyle = 'rgba(130, 170, 210, 0.07)';
  ctx.lineWidth = 1;
  const step = 18;
  for (let x = screenX + step; x < screenX + screenW; x += step) {
    ctx.beginPath();
    ctx.moveTo(x, screenY);
    ctx.lineTo(x, screenY + screenH);
    ctx.stroke();
  }
  for (let y = screenY + step; y < screenY + screenH; y += step) {
    ctx.beginPath();
    ctx.moveTo(screenX, y);
    ctx.lineTo(screenX + screenW, y);
    ctx.stroke();
  }
  ctx.restore();

  // 中心十字准星
  ctx.strokeStyle = brightness > 0.0005 ? 'rgba(255, 255, 255, 0.16)' : 'rgba(150, 175, 200, 0.12)';
  ctx.lineWidth = 1;
  ctx.beginPath();
  ctx.moveTo(screenX + screenW / 2, screenY + screenH / 2 - 9);
  ctx.lineTo(screenX + screenW / 2, screenY + screenH / 2 + 9);
  ctx.moveTo(screenX + screenW / 2 - 9, screenY + screenH / 2);
  ctx.lineTo(screenX + screenW / 2 + 9, screenY + screenH / 2);
  ctx.stroke();

  ctx.restore();

  // 角标
  ctx.font = `600 ${Math.round(cssHeight * 0.045 + 8)}px "SF Mono", ui-monospace, Menlo, monospace`;
  ctx.textBaseline = 'top';
  ctx.fillStyle = brightness > 0.0005 ? 'rgba(255, 246, 214, 0.9)' : 'rgba(120, 150, 180, 0.75)';
  ctx.fillText(brightnessInfo.extinct ? 'EXTINCT' : 'SCREEN', screenX, 8);
  ctx.textAlign = 'right';
  ctx.fillStyle = brightness > 0.0005 ? 'rgba(255, 246, 214, 0.9)' : 'rgba(120, 150, 180, 0.75)';
  ctx.fillText(brightnessInfo.extinct ? 'I ≈ 0' : `I/I₀ = ${(brightnessInfo.relativeIntensity * 100).toFixed(1)}%`, screenX + screenW, 8);
}

function roundRect(ctx, x, y, width, height, radius) {
  const r = Math.min(radius, width / 2, height / 2);
  ctx.beginPath();
  ctx.moveTo(x + r, y);
  ctx.arcTo(x + width, y, x + width, y + height, r);
  ctx.arcTo(x + width, y + height, x, y + height, r);
  ctx.arcTo(x, y + height, x, y, r);
  ctx.arcTo(x, y, x + width, y, r);
  ctx.closePath();
}
