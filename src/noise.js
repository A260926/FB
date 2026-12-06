// 可复现的白噪声纹理。
// 使用 mulberry32 确定性 PRNG：相同种子永远生成相同噪声，
// 这样拖动张量前后两次 LIC 的差异只来自场本身，噪声输入完全锁定。

/** mulberry32：小巧、快速、无依赖的确定性 32 位 PRNG。 */
export function mulberry32(seed) {
  let a = seed >>> 0;
  return function next() {
    a |= 0;
    a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

export class NoiseField {
  /**
   * @param {number} seed 整数种子
   * @param {number} width 噪声图宽（像素）
   * @param {number} height 噪声图高（像素）
   */
  constructor(seed, width, height) {
    this.seed = seed >>> 0;
    this.width = width;
    this.height = height;
    const rand = mulberry32(this.seed);
    // 浮点白噪声，取值 [0,1)，均值 0.5。
    this.values = new Float32Array(width * height);
    for (let i = 0; i < this.values.length; i++) this.values[i] = rand();
  }

  /** 最近邻取值，像素坐标越界时夹取到边缘。 */
  sampleNearest(px, py) {
    const ix = Math.max(0, Math.min(this.width - 1, Math.round(px)));
    const iy = Math.max(0, Math.min(this.height - 1, Math.round(py)));
    return this.values[iy * this.width + ix];
  }

  /** 双线性取值，像素坐标越界时夹取到边缘。 */
  sampleBilinear(px, py) {
    const x = Math.max(0, Math.min(this.width - 1.0001, px));
    const y = Math.max(0, Math.min(this.height - 1.0001, py));
    const x0 = Math.floor(x);
    const y0 = Math.floor(y);
    const tx = x - x0;
    const ty = y - y0;
    const v = this.values;
    const w = this.width;
    const i00 = y0 * w + x0;
    const i10 = i00 + 1;
    const i01 = i00 + w;
    const i11 = i01 + 1;
    const top = v[i00] * (1 - tx) + v[i10] * tx;
    const bottom = v[i01] * (1 - tx) + v[i11] * tx;
    return top * (1 - ty) + bottom * ty;
  }
}
