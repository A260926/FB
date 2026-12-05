// 精确有理数运算（BigInt 分子/分母，始终约分，分母恒正）。
// 教学页所有收益与概率都经过这里，避免 0.1+0.2 !== 0.3 一类浮点误差，
// 也保证“负值是否合法”这类判断是精确的。

function absBig(x) {
  return x < 0n ? -x : x;
}

function gcdBig(a, b) {
  a = absBig(a);
  b = absBig(b);
  while (b !== 0n) {
    const t = a % b;
    a = b;
    b = t;
  }
  return a === 0n ? 1n : a;
}

export class Rat {
  /**
   * @param {bigint|number} n 分子
   * @param {bigint|number} [d] 分母
   */
  constructor(n, d = 1) {
    let nn = typeof n === 'bigint' ? n : BigInt(Math.trunc(n));
    let dd = typeof d === 'bigint' ? d : BigInt(Math.trunc(d));
    if (dd === 0n) throw new Error('Rat: 分母不能为 0');
    if (dd < 0n) {
      nn = -nn;
      dd = -dd;
    }
    const g = gcdBig(nn, dd);
    this.n = nn / g;
    this.d = dd / g;
    Object.freeze(this);
  }

  static zero() {
    return R(0);
  }

  static one() {
    return R(1);
  }

  /** 解析课堂输入：整数、分数 `1/2`、小数 `0.5`、`.25`、`-3/4`。 */
  static parse(text) {
    if (text instanceof Rat) return text;
    const s = String(text).trim().replace(/\s+/g, '');
    if (s === '') throw new Error('空的有理数');

    let m = /^([+-]?\d+)\/([+-]?\d+)$/.exec(s);
    if (m) return new Rat(BigInt(m[1]), BigInt(m[2]));

    m = /^([+-]?)(?:(\d+)\.(\d*)|(\.\d+)|(\d+))$/.exec(s);
    if (!m) throw new Error(`无法解析为有理数: ${s}`);
    const sign = m[1] === '-' ? -1n : 1n;
    if (m[2] !== undefined) {
      // 整数部分 + 小数部分（允许 `1.`），分母为 10^小数位数
      const frac = m[3] ?? '';
      const digits = BigInt(m[2] + frac);
      return new Rat(sign * digits, 10n ** BigInt(frac.length));
    }
    if (m[4] !== undefined) {
      // `.123`
      const frac = m[4].slice(1);
      return new Rat(sign * BigInt(frac), 10n ** BigInt(frac.length));
    }
    return new Rat(sign * BigInt(m[5]));
  }

  add(o) {
    o = Rat.of(o);
    return new Rat(this.n * o.d + o.n * this.d, this.d * o.d);
  }

  sub(o) {
    o = Rat.of(o);
    return new Rat(this.n * o.d - o.n * this.d, this.d * o.d);
  }

  mul(o) {
    o = Rat.of(o);
    return new Rat(this.n * o.n, this.d * o.d);
  }

  div(o) {
    o = Rat.of(o);
    if (o.n === 0n) throw new Error('Rat: 除以 0');
    return new Rat(this.n * o.d, this.d * o.n);
  }

  neg() {
    return new Rat(-this.n, this.d);
  }

  abs() {
    return this.n < 0n ? new Rat(-this.n, this.d) : this;
  }

  /** 用任意可构造值得到 Rat。 */
  static of(v) {
    if (v instanceof Rat) return v;
    if (typeof v === 'bigint') return new Rat(v);
    if (typeof v === 'number') {
      if (!Number.isFinite(v)) throw new Error(`非有限数: ${v}`);
      // 仅用于来自滑块/像素的数值：按字符串精确还原十进制。
      return Rat.parse(String(v));
    }
    return Rat.parse(v);
  }

  /** @returns {-1|0|1} */
  cmp(o) {
    o = Rat.of(o);
    const lhs = this.n * o.d;
    const rhs = o.n * this.d;
    if (lhs < rhs) return -1;
    if (lhs > rhs) return 1;
    return 0;
  }

  eq(o) {
    return this.cmp(o) === 0;
  }
  lt(o) {
    return this.cmp(o) < 0;
  }
  le(o) {
    return this.cmp(o) <= 0;
  }
  gt(o) {
    return this.cmp(o) > 0;
  }
  ge(o) {
    return this.cmp(o) >= 0;
  }
  isZero() {
    return this.n === 0n;
  }
  sign() {
    return this.n > 0n ? 1 : this.n < 0n ? -1 : 0;
  }
  isInteger() {
    return this.d === 1n;
  }

  /** 精确分数文本，如 `1/2`、`-3/4`、`2`。 */
  toString() {
    return this.d === 1n ? String(this.n) : `${this.n}/${this.d}`;
  }

  /** 数值投影（仅用于 SVG 坐标）。 */
  toNumber() {
    return Number(this.n) / Number(this.d);
  }

  /** 近似十进制文本（仅作辅助显示）。 */
  toApprox(maxFrac = 6) {
    const v = this.toNumber();
    let s = v.toFixed(maxFrac);
    if (s.includes('.')) s = s.replace(/0+$/, '').replace(/\.$/, '');
    return s;
  }
}

export function R(n, d = 1) {
  return new Rat(n, d);
}

export function ratSum(xs) {
  let acc = Rat.zero();
  for (const x of xs) acc = acc.add(Rat.of(x));
  return acc;
}

export function ratMax(xs) {
  let best = xs[0];
  for (const x of xs.slice(1)) if (Rat.of(x).gt(best)) best = Rat.of(x);
  return best;
}

export function ratMin(xs) {
  let best = xs[0];
  for (const x of xs.slice(1)) if (Rat.of(x).lt(best)) best = Rat.of(x);
  return best;
}

/** 把字符串矩阵解析为 Rat 矩阵；返回 { A, errors }。 */
export function parseMatrix(rows) {
  const out = [];
  const errors = [];
  rows.forEach((row, i) => {
    const outRow = [];
    row.forEach((cell, j) => {
      try {
        outRow.push(Rat.parse(cell));
      } catch (e) {
        outRow.push(null);
        errors.push({ i, j, value: cell, message: e.message });
      }
    });
    out.push(outRow);
  });
  return { matrix: out, errors };
}

/** 矩阵/向量的深拷贝（Rat 本身不可变，数组需要复制）。 */
export function cloneRatMatrix(M) {
  return M.map((row) => row.slice());
}
