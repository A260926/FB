// 精确分数运算：分子分母均为 BigInt，全程整数运算，不使用浮点数。
// 单纯形表中每一步的系数、比值、右端项都用 Fraction 表示，
// 因此“每步等式关系”和“代回原约束”都可以做严格断言。

const gcd = (a, b) => {
  a = a < 0n ? -a : a;
  b = b < 0n ? -b : b;
  while (b) {
    const t = a % b;
    a = b;
    b = t;
  }
  return a;
};

export class F {
  /**
   * @param {bigint|number|string} n 分子
   * @param {bigint|number|string} [d=1] 分母（必须非零）
   */
  constructor(n, d = 1) {
    let nn = typeof n === 'bigint' ? n : BigInt(n);
    let dd = typeof d === 'bigint' ? d : BigInt(d);
    if (dd === 0n) throw new Error('分数分母不能为 0');
    if (dd < 0n) {
      nn = -nn;
      dd = -dd;
    }
    if (nn === 0n) {
      this.n = 0n;
      this.d = 1n;
      return;
    }
    const g = gcd(nn, dd);
    this.n = nn / g;
    this.d = dd / g;
    Object.freeze(this);
  }

  static zero() { return ZERO; }
  static one() { return ONE; }
  static isF(x) { return x instanceof F; }

  static from(x) {
    if (x instanceof F) return x;
    if (typeof x === 'bigint') return new F(x);
    if (typeof x === 'number') return F.parse(String(x));
    if (typeof x === 'string') return F.parse(x);
    throw new Error('无法构造分数: ' + String(x));
  }

  /**
   * 解析学生输入的有理系数：
   *  - 整数: 12, -3
   *  - 分数: 1/2, -1/4, 2 / 3（允许空白）
   *  - 有限小数: 0.5, -0.25, 1.0（按十进制精确转分数）
   */
  static parse(text) {
    if (text instanceof F) return text;
    if (typeof text === 'number') return F.parse(String(text));
    if (typeof text === 'bigint') return new F(text);
    const s = String(text).trim().replace(/\s+/g, '');
    if (s === '') throw new Error('空系数');
    // 分数形式 a/b
    const frac = /^([+-]?\d+)\/([+-]?\d+)$/.exec(s);
    if (frac) {
      return new F(BigInt(frac[1]), BigInt(frac[2]));
    }
    // 小数形式
    const dec = /^([+-]?)(\d+)(?:\.(\d+))?$/.exec(s);
    if (dec) {
      const sign = dec[1] === '-' ? -1n : 1n;
      const intPart = BigInt(dec[2]);
      const fracPart = dec[3] || '';
      const scale = 10n ** BigInt(fracPart.length);
      const num = sign * (intPart * scale + BigInt(fracPart || '0'));
      return new F(num, scale);
    }
    // 纯整数（含正负号）
    if (/^[+-]?\d+$/.test(s)) return new F(BigInt(s));
    throw new Error(`不是合法有理数: “${text}”（支持整数、a/b、有限小数）`);
  }

  add(o) { o = F.from(o); return new F(this.n * o.d + o.n * this.d, this.d * o.d); }
  sub(o) { o = F.from(o); return new F(this.n * o.d - o.n * this.d, this.d * o.d); }
  mul(o) { o = F.from(o); return new F(this.n * o.n, this.d * o.d); }
  div(o) {
    o = F.from(o);
    if (o.n === 0n) throw new Error('分数除以 0');
    return new F(this.n * o.d, this.d * o.n);
  }
  neg() { return new F(-this.n, this.d); }
  abs() { return this.n < 0n ? new F(-this.n, this.d) : this; }

  cmp(o) {
    o = F.from(o);
    const lhs = this.n * o.d;
    const rhs = o.n * this.d;
    return lhs < rhs ? -1 : lhs > rhs ? 1 : 0;
  }
  eq(o) { return this.cmp(o) === 0; }
  lt(o) { return this.cmp(o) < 0; }
  le(o) { return this.cmp(o) <= 0; }
  gt(o) { return this.cmp(o) > 0; }
  ge(o) { return this.cmp(o) >= 0; }
  isZero() { return this.n === 0n; }
  isPos() { return this.n > 0n; }
  isNeg() { return this.n < 0n; }
  sign() { return this.n > 0n ? 1 : this.n < 0n ? -1 : 0; }

  /** 转成普通 JS number（仅用于可选的数值提示，算法不依赖） */
  toNumber() { return Number(this.n) / Number(this.d); }

  toString() {
    if (this.d === 1n) return this.n.toString();
    return `${this.n}/${this.d}`;
  }

  toJSON() { return { __f: true, n: this.n.toString(), d: this.d.toString() }; }

  static fromJSON(obj) {
    if (obj instanceof F) return obj;
    if (obj && obj.__f) return new F(BigInt(obj.n), BigInt(obj.d));
    return F.parse(obj);
  }
}

const ZERO = new F(0);
const ONE = new F(1);
F.ZERO = ZERO;
F.ONE = ONE;

/** 表格显示用：把负号渲染成排版用的 −，分数保持 a/b。 */
export function fmt(f) {
  if (f == null) return '';
  if (!(f instanceof F)) f = F.from(f);
  const s = f.toString();
  return s.replace(/^-/, '−');
}

/** 紧凑的表达式显示：0 显示为 0，±1 系数在项里可省略 1。 */
export function fmtTerm(coef, name, first = false) {
  if (coef.isZero()) return '';
  const abs = coef.abs();
  const coefStr = abs.d === 1n ? abs.n.toString() : `${abs.n}/${abs.d}`;
  let body;
  if (abs.eq(F.ONE)) body = name;
  else body = `${coefStr}·${name}`;
  if (first) return (coef.isNeg() ? '−' : '') + body;
  return (coef.isNeg() ? ' − ' : ' + ') + body;
}

export function parseRationalOrZero(text) {
  const s = String(text ?? '').trim();
  if (s === '') return F.zero();
  return F.parse(s);
}
