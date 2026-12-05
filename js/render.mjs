// 所有 Canvas 绘制逻辑。只接收仿真结果与游标状态，不持有业务状态，
// 快照对比通过传入第二份结果叠加虚线实现。

export const REGION_COLORS = {
  fill: '#9aa3b2',
  startup: '#9aa3b2',
  train: '#ffb020',
  gap: '#b07cc6',
  decision: '#16a34a'
};

export function setupCanvas(canvas) {
  const dpr = window.devicePixelRatio || 1;
  const rect = canvas.getBoundingClientRect();
  const w = Math.max(300, rect.width);
  const h = canvas.dataset.height ? Number(canvas.dataset.height) : 260;
  canvas.width = Math.round(w * dpr);
  canvas.height = Math.round(h * dpr);
  const ctx = canvas.getContext('2d');
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, w, h);
  return { ctx, w, h };
}

function frame(ctx, w, h, pad) {
  ctx.strokeStyle = '#e5e8ef';
  ctx.lineWidth = 1;
  ctx.beginPath();
  ctx.moveTo(pad.l, pad.t);
  ctx.lineTo(pad.l, h - pad.b);
  ctx.lineTo(w - pad.r, h - pad.b);
  ctx.stroke();
}

function x2px(x, x0, x1, pad, w) {
  return pad.l + (x - x0) / (x1 - x0) * (w - pad.l - pad.r);
}
function y2px(y, yMax, pad, h) {
  const H = h - pad.t - pad.b;
  // y=+yMax 贴顶、y=0 居中、y=-yMax 贴底
  return pad.t + (1 - y / yMax) * H / 2;
}

// 接收波形：分区底色、波形、实际采样点、判决点、游标、快照叠加。
export function drawWaveform(canvas, result, cursor, snapshot = null) {
  const { ctx, w, h } = setupCanvas(canvas);
  const pad = { l: 46, r: 14, t: 12, b: 22 };
  const { rxWave, params, regions, pulseHalf, decisions } = result;
  const SPS = result.constants.SPS;
  const x0 = 0;
  const x1 = rxWave.length - 1;
  const yMax = Math.max(1, ...rxWave.map((v) => Math.abs(v))) * 1.15;
  const X = (x) => x2px(x, x0, x1, pad, w);
  const Y = (y) => y2px(y, yMax, pad, h);

  // 分区底色：符号 d 的样本区间为 [pulseHalf + d*8 - 4, pulseHalf + (d+1)*8 - 4)
  const shade = (xa, xb, color) => {
    ctx.fillStyle = color;
    ctx.globalAlpha = 0.13;
    ctx.fillRect(xa, pad.t, Math.max(0, xb - xa), h - pad.t - pad.b);
    ctx.globalAlpha = 1;
  };
  // 滤波启动从样本 0 开始，把 full 卷积的前导瞬态也包含进来
  shade(X(0), X(pulseHalf + regions.trainStart * SPS - SPS / 2), REGION_COLORS.startup);
  shade(X(pulseHalf + regions.trainStart * SPS - SPS / 2),
    X(pulseHalf + regions.trainEnd * SPS - SPS / 2), REGION_COLORS.train);
  shade(X(pulseHalf + regions.trainEnd * SPS - SPS / 2),
    X(pulseHalf + regions.decStart * SPS - SPS / 2), REGION_COLORS.gap);
  shade(X(pulseHalf + regions.decStart * SPS - SPS / 2),
    X(pulseHalf + params.numSymbols * SPS - SPS / 2), REGION_COLORS.decision);

  // 信道拖尾（full 卷积保留的最后一个符号之后的完整回波）
  const tailX = X(pulseHalf + params.numSymbols * SPS);
  shade(tailX, X(rxWave.length - 1), REGION_COLORS.startup);
  ctx.strokeStyle = '#c3c9d4';
  ctx.setLineDash([4, 4]);
  ctx.beginPath();
  ctx.moveTo(tailX, pad.t);
  ctx.lineTo(tailX, h - pad.b);
  ctx.stroke();
  ctx.setLineDash([]);
  ctx.fillStyle = '#8a92a3';
  ctx.font = '11px system-ui';
  ctx.fillText('信道拖尾 →', tailX + 4, pad.t + 12);

  // 零基线与纵向刻度
  ctx.strokeStyle = '#d7dce5';
  ctx.beginPath();
  ctx.moveTo(pad.l, Y(0));
  ctx.lineTo(w - pad.r, Y(0));
  ctx.stroke();
  ctx.fillStyle = '#8a92a3';
  ctx.font = '10px ui-monospace, monospace';
  for (const gy of [-1, 0, 1]) {
    ctx.fillText(gy.toFixed(1), 8, Y(gy) + 3);
  }
  frame(ctx, w, h, pad);

  // 快照波形（冻结比较，虚线）
  if (snapshot) {
    ctx.strokeStyle = 'rgba(124,58,237,0.55)';
    ctx.lineWidth = 1.2;
    ctx.setLineDash([5, 4]);
    ctx.beginPath();
    snapshot.rxWave.forEach((v, i) => {
      const px = X(i); const py = Y(v);
      i === 0 ? ctx.moveTo(px, py) : ctx.lineTo(px, py);
    });
    ctx.stroke();
    ctx.setLineDash([]);
  }

  // 接收波形
  ctx.strokeStyle = '#1f2430';
  ctx.lineWidth = 1.3;
  ctx.beginPath();
  rxWave.forEach((v, i) => {
    const px = X(i); const py = Y(v);
    i === 0 ? ctx.moveTo(px, py) : ctx.lineTo(px, py);
  });
  ctx.stroke();

  // 实际采样点（按区域着色的小圆点）
  for (const s of result.steps) {
    const color = s.mode === 'train' ? REGION_COLORS.train
      : s.mode === 'decision' ? REGION_COLORS.decision
        : s.mode === 'gap' ? REGION_COLORS.gap : REGION_COLORS.startup;
    ctx.fillStyle = color;
    ctx.beginPath();
    ctx.arc(X(s.sampleIndex), Y(s.x), 2.4, 0, Math.PI * 2);
    ctx.fill();
  }

  // 每次正式判决实际使用的样本：方框标注，错误用红圈
  for (const dec of decisions) {
    const px = X(dec.sampleIndex);
    const py = Y(dec.x);
    ctx.strokeStyle = dec.isError ? '#dc2626' : '#0f7a3a';
    ctx.lineWidth = 1.4;
    ctx.strokeRect(px - 3.5, py - 3.5, 7, 7);
    if (dec.isError) {
      ctx.strokeStyle = '#dc2626';
      ctx.beginPath();
      ctx.arc(px, py, 6.5, 0, Math.PI * 2);
      ctx.stroke();
    }
  }

  // 游标
  if (Number.isInteger(cursor)) {
    const cx = X(cursor);
    ctx.strokeStyle = '#165dff';
    ctx.lineWidth = 1.5;
    ctx.setLineDash([6, 4]);
    ctx.beginPath();
    ctx.moveTo(cx, pad.t);
    ctx.lineTo(cx, h - pad.b);
    ctx.stroke();
    ctx.setLineDash([]);
    ctx.fillStyle = '#165dff';
    ctx.beginPath();
    ctx.arc(cx, Y(rxWave[cursor] ?? 0), 3.5, 0, Math.PI * 2);
    ctx.fill();
    ctx.fillStyle = '#165dff';
    ctx.font = '11px ui-monospace, monospace';
    ctx.fillText('n=' + cursor, cx + 5, pad.t + 12);
  }

  // 横轴标注
  ctx.fillStyle = '#8a92a3';
  ctx.font = '10px ui-monospace, monospace';
  ctx.fillText('样本索引 0', pad.l, h - 7);
  ctx.fillText('x=' + x1, w - pad.r - 40, h - 7);
}

