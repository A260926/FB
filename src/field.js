// 离散张量场：在 nx*ny 格点上存储对称张量分量，
// 场中任意位置先对张量分量做双线性插值，再对插值结果做特征分解。
// 关键约束：永远不直接插值特征向量——相邻格点的特征向量可能整体反号，
// 直接插值会产生方向折返甚至零向量。

import { ANISO_THRESHOLD, eigSym2x2 } from './tensor.js';

export class TensorField {
  /**
   * @param {number} nx 横向格点数
   * @param {number} ny 纵向格点数
   * @param {Array<{a:number,b:number,c:number}>} [cells] 行优先 nx*ny 个张量，缺省为各向同性单位张量
   */
  constructor(nx, ny, cells) {
    if (!Number.isInteger(nx) || !Number.isInteger(ny) || nx < 2 || ny < 2) {
      throw new Error('TensorField 需要至少 2x2 的格点');
    }
    this.nx = nx;
    this.ny = ny;
    if (cells) {
      if (cells.length !== nx * ny) throw new Error('格点数量与 nx*ny 不一致');
      this.cells = cells.map((t) => ({ a: t.a, b: t.b, c: t.c }));
    } else {
      this.cells = Array.from({ length: nx * ny }, () => ({ a: 1, b: 0, c: 1 }));
    }
  }

  index(ix, iy) {
    return iy * this.nx + ix;
  }

  get(ix, iy) {
    return this.cells[this.index(ix, iy)];
  }

  /** 修改单个格点张量（拖动编辑用），返回被替换的旧张量，便于撤销/前后对比。 */
  set(ix, iy, tensor) {
    const k = this.index(ix, iy);
    const old = this.cells[k];
    this.cells[k] = { a: tensor.a, b: tensor.b, c: tensor.c };
    return old;
  }

  /** 深拷贝，纹理前后对比时保留编辑前快照。 */
  clone() {
    return new TensorField(this.nx, this.ny, this.cells);
  }

  /**
   * 双线性插值出场坐标 (x, y) 处的张量分量。
   * 格点坐标范围 x∈[0,nx-1]、y∈[0,ny-1]，越界返回 null。
   */
  interpolate(x, y) {
    const { nx, ny } = this;
    if (x < 0 || y < 0 || x > nx - 1 || y > ny - 1) return null;
    const x0 = Math.min(Math.floor(x), nx - 2);
    const y0 = Math.min(Math.floor(y), ny - 2);
    const tx = x - x0;
    const ty = y - y0;
    const p00 = this.cells[this.index(x0, y0)];
    const p10 = this.cells[this.index(x0 + 1, y0)];
    const p01 = this.cells[this.index(x0, y0 + 1)];
    const p11 = this.cells[this.index(x0 + 1, y0 + 1)];
    const w00 = (1 - tx) * (1 - ty);
    const w10 = tx * (1 - ty);
    const w01 = (1 - tx) * ty;
    const w11 = tx * ty;
    return {
      a: p00.a * w00 + p10.a * w10 + p01.a * w01 + p11.a * w11,
      b: p00.b * w00 + p10.b * w10 + p01.b * w01 + p11.b * w11,
      c: p00.c * w00 + p10.c * w10 + p01.c * w01 + p11.c * w11,
    };
  }

  /**
   * 场中某点的主方向信息。
   * 先插值张量、再做特征分解；degenerate 为 true 表示各向异性低于公开阈值，
   * 此时方向不可信，调用方必须停止积分。
   */
  sample(x, y) {
    const t = this.interpolate(x, y);
    if (!t) return null;
    const e = eigSym2x2(t.a, t.b, t.c);
    return {
      x,
      y,
      tensor: t,
      axis: e.v1,
      lambda1: e.lambda1,
      lambda2: e.lambda2,
      anisotropy: e.anisotropy,
      degenerate: e.anisotropy < ANISO_THRESHOLD,
    };
  }
}
