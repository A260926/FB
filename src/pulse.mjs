// 基带脉冲成型：每符号 SPS=8 样本，升余弦脉冲，符号周期归一化为 1。
// 脉冲在 ±span 个符号处截断；span 取偶数，使脉冲长度为 span*SPS+1（奇数），
// 峰值样本精确落在整数样本位置，便于课堂上逐样本追踪。

export const SPS = 8;

export function raisedCosine(rolloff = 0.5, span = 4, sps = SPS) {
  if (!Number.isInteger(span) || span < 2 || span % 2 !== 0) {
    throw new Error('span 必须是正偶数');
  }
  const half = span / 2; // 脉冲向峰值两侧各延伸 half 个符号
  const taps = span * sps + 1;
  const h = new Array(taps);
  const beta = rolloff;
  for (let i = 0; i < taps; i++) {
    const t = (i - half * sps) / sps; // 以符号周期为单位的时间
    if (Math.abs(t) < 1e-12) {
      h[i] = 1;
      continue;
    }
    // sinc：整数样本点（t=±1,±2,…）严格置零，避免浮点 sin(π) 的残差
    const s = Math.abs(t - Math.round(t)) < 1e-12 ? 0 : Math.sin(Math.PI * t) / (Math.PI * t);
    const denom = 1 - (2 * beta * t) ** 2;
    // 分母在 t=±1/(2β) 处为零；洛必达极限为 π/4
    const g = Math.abs(denom) < 1e-12
      ? Math.PI / 4
      : Math.cos(Math.PI * beta * t) / denom;
    h[i] = s * g;
  }
  return h;
}

// 对符号序列做过采样脉冲成型（全卷积，不做循环包裹）。
// 返回长度 symbols.length*sps + pulse.length - 1 的样本序列。
export function upsampleAndPulse(symbols, pulse, sps = SPS) {
  const up = new Float64Array(symbols.length * sps);
  for (let k = 0; k < symbols.length; k++) up[k * sps] = symbols[k];
  return convolve(up, pulse);
}

// 通用线性卷积（full）。长度严格为 a.length + b.length - 1，
// 边界零填充，不做任何截断或假设——课堂重点检查的卷积边界即由此保证。
export function convolve(a, b) {
  const out = new Float64Array(a.length + b.length - 1);
  for (let i = 0; i < a.length; i++) {
    const ai = a[i];
    if (ai === 0) continue;
    for (let j = 0; j < b.length; j++) out[i + j] += ai * b[j];
  }
  return out;
}