// 眼图：按区域分色的两符号折叠轨迹，采样时刻竖线固定在局部坐标 0 / 8。
export function drawEye(canvas, folds, visible, result, snapshotFolds = null) {
  const { ctx, w, h } = setupCanvas(canvas);
  const pad = { l: 46, r: 14, t: 12, b: 26 };
  const SPS = result.constants.SPS;
  const span = 2 * SPS;
  let yMax = 1;
  for (const f of folds) for (const v of f.values) yMax = Math.max(yMax, Math.abs(v));
  if (snapshotFolds) for (const f of snapshotFolds) for (const v of f.values) yMax = Math.max(yMax, Math.abs(v));
  yMax *= 1.15;
  const X = (q) => pad.l + q / (span - 1) * (w - pad.l - pad.r);
  const Y = (y) => y2px(y, yMax, pad, h);

  ctx.strokeStyle = '#d7dce5';
  ctx.beginPath();
  ctx.moveTo(pad.l, Y(0));
  ctx.lineTo(w - pad.r, Y(0));
  ctx.stroke();
  ctx.fillStyle = '#8a92a3';
  ctx.font = '10px ui-monospace, monospace';
  ctx.fillText('0', 8, Y(0) + 3);
  frame(ctx, w, h, pad);

  const drawSet = (set, alpha, dashed, colorOverride = null) => {
    for (const f of set) {
      if (!visible[f.region]) continue;
      ctx.strokeStyle = colorOverride ?? REGION_COLORS[f.region];
      ctx.globalAlpha = alpha;
      ctx.lineWidth = 1.1;
      ctx.setLineDash(dashed ? [4, 3] : []);
      ctx.beginPath();
      f.values.forEach((v, q) => {
        const px = X(q); const py = Y(v);
        q === 0 ? ctx.moveTo(px, py) : ctx.lineTo(px, py);
      });
      ctx.stroke();
    }
    ctx.globalAlpha = 1;
    ctx.setLineDash([]);
  };
  if (snapshotFolds) drawSet(snapshotFolds, 0.4, true, '#7c3aed');
  drawSet(folds, 0.55, false);

  // 每条折叠轨迹在采样时刻（局部坐标 0 与 8）实际取到的样本点
  for (const f of folds) {
    if (!visible[f.region]) continue;
    ctx.fillStyle = REGION_COLORS[f.region];
    ctx.globalAlpha = 0.85;
    for (const q of [0, SPS]) {
      ctx.beginPath();
      ctx.arc(X(q), Y(f.values[q]), 2, 0, Math.PI * 2);
      ctx.fill();
    }
  }
  ctx.globalAlpha = 1;

  // 判决门限与采样时刻（每轨迹局部坐标 0、8）
  ctx.strokeStyle = '#dc2626';
  ctx.setLineDash([2, 3]);
  ctx.beginPath();
  ctx.moveTo(pad.l, Y(0));
  ctx.lineTo(w - pad.r, Y(0));
  ctx.stroke();
  ctx.setLineDash([]);
  ctx.strokeStyle = '#165dff';
  ctx.setLineDash([5, 4]);
  for (const q of [0, SPS]) {
    ctx.beginPath();
    ctx.moveTo(X(q), pad.t);
    ctx.lineTo(X(q), h - pad.b);
    ctx.stroke();
  }
  ctx.setLineDash([]);
  ctx.fillStyle = '#165dff';
  ctx.font = '10px system-ui';
  ctx.fillText('采样/判决时刻', X(0) + 4, h - 9);
  ctx.fillText('+1 符号', X(SPS) + 4, h - 9);
}

// 训练 MSE 曲线，冻结点单独标记。
export function drawMse(canvas, result) {
  const { ctx, w, h } = setupCanvas(canvas);
  const pad = { l: 50, r: 14, t: 12, b: 24 };
  const data = result.mseHistory;
  if (!data.length) {
    ctx.fillStyle = '#8a92a3';
    ctx.font = '12px system-ui';
    ctx.fillText('无训练数据', pad.l, pad.t + 14);
    return;
  }
  const yMax = Math.max(...data) * 1.1;
  const X = (i) => pad.l + i / (data.length - 1) * (w - pad.l - pad.r);
  const Y = (v) => h - pad.b - v / yMax * (h - pad.t - pad.b);
  frame(ctx, w, h, pad);
  ctx.strokeStyle = '#ffb020';
  ctx.lineWidth = 1.5;
  ctx.beginPath();
  data.forEach((v, i) => (i === 0 ? ctx.moveTo(X(i), Y(v)) : ctx.lineTo(X(i), Y(v))));
  ctx.stroke();
  ctx.fillStyle = '#8a92a3';
  ctx.font = '10px ui-monospace, monospace';
  ctx.fillText('MSE', 14, pad.t + 10);
  ctx.fillText('训练步 0', pad.l, h - 8);
  ctx.fillText(String(data.length - 1), w - pad.r - 30, h - 8);
  ctx.fillStyle = '#b07cc6';
  ctx.beginPath();
  ctx.arc(X(data.length - 1), Y(data[data.length - 1]), 3.5, 0, Math.PI * 2);
  ctx.fill();
  ctx.fillStyle = '#6b7280';
  ctx.font = '10px system-ui';
  ctx.fillText('此处冻结系数', X(data.length - 1) - 60, Y(data[data.length - 1]) - 6);
}

// 五抽头系数柱状图，叠加快照系数。
export function drawCoeffs(canvas, result, snapshot = null) {
  const { ctx, w, h } = setupCanvas(canvas);
  const pad = { l: 40, r: 14, t: 14, b: 26 };
  const weights = result.frozenWeights;
  const snap = snapshot?.frozenWeights ?? null;
  const yMax = Math.max(1, ...weights.map(Math.abs), ...(snap ? [...snap].map(Math.abs) : [0])) * 1.2;
  const Y = (v) => y2px(v, yMax, pad, h);
  frame(ctx, w, h, pad);
  ctx.strokeStyle = '#d7dce5';
  ctx.beginPath();
  ctx.moveTo(pad.l, Y(0));
  ctx.lineTo(w - pad.r, Y(0));
  ctx.stroke();
  const n = weights.length;
  const slot = (w - pad.l - pad.r) / n;
  const bw = slot * 0.32;
  weights.forEach((v, i) => {
    const cx = pad.l + slot * (i + 0.5);
    ctx.fillStyle = i === Math.floor(n / 2) ? '#165dff' : '#4b8bff';
    ctx.fillRect(cx - bw, Math.min(Y(0), Y(v)), bw * 2, Math.abs(Y(v) - Y(0)));
    if (snap) {
      const sv = snap[i];
      ctx.strokeStyle = '#7c3aed';
      ctx.lineWidth = 1.5;
      ctx.strokeRect(cx - bw - 2, Math.min(Y(0), Y(sv)), bw * 2 + 4, Math.abs(Y(sv) - Y(0)));
    }
    ctx.fillStyle = '#4b5563';
    ctx.font = '10px ui-monospace, monospace';
    ctx.fillText('w' + i, cx - 8, h - 9);
    ctx.fillText(v.toFixed(3), cx - 16, v >= 0 ? Y(v) + 12 : Y(v) - 4);
  });
  ctx.fillStyle = '#8a92a3';
  ctx.font = '10px system-ui';
  ctx.fillText('冻结系数（紫框为快照）', pad.l, pad.t - 2);
}
