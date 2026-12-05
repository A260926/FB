/*!
 * 课堂合成反应练习页 —— 纯逻辑核心
 * 原生 JavaScript 实现；有理数使用 BigInt 精确表示，不依赖任何数值/化学包。
 * 本模块只做形式化的元素/电荷守恒计算与虚拟试剂计量，不涉及实验设备或现实操作。
 *
 * 同时支持：
 *   - 浏览器经典脚本：window.ChemCore
 *   - Node CommonJS：const Chem = require('./js/chem-core.js')
 */
(function (root, factory) {
  const api = factory();
  if (typeof module === 'object' && module.exports) module.exports = api;
  if (root) root.ChemCore = api;
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  /* ============================================================
   * 1. 精确有理数 Q（分子/分母均为 BigInt，构造即约分）
   * ============================================================ */

  function bigGcd(a, b) {
    if (a < 0n) a = -a;
    if (b < 0n) b = -b;
    while (b !== 0n) { const t = a % b; a = b; b = t; }
    return a;
  }

  class Q {
    constructor(n, d) {
      let nn = typeof n === 'bigint' ? n : BigInt(n);
      let dd = d === undefined || d === null ? 1n : (typeof d === 'bigint' ? d : BigInt(d));
      if (dd === 0n) throw new Error('有理数分母不能为 0');
      if (dd < 0n) { nn = -nn; dd = -dd; }
      const g = bigGcd(nn, dd);
      this.n = nn / g;
      this.d = dd / g;
      Object.freeze(this);
    }
    static int(n) { return new Q(typeof n === 'bigint' ? n : BigInt(n)); }
    static fromDecimal(str) {
      let s = String(str).trim();
      if (s === '') throw new Error('数值为空');
      let sign = 1n;
      if (s.charAt(0) === '+') s = s.slice(1);
      else if (s.charAt(0) === '-') { sign = -1n; s = s.slice(1); }
      let exp = 0;
      const em = s.match(/[eE]([+-]?\d+)$/);
      if (em) { exp = parseInt(em[1], 10); s = s.slice(0, em.index); }
      const dot = s.indexOf('.');
      const intPart = (dot === -1 ? s : s.slice(0, dot)) || '0';
      const fracPart = dot === -1 ? '' : s.slice(dot + 1);
      if (!/^\d+$/.test(intPart) || !/^\d*$/.test(fracPart)) {
        throw new Error('无法解析的数值：' + str);
      }
      const digits = BigInt(intPart + fracPart || '0');
      const scale = fracPart.length - exp; // 分母 10^scale（可为负）
      if (scale >= 0) return new Q(sign * digits, 10n ** BigInt(scale));
      return new Q(sign * digits * (10n ** BigInt(-scale)), 1n);
    }
    add(o) { return new Q(this.n * o.d + o.n * this.d, this.d * o.d); }
    sub(o) { return new Q(this.n * o.d - o.n * this.d, this.d * o.d); }
    mul(o) { return new Q(this.n * o.n, this.d * o.d); }
    div(o) {
      if (o.isZero()) throw new Error('有理数除法除数为 0');
      return new Q(this.n * o.d, this.d * o.n);
    }
    neg() { return new Q(-this.n, this.d); }
    abs() { return this.n < 0n ? new Q(-this.n, this.d) : this; }
    cmp(o) {
      const a = this.n * o.d, b = o.n * this.d;
      return a < b ? -1 : (a > b ? 1 : 0);
    }
    eq(o) { return this.n === o.n && this.d === o.d; }
    isZero() { return this.n === 0n; }
    isPositive() { return this.n > 0n; }
    isNegative() { return this.n < 0n; }
    toNumber() { return Number(this.n) / Number(this.d); }
    /** 精确四舍五入到 maxDigits 位小数（仅用于展示） */
    toDecimal(maxDigits) {
      const k = maxDigits === undefined ? 6 : maxDigits;
      const neg = this.n < 0n;
      const num = neg ? -this.n : this.n;
      const scale = 10n ** BigInt(k);
      const scaled = num * scale;
      let rounded = scaled / this.d;
      const rem = scaled % this.d;
      if (rem * 2n >= this.d) rounded += 1n;
      const intPart = rounded / scale;
      let frac = (rounded % scale).toString().padStart(k, '0');
      let out = intPart.toString() + '.' + frac;
      out = out.replace(/0+$/, '').replace(/\.$/, '');
      if (out === '0') return '0';
      return (neg ? '-' : '') + out;
    }
    toString() { return this.d === 1n ? this.n.toString() : this.n.toString() + '/' + this.d.toString(); }
  }
  const QZERO = new Q(0n);
  const QONE = new Q(1n);
  Q.ZERO = QZERO; Q.ONE = QONE;

  /** 把 Q 向量化为“最小正整数（或带符号原始整数）”：先通分再除最大公约数 */
  function primitiveIntegerVector(vec) {
    let lcm = 1n;
    for (const q of vec) {
      const g = bigGcd(lcm, q.d);
      lcm = (lcm * q.d) / g;
    }
    const scaled = vec.map(q => q.n * (lcm / q.d));
    let g = 0n;
    for (const v of scaled) g = bigGcd(g, v);
    const big = scaled.map(v => (g === 0n ? v : v / g));
    const nums = big.map(b => Number(b));
    const qs = big.map(b => Q.int(b));
    return { big, nums, qs };
  }

  /* ============================================================
   * 2. 课堂常用原子量（以十进制字符串给出，进入 Q 后全程精确）
   * ============================================================ */

  const ATOMIC_MASS_DECIMAL = {
    H: '1.008', He: '4.0026', Li: '6.94', Be: '9.0122', B: '10.81',
    C: '12.011', N: '14.007', O: '15.999', F: '18.9984', Ne: '20.180',
    Na: '22.990', Mg: '24.305', Al: '26.982', Si: '28.085', P: '30.974',
    S: '32.06', Cl: '35.45', Ar: '39.948', K: '39.098', Ca: '40.078',
    Sc: '44.956', Ti: '47.867', V: '50.942', Cr: '51.996', Mn: '54.938',
    Fe: '55.845', Co: '58.933', Ni: '58.693', Cu: '63.546', Zn: '65.38',
    Ga: '69.723', Ge: '72.630', As: '74.922', Se: '78.971', Br: '79.904',
    Kr: '83.798', Rb: '85.468', Sr: '87.62', Ag: '107.868', Cd: '112.414',
    In: '114.818', Sn: '118.710', Sb: '121.760', Te: '127.60', I: '126.904',
    Xe: '131.293', Cs: '132.905', Ba: '137.327', La: '138.905', Pt: '195.084',
    Au: '196.967', Hg: '200.592', Pb: '207.2', Bi: '208.980', U: '238.029'
  };
  const ATOMIC_MASSES = {};
  const MASS_Q = {};
  for (const [el, s] of Object.entries(ATOMIC_MASS_DECIMAL)) {
    ATOMIC_MASSES[el] = Number(s);
    MASS_Q[el] = Q.fromDecimal(s);
  }

  const ELEMENT_NAMES = {
    H: '氢', He: '氦', Li: '锂', Be: '铍', B: '硼', C: '碳', N: '氮', O: '氧',
    F: '氟', Ne: '氖', Na: '钠', Mg: '镁', Al: '铝', Si: '硅', P: '磷', S: '硫',
    Cl: '氯', Ar: '氩', K: '钾', Ca: '钙', Mn: '锰', Fe: '铁', Co: '钴',
    Ni: '镍', Cu: '铜', Zn: '锌', Ag: '银', Br: '溴', I: '碘', Ba: '钡',
    Pt: '铂', Au: '金', Hg: '汞', Pb: '铅'
  };

  /* ============================================================
   * 3. 化学式解析：括号/方括号/花括号、离子电荷、结晶水
   * ============================================================ */

  const SUPERSCRIPT_MAP = {
    '⁰': '0', '¹': '1', '²': '2', '³': '3', '⁴': '4',
    '⁵': '5', '⁶': '6', '⁷': '7', '⁸': '8', '⁹': '9', '⁺': '+', '⁻': '-'
  };
  const SUBSCRIPT_MAP = {
    '₀': '0', '₁': '1', '₂': '2', '₃': '3', '₄': '4',
    '₅': '5', '₆': '6', '₇': '7', '₈': '8', '₉': '9'
  };
  const CHARGE_KEY = '__charge__';

  /** 统一 Unicode 上下标、空白与 ^\{..\} 电荷写法 */
  function normalizeFormulaInput(input) {
    let t = String(input);
    t = t.replace(/[₀₁₂₃₄₅₆₇₈₉]/g, ch => SUBSCRIPT_MAP[ch] || ch);
    // 注意 ¹²³ 位于 Latin-1 区（U+00B9/B2/B3），不能用 ⁰-⁹ 区间覆盖。
    // 上标在化学式中只表示电荷：把整段上标转成 ^2- 形式，避免与下标数字粘连。
    t = t.replace(/[⁰¹²³⁴⁵⁶⁷⁸⁹⁺⁻]+/g, run => '^' + Array.from(run).map(ch => SUPERSCRIPT_MAP[ch] || ch).join(''));
    t = t.replace(/\s+/g, '');
    t = t.replace(/\^\{([0-9]*)([+-])\}/g, '^$1$2'); // SO4^{2-} -> SO4^2-
    return t;
  }

  function parseChargeToken(digits, signChar) {
    const mag = digits === '' || digits === undefined ? 1 : parseInt(digits, 10);
    return Q.int(signChar === '-' ? -mag : mag);
  }

  function parseChargeText(tok) {
    tok = String(tok).trim();
    let sign = 0, digits = '';
    const last = tok.charAt(tok.length - 1);
    if (last === '+' || last === '-') {
      sign = last === '-' ? -1 : 1;
      digits = tok.slice(0, -1);
    } else if (tok.charAt(0) === '+' || tok.charAt(0) === '-') {
      sign = tok.charAt(0) === '-' ? -1 : 1;
      digits = tok.slice(1);
    } else {
      return /^\d+$/.test(tok) ? Q.ZERO : null;
    }
    if (digits === '') digits = '1';
    if (!/^\d+$/.test(digits)) return null;
    return Q.int(sign * parseInt(digits, 10));
  }

  /** 从规范化字符串末尾剥离电荷，返回 { core, charge } */
  function extractCharge(t) {
    let s = t;
    let charge = Q.ZERO;
    let m;
    // 1) ^2- / ^2+ / ^- / ^+
    m = s.match(/\^([0-9]*)([+-])$/);
    if (m) { charge = parseChargeToken(m[1], m[2]); s = s.slice(0, m.index); return { core: s, charge }; }
    // 2) 括号电荷：SO4(2-)、SO4(2+)、SO4(-)、SO4(+2)、SO4(-2)
    m = s.match(/\(([^()]*[+-][^()]*)\)$/);
    if (m) {
      const parsedCharge = parseChargeText(m[1]);
      if (parsedCharge && !parsedCharge.isZero()) {
        return { core: s.slice(0, m.index), charge: parsedCharge };
      }
    }
    // 3) 末尾裸电荷：Na+、Fe3+、[Fe(CN)6]4-
    //    以及常见的连写 SO42-（= SO4^2-）：数字串贴在元素符号后时，
    //    若数字多于 1 位，末位作为电荷数，其余仍属于最后一个元素的下标。
    m = s.match(/([0-9]*)([+-])$/);
    if (m) {
      const digits = m[1];
      const prevChar = m.index > 0 ? s.charAt(m.index - 1) : '';
      if (/[A-Za-z]/.test(prevChar) && digits.length > 1) {
        charge = parseChargeToken(digits.charAt(digits.length - 1), m[2]);
        s = s.slice(0, m.index) + digits.slice(0, -1);
      } else {
        charge = parseChargeToken(digits, m[2]);
        s = s.slice(0, m.index);
      }
      return { core: s, charge };
    }
    return { core: s, charge };
  }

  class FormulaScanner {
    constructor(s) { this.s = s; this.i = 0; }
    peek() { return this.s.charAt(this.i); }
    eof() { return this.i >= this.s.length; }

    readInteger() {
      let digits = '';
      while (this.i < this.s.length && /[0-9]/.test(this.s.charAt(this.i))) digits += this.s[this.i++];
      return digits === '' ? Q.ONE : Q.int(parseInt(digits, 10));
    }
    readDecimalNumber() {
      const start = this.i;
      let digits = '';
      let dot = false;
      while (this.i < this.s.length && /[0-9]/.test(this.s.charAt(this.i))) { digits += this.s[this.i++]; }
      if (this.s.charAt(this.i) === '.') {
        dot = true; this.i++;
        while (this.i < this.s.length && /[0-9]/.test(this.s.charAt(this.i))) digits += this.s[this.i++];
      }
      if (digits === '' && !dot) return null;
      return Q.fromDecimal(this.s.slice(start, this.i));
    }

    /** 解析一段序列直到遇到右括号或串尾；把计数乘 mult 累加进 counts */
    parseSequence(counts, mult) {
      const s = this.s;
      while (this.i < s.length) {
        const ch = s.charAt(this.i);
        if (ch === ')' || ch === ']' || ch === '}') return;
        if (ch === '·' || ch === '•' || ch === '⋅' || ch === '*' || ch === '.') {
          this.i++; // 结晶水/加合分隔符
          const hydMult = this.readDecimalNumber() || Q.ONE;
          const hydCounts = {};
          this.parseSequence(hydCounts, Q.ONE);
          addCounts(counts, hydCounts, mult.mul(hydMult));
          continue;
        }
        if (ch === '(' || ch === '[' || ch === '{') {
          const open = ch;
          const close = open === '(' ? ')' : (open === '[' ? ']' : '}');
          this.i++;
          const groupCounts = {};
          this.parseSequence(groupCounts, Q.ONE);
          if (s.charAt(this.i) !== close) {
            throw new Error('括号不匹配：缺少 “' + close + '”（位置 ' + (this.i + 1) + '）');
          }
          this.i++;
          const repeat = this.readInteger();
          addCounts(counts, groupCounts, repeat.mul(mult));
          continue;
        }
        if (/[A-Z]/.test(ch)) {
          let el = ch;
          this.i++;
          if (/[a-z]/.test(s.charAt(this.i))) { el += s.charAt(this.i); this.i++; }
          if (!/^[A-Z][a-z]?$/.test(el)) throw new Error('元素符号异常：“' + el + '”');
          const repeat = this.readInteger();
          const add = repeat.mul(mult);
          counts[el] = (counts[el] || QZERO).add(add);
          continue;
        }
        if (/[0-9]/.test(ch)) {
          throw new Error('数字 “' + ch + '” 出现在元素之前：化学式不要自带配平系数，系数由配平生成');
        }
        throw new Error('无法识别的字符 “' + ch + '”（仅支持元素、括号、电荷 ^2-、结晶水 ·5H2O）');
      }
    }
  }

  function addCounts(target, source, mult) {
    for (const [el, q] of Object.entries(source)) {
      target[el] = (target[el] || QZERO).add(q.mul(mult));
    }
  }

  /** 解析化学式 → { raw, core, charge:Q, counts:{'H':Q,...}, elements:[...], unknown:[...] } */
  function parseFormula(input) {
    if (input === null || input === undefined || String(input).trim() === '') {
      throw new Error('化学式为空');
    }
    const raw = String(input).trim();
    const normalized = normalizeFormulaInput(raw);
    const { core, charge } = extractCharge(normalized);
    if (core === '') throw new Error('未能从 “' + raw + '” 中识别出化学式主体');
    const scanner = new FormulaScanner(core);
    const counts = {};
    scanner.parseSequence(counts, QONE);
    if (scanner.i !== core.length) {
      throw new Error('化学式 “' + raw + '” 未完整解析（停在 “' + core.slice(scanner.i) + '”）');
    }
    const elements = Object.keys(counts);
    const unknown = elements.filter(el => !MASS_Q[el]);
    return { raw, normalized: core, charge, counts, elements, unknown };
  }

  function molarMassOf(parsed) {
    let m = Q.ZERO;
    for (const el of parsed.elements) {
      if (!MASS_Q[el]) return null;
      m = m.add(parsed.counts[el].mul(MASS_Q[el]));
    }
    return m;
  }

  function escapeHTML(s) {
    return String(s).replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
  }

  /** 把化学式渲染为带上下标的 HTML（用于卡片与方程） */
  function renderFormulaHTML(input) {
    const raw = String(input);
    const normalized = normalizeFormulaInput(raw);
    const { core, charge } = extractCharge(normalized);
    let html = '';
    const sc = { i: 0 };
    const s = core;
    function readDigits() {
      let d = '';
      while (sc.i < s.length && /[0-9]/.test(s.charAt(sc.i))) d += s.charAt(sc.i++);
      return d;
    }
    while (sc.i < s.length) {
      const ch = s.charAt(sc.i);
      if (ch === '·' || ch === '•' || ch === '⋅') { html += '<span class="hyd-sep" title="结晶水/加合">·</span>'; sc.i++; continue; }
      if (ch === '*') { html += '<span class="hyd-sep">·</span>'; sc.i++; continue; }
      if (ch === '.') {
        // 仅在形如 .5H2O 的结晶水写法时按分隔符渲染
        if (/[0-9]/.test(s.charAt(sc.i + 1) || '') || s.charAt(sc.i + 1) === 'H' || /[A-Z(]/.test(s.charAt(sc.i + 1) || '')) {
          html += '<span class="hyd-sep">·</span>'; sc.i++;
          const num = readDigits();
          if (num) html += '<span class="hyd-coef">' + escapeHTML(num) + '</span>';
          continue;
        }
        html += escapeHTML(ch); sc.i++; continue;
      }
      if (ch === '(' || ch === '[' || ch === '{') { html += '<span class="bracket">' + escapeHTML(ch) + '</span>'; sc.i++; continue; }
      if (ch === ')' || ch === ']' || ch === '}') {
        html += '<span class="bracket">' + escapeHTML(ch) + '</span>'; sc.i++;
        const d = readDigits();
        if (d) html += '<sub>' + escapeHTML(d) + '</sub>';
        continue;
      }
      if (/[A-Z]/.test(ch)) {
        let el = ch; sc.i++;
        if (/[a-z]/.test(s.charAt(sc.i) || '')) { el += s.charAt(sc.i); sc.i++; }
        html += escapeHTML(el);
        const d = readDigits();
        if (d) html += '<sub>' + escapeHTML(d) + '</sub>';
        continue;
      }
      if (/[0-9]/.test(ch)) {
        const d = readDigits(); html += '<span class="hyd-coef">' + escapeHTML(d) + '</span>'; continue;
      }
      html += escapeHTML(ch); sc.i++;
    }
    if (!charge.isZero()) {
      const mag = charge.abs().toNumber();
      const sign = charge.isNegative() ? '−' : '+';
      const num = mag === 1 ? '' : String(mag);
      html += '<sup class="chem-charge">' + num + sign + '</sup>';
    }
    return html;
  }

  /** 把一侧文本按顶层 “+” 拆成物种（推荐在页面上用逐行输入；此函数用于粘贴） */
  function splitSpeciesText(text) {
    const s = String(text || '');
    const parts = [];
    let start = 0;
    for (let i = 0; i < s.length; i++) {
      if (s.charAt(i) === '+') {
        const prev = i > 0 ? s.charAt(i - 1) : '';
        // 规范写法 “A + B”：分隔加号前是空白；电荷加号直接贴在元素/数字/括号/^ 之后
        if (/\s/.test(prev)) {
          parts.push(s.slice(start, i));
          start = i + 1;
        }
      }
    }
    parts.push(s.slice(start));
    return parts.map(p => p.trim()).filter(p => p.length > 0);
  }

  /* ============================================================
   * 4. 线性代数：有理数 RREF、零空间
   * ============================================================ */

  /** 高斯-若尔当消元；coeffCols 指定哪些列是系数列（最后一列可能是右端项） */
  function rrefMatrix(mat, coeffCols) {
    const m = mat.length;
    const width = mat[0] ? mat[0].length : 0;
    const cc = coeffCols === undefined ? width : coeffCols;
    const R = mat.map(row => row.slice());
    let r = 0;
    const pivots = [];
    for (let c = 0; c < cc && r < m; c++) {
      let p = r;
      while (p < m && R[p][c].isZero()) p++;
      if (p === m) continue;
      const tmp = R[r]; R[r] = R[p]; R[p] = tmp;
      const pv = R[r][c];
      for (let j = c; j < width; j++) R[r][j] = R[r][j].div(pv);
      for (let i = 0; i < m; i++) {
        if (i === r || R[i][c].isZero()) continue;
        const f = R[i][c];
        for (let j = c; j < width; j++) R[i][j] = R[i][j].sub(f.mul(R[r][j]));
      }
      pivots.push(c);
      r++;
    }
    return { mat: R, pivots, rank: r };
  }

  /** A c = 0 的零空间基（Q 向量数组） */
  function nullspace(A) {
    if (A.length === 0) return [];
    const n = A[0].length;
    const { mat: R, pivots } = rrefMatrix(A.map(row => row.slice()), n);
    const free = [];
    for (let c = 0; c < n; c++) if (!pivots.includes(c)) free.push(c);
    return free.map(f => {
      const v = Array.from({ length: n }, () => QZERO);
      v[f] = QONE;
      pivots.forEach((pc, i) => { v[pc] = R[i][f].neg(); });
      return v;
    });
  }

  /** 解增广方程组 rows（每行 = 系数 Q[] + 右端 Q） */
  function solveAugmented(rows, n) {
    if (rows.length === 0) {
      return { consistent: true, rank: 0, x: Array.from({ length: n }, () => QZERO), basis: [] };
    }
    const aug = rows.map(r => {
      const coeffs = r.coeffs;
      const out = coeffs.slice();
      while (out.length < n) out.push(QZERO);
      out.push(r.rhs);
      return out;
    });
    const { mat: R, pivots, rank } = rrefMatrix(aug, n);
    const rhsCol = n;
    for (let i = 0; i < R.length; i++) {
      let allZero = true;
      for (let j = 0; j < n; j++) if (!R[i][j].isZero()) { allZero = false; break; }
      if (allZero && !R[i][rhsCol].isZero()) return { consistent: false, rank, x: null, basis: [] };
    }
    const x = Array.from({ length: n }, () => QZERO);
    pivots.forEach((pc, i) => { x[pc] = R[i][rhsCol]; });
    const C = rows.map(r => r.coeffs.slice());
    return { consistent: true, rank, x, basis: nullspace(C) };
  }

  /* ============================================================
   * 5. 配平分析：元素 + 电荷守恒、歧义/方向冲突识别、补充约束
   * ============================================================ */

  const STATUS = {
    PARSE_ERROR: 'parse-error',
    BALANCED: 'balanced',
    AMBIGUOUS: 'ambiguous',
    DIRECTION_CONFLICT: 'direction-conflict',
    UNUSED: 'unused',
    NO_SOLUTION: 'no-solution',
    CONSTRAINT_CONFLICT: 'constraint-conflict',
    OVER_CONSTRAINED: 'over-constrained'
  };

  function buildMatrix(species) {
    const rowKeys = [];
    for (const sp of species) {
      for (const el of Object.keys(sp.parsed.counts)) {
        if (!rowKeys.includes(el)) rowKeys.push(el);
      }
    }
    rowKeys.push(CHARGE_KEY);
    const A = rowKeys.map(k => species.map(sp => {
      const v = k === CHARGE_KEY ? sp.parsed.charge : (sp.parsed.counts[k] || QZERO);
      return sp.side === 'react' ? v : v.neg(); // 产物列带负号：Σ左 − Σ右 = 0
    }));
    return { rowKeys, A };
  }

  function classifyCandidate(vec) {
    const { big, nums, qs } = primitiveIntegerVector(vec);
    const negative = [], zero = [], positive = [];
    big.forEach((b, i) => {
      if (b < 0n) negative.push(i);
      else if (b === 0n) zero.push(i);
      else positive.push(i);
    });
    return { ints: nums, qs, big, negative, zero, positive };
  }

  /**
   * 核心入口。
   * @param {Array<{side:'react'|'prod', raw:string}>} inputs
   * @param {Array} constraints 可选约束：
   *   {type:'ratio', i:number, j:number, ra:number, rb:number}  表示 c_i:c_j = ra:rb
   *   {type:'fixed', i:number, value:number|string}              固定某物种系数值
   */
  function solveBalance(inputs, constraints) {
    constraints = constraints || [];
    const errors = [];
    const species = inputs.map((inp, i) => {
      let parsed = null;
      try { parsed = parseFormula(inp.raw); }
      catch (e) { errors.push({ index: i, side: inp.side, raw: inp.raw, message: e.message }); }
      return {
        uid: 'sp' + i,
        index: i,
        side: inp.side,
        raw: String(inp.raw || '').trim(),
        parsed
      };
    });
    if (errors.length) {
      return { status: STATUS.PARSE_ERROR, errors, species, constraints, rowKeys: [], A: [], rank: 0, nullity: 0, basis: [], coeffInts: null, coeffs: null };
    }

    const n = species.length;
    const { rowKeys, A } = buildMatrix(species);
    const baseBasis = nullspace(A);
    const baseRank = A.length - baseBasis.length; // 行数未必等于秩；用 rref 秩更准
    const rrefInfo = rrefMatrix(A.map(r => r.slice()), n);
    const rank = rrefInfo.rank;

    const result = {
      status: STATUS.AMBIGUOUS,
      species, rowKeys, A, rank,
      nullity: n - rank,
      baseBasis: baseBasis.map(v => primitiveIntegerVector(v).nums),
      basis: [],
      coeffInts: null,
      coeffs: null,
      signedInts: null,
      negative: [], zero: [],
      constraints,
      constraintMessage: null
    };

    const isInhomogeneous = constraints.some(c => c.type === 'fixed');

    if (constraints.length === 0) {
      result.basis = result.baseBasis;
      if (result.nullity === 0) {
        result.status = STATUS.NO_SOLUTION;
        return result;
      }
      if (result.nullity === 1) {
        const cls = classifyCandidate(baseBasis[0]);
        result.signedInts = cls.ints;
        result.negative = cls.negative;
        result.zero = cls.zero;
        if (cls.negative.length > 0) {
          result.status = STATUS.DIRECTION_CONFLICT;
        } else if (cls.zero.length > 0) {
          result.status = STATUS.UNUSED;
        } else {
          result.status = STATUS.BALANCED;
          result.coeffInts = cls.ints;
          result.coeffs = cls.qs;
        }
        return result;
      }
      result.status = STATUS.AMBIGUOUS;
      return result;
    }

    // 带约束：组装方程组
    const rows = A.map(coeffs => ({ coeffs, rhs: QZERO }));
    for (const c of constraints) {
      const coeffs = Array.from({ length: n }, () => QZERO);
      if (c.type === 'ratio') {
        // c_i : c_j = ra : rb  =>  rb*c_i - ra*c_j = 0
        if (c.i < 0 || c.j < 0 || c.i >= n || c.j >= n || c.i === c.j) {
          return { ...result, status: STATUS.CONSTRAINT_CONFLICT, constraintMessage: '配比约束涉及的物种无效或相同' };
        }
        const ra = Q.int(c.ra), rb = Q.int(c.rb);
        if (ra.isZero() || rb.isZero()) {
          return { ...result, status: STATUS.CONSTRAINT_CONFLICT, constraintMessage: '配比的两个数都必须为正整数' };
        }
        coeffs[c.i] = rb; coeffs[c.j] = ra.neg();
        rows.push({ coeffs, rhs: QZERO });
      } else if (c.type === 'fixed') {
        if (c.i < 0 || c.i >= n) {
          return { ...result, status: STATUS.CONSTRAINT_CONFLICT, constraintMessage: '固定系数约束的物种无效' };
        }
        let v;
        try { v = typeof c.value === 'string' ? Q.fromDecimal(c.value) : Q.int(c.value); }
        catch (e) { return { ...result, status: STATUS.CONSTRAINT_CONFLICT, constraintMessage: '固定系数值无效：' + e.message }; }
        if (!v.isPositive()) {
          return { ...result, status: STATUS.CONSTRAINT_CONFLICT, constraintMessage: '固定系数必须是正整数' };
        }
        coeffs[c.i] = QONE;
        rows.push({ coeffs, rhs: v });
      } else {
        return { ...result, status: STATUS.CONSTRAINT_CONFLICT, constraintMessage: '未知约束类型' };
      }
    }

    const solved = solveAugmented(rows, n);
    if (!solved.consistent) {
      result.status = STATUS.CONSTRAINT_CONFLICT;
      result.constraintMessage = '约束与元素/电荷守恒方程组矛盾（0 = 非零），请放宽或修改约束';
      result.basis = solved.basis.map(v => primitiveIntegerVector(v).nums);
      return result;
    }

    const cbasis = solved.basis;
    result.basis = cbasis.map(v => primitiveIntegerVector(v).nums);
    result.constrainedNullity = cbasis.length;

    if (isInhomogeneous) {
      if (cbasis.length === 0 && solved.x) {
        const cls = classifyCandidate(solved.x);
        if (cls.negative.length || cls.zero.length) {
          result.status = cls.negative.length ? STATUS.DIRECTION_CONFLICT : STATUS.UNUSED;
          result.signedInts = cls.ints; result.negative = cls.negative; result.zero = cls.zero;
        } else {
          result.status = STATUS.BALANCED;
          result.coeffInts = cls.ints; result.coeffs = cls.qs;
        }
      } else {
        result.status = STATUS.AMBIGUOUS;
        result.constraintMessage = '约束后仍有 ' + cbasis.length + ' 个自由维度，约束还不够独立';
      }
      return result;
    }

    // 纯齐次配比约束
    if (cbasis.length === 0) {
      result.status = STATUS.OVER_CONSTRAINED;
      result.constraintMessage = '约束过强：守恒方程与配比约束只剩零解（系数必须全为正）';
      return result;
    }
    if (cbasis.length === 1) {
      const cls = classifyCandidate(cbasis[0]);
      result.signedInts = cls.ints;
      result.negative = cls.negative;
      result.zero = cls.zero;
      if (cls.negative.length > 0) result.status = STATUS.DIRECTION_CONFLICT;
      else if (cls.zero.length > 0) result.status = STATUS.UNUSED;
      else { result.status = STATUS.BALANCED; result.coeffInts = cls.ints; result.coeffs = cls.qs; }
      return result;
    }
    result.status = STATUS.AMBIGUOUS;
    result.constraintMessage = '当前约束后仍有 ' + cbasis.length + ' 个独立解，需要继续补充约束';
    return result;
  }

  function analyze(inputs) { return solveBalance(inputs, []); }
  function applyConstraints(analysis, constraints) {
    return solveBalance(analysis.species.map(sp => ({ side: sp.side, raw: sp.raw })), constraints);
  }

  /** 由平衡结果构造模拟计划（系数对齐 species） */
  function makePlan(res) {
    if (!res || res.status !== STATUS.BALANCED || !res.coeffs) return null;
    const pick = sp => ({
      uid: sp.uid, index: sp.index, side: sp.side, raw: sp.raw,
      parsed: sp.parsed, molarMass: molarMassOf(sp.parsed),
      coeff: res.coeffs[sp.index], coeffInt: res.coeffInts[sp.index]
    });
    return {
      reactants: res.species.filter(sp => sp.side === 'react').map(pick),
      products: res.species.filter(sp => sp.side === 'prod').map(pick)
    };
  }

  /* ============================================================
   * 6. 单位换算（物质的量 mol / mmol / μmol；质量 g / mg / kg）
   * ============================================================ */

  const UNIT_DEFS = {
    mol: { kind: 'amount', factor: QONE, label: 'mol' },
    mmol: { kind: 'amount', factor: Q.fromDecimal('0.001'), label: 'mmol' },
    umol: { kind: 'amount', factor: Q.fromDecimal('0.000001'), label: 'μmol' },
    g: { kind: 'mass', gramFactor: QONE, label: 'g' },
    mg: { kind: 'mass', gramFactor: Q.fromDecimal('0.001'), label: 'mg' },
    kg: { kind: 'mass', gramFactor: Q.int(1000), label: 'kg' }
  };
  const UNIT_OPTIONS = Object.entries(UNIT_DEFS).map(([value, d]) => ({ value, label: d.label, kind: d.kind }));

  /** 把带单位的输入换算成 mol；质量单位需要摩尔质量 Q（g/mol） */
  function quantityToMoles(valueText, unit, molarMass) {
    const v = Q.fromDecimal(valueText);
    const def = UNIT_DEFS[unit];
    if (!def) throw new Error('未知单位：' + unit);
    if (def.kind === 'amount') return v.mul(def.factor);
    if (!molarMass) throw new Error('该物种缺少原子量数据，无法把质量换算为物质的量');
    return v.mul(def.gramFactor).div(molarMass);
  }

  /** 把 mol 换算到目标单位 */
  function molesToUnit(mol, unit, molarMass) {
    const def = UNIT_DEFS[unit];
    if (!def) throw new Error('未知单位：' + unit);
    if (def.kind === 'amount') return mol.div(def.factor);
    if (!molarMass) throw new Error('该物种缺少原子量数据，无法换算质量');
    return mol.mul(molarMass).div(def.gramFactor); // mol*M = g；再除以每单位克数
  }

  function convertQuantity(valueText, fromUnit, toUnit, molarMass) {
    return molesToUnit(quantityToMoles(valueText, fromUnit, molarMass), toUnit, molarMass);
  }

  function formatQ(q, digits) {
    if (q === null || q === undefined) return '–';
    return q.toDecimal(digits === undefined ? 6 : digits);
  }

  /* ============================================================
   * 7. 分批加料反应模拟（快照栈 / 撤销 / 守恒台账）
   * ============================================================ */

  class ReactionSim {
    /** plan = makePlan(balancedResult) */
    constructor(plan) {
      this.plan = plan;
      this.reset();
    }
    reset() {
      this.remaining = new Map();   // uid -> Q mol（未反应剩余）
      this.productAmount = new Map(); // uid -> Q mol（生成物累计）
      this.supplied = new Map();   // uid -> Q mol（起始+各批累计供应）
      for (const r of this.plan.reactants) {
        this.remaining.set(r.uid, QZERO);
        this.supplied.set(r.uid, QZERO);
      }
      for (const p of this.plan.products) this.productAmount.set(p.uid, QZERO);
      this.batches = [];   // {seq, deltas:{uid:Q}, step}
      this.history = [];   // 每批加料前的快照 {remaining:Map, products:Map}
      this.lastStep = null;
      this.initialLoaded = false;
    }

    _snapshot() {
      return { remaining: new Map(this.remaining), products: new Map(this.productAmount) };
    }

    /** 在“当前可用库存”上按配平系数把反应推进到完全（限量试剂决定反应程度） */
    _runStep(available, meta) {
      let xi = null; // 反应进度（以配平系数为单位）
      for (const r of this.plan.reactants) {
        const ratio = available[r.uid].div(r.coeff);
        if (xi === null || ratio.cmp(xi) < 0) xi = ratio;
      }
      if (xi === null) xi = QZERO;
      const consumed = {}, produced = {}, limiting = [];
      for (const r of this.plan.reactants) {
        const use = r.coeff.mul(xi);
        consumed[r.uid] = use;
        this.remaining.set(r.uid, available[r.uid].sub(use));
        if (available[r.uid].div(r.coeff).eq(xi)) limiting.push(r.uid);
      }
      for (const p of this.plan.products) {
        const add = p.coeff.mul(xi);
        produced[p.uid] = add;
        this.productAmount.set(p.uid, this.productAmount.get(p.uid).add(add));
      }
      const step = { meta, xi, consumed, produced, limiting };
      this.lastStep = step;
      return step;
    }

    /** 载入卡面起始量（mol 映射），并完成首次反应；会清空历史批次 */
    loadInitial(amountsMol) {
      this.reset();
      const available = {};
      for (const r of this.plan.reactants) {
        const a = amountsMol[r.uid] || QZERO;
        if (a.isNegative()) throw new Error('起始量不能为负');
        this.supplied.set(r.uid, a);
        available[r.uid] = a;
      }
      this._runStep(available, { kind: 'initial', seq: 0 });
      this.initialLoaded = true;
      return this.lastStep;
    }

    /**
     * 加入一批试剂：deltasMol 只含本批“新增”的 mol 数。
     * 可用量 = 此前剩余 + 新增；已消耗物质与既有生成物不重算。
     */
    addBatch(deltasMol) {
      if (!this.initialLoaded) throw new Error('请先载入起始量');
      const deltas = {};
      for (const r of this.plan.reactants) {
        const d = deltasMol[r.uid] || QZERO;
        if (d.isNegative()) throw new Error('加料量不能为负');
        deltas[r.uid] = d;
      }
      this.history.push(this._snapshot());
      const available = {};
      for (const r of this.plan.reactants) {
        const d = deltas[r.uid];
        this.supplied.set(r.uid, this.supplied.get(r.uid).add(d));
        available[r.uid] = this.remaining.get(r.uid).add(d);
      }
      const seq = this.batches.length + 1;
      const step = this._runStep(available, { kind: 'batch', seq });
      const batch = { seq, deltas, step };
      this.batches.push(batch);
      return batch;
    }

    /** 撤销最近一次加料：恢复该批之前的剩余与生成物，并回滚累计供应 */
    undoLast() {
      if (this.history.length === 0) return null;
      const snap = this.history.pop();
      const batch = this.batches.pop();
      this.remaining = new Map(snap.remaining);
      this.productAmount = new Map(snap.products);
      for (const [uid, d] of Object.entries(batch.deltas)) {
        this.supplied.set(uid, this.supplied.get(uid).sub(d));
      }
      this.lastStep = this.batches.length ? this.batches[this.batches.length - 1].step : null;
      return batch;
    }

    /** 守恒台账：每个元素/电荷/质量维度的 供应 vs 当前库存 */
    conservationRows() {
      const allSpecies = this.plan.reactants.concat(this.plan.products);
      const keys = [];
      for (const sp of allSpecies) {
        for (const el of sp.parsed.elements) if (!keys.includes(el)) keys.push(el);
      }
      const dims = keys.map(k => ({ key: k, label: (ELEMENT_NAMES[k] || k) + ' ' + k, unit: 'mol 原子', get: p => p.parsed.counts[k] || QZERO }));
      dims.push({ key: CHARGE_KEY, label: '电荷', unit: 'mol 电荷', get: p => p.parsed.charge });
      dims.push({ key: '__mass__', label: '总质量', unit: 'g', get: p => p.molarMass || QZERO });

      return dims.map(dim => {
        let supplied = QZERO;
        for (const r of this.plan.reactants) supplied = supplied.add(this.supplied.get(r.uid).mul(dim.get(r)));
        let current = QZERO;
        for (const r of this.plan.reactants) current = current.add(this.remaining.get(r.uid).mul(dim.get(r)));
        for (const p of this.plan.products) current = current.add(this.productAmount.get(p.uid).mul(dim.get(p)));
        const diff = supplied.sub(current);
        return { key: dim.key, label: dim.label, unit: dim.unit, supplied, current, diff, ok: diff.isZero() };
      });
    }

    allConserved() { return this.conservationRows().every(r => r.ok); }
  }

  /* ============================================================
   * 8. 内置课堂示例（水合物 / 离子方程 + 两次加料 / 歧义 / 方向冲突）
   * ============================================================ */

  const EXAMPLES = [
    {
      id: 'hydrate',
      badge: '结晶水 · 两次加料',
      title: '示例一：碳酸钠 + 二水合氯化钙 合成碳酸钙',
      brief: 'CaCl₂·2H₂O 的结晶水进入元素台账；第一批两种试剂各加一点，第二批只补二水合氯化钙，观察先前剩余的碳酸钠被继续消耗。',
      reactants: ['Na2CO3', 'CaCl2·2H2O'],
      products: ['CaCO3', 'NaCl', 'H2O'],
      initial: {
        'Na2CO3': { amount: '0.010', unit: 'mol' },
        'CaCl2·2H2O': { amount: '0.008', unit: 'mol' }
      },
      batches: [
        { 'Na2CO3': { amount: '0.005', unit: 'mol' }, 'CaCl2·2H2O': { amount: '0.004', unit: 'mol' } },
        { 'CaCl2·2H2O': { amount: '0.006', unit: 'mol' } }
      ]
    },
    {
      id: 'ionic',
      badge: '离子方程 · 单位换算',
      title: '示例二：银离子 + 氯离子 沉淀氯化银（克↔毫摩尔）',
      brief: '试剂卡用克录入、内部按摩尔质量换算为 mol；初始与两批加料混合使用 g 与 mmol 口径，卡片同时显示 mol 与 g。',
      reactants: ['Ag+', 'Cl-'],
      products: ['AgCl'],
      initial: {
        'Ag+': { amount: '2.15736', unit: 'g' },
        'Cl-': { amount: '0.53175', unit: 'g' }
      },
      batches: [
        { 'Ag+': { amount: '1.07868', unit: 'g' }, 'Cl-': { amount: '0.17725', unit: 'g' } },
        { 'Cl-': { amount: '0.53175', unit: 'g' } }
      ]
    },
    {
      id: 'ambiguous',
      badge: '配平歧义',
      title: '示例三：碳与氧气同时生成 CO 和 CO₂（多个独立解）',
      brief: '四种物种只有 C、O 两个元素守恒行，解空间为二维；页面不会擅自挑选，而是给出基解并要求补充 CO:CO₂ 配比约束。',
      reactants: ['C', 'O2'],
      products: ['CO', 'CO2'],
      suggestedConstraint: { type: 'ratio', a: 'CO', b: 'CO2', ra: 1, rb: 1 }
    },
    {
      id: 'direction',
      badge: '方向分组冲突',
      title: '示例四：把水误放在反应物侧（H₂ + H₂O → O₂）',
      brief: '唯一守恒关系给出的系数有正有负：H₂ 在该方向中实际应位于产物侧；页面解释是哪一组物种无法按当前方向组成反应，并可一键交换分组。',
      reactants: ['H2', 'H2O'],
      products: ['O2']
    },
    {
      id: 'simple',
      badge: '基础样例',
      title: '示例五：氢气燃烧生成水（与公开样例数值一致）',
      brief: 'H₂ 3 mol、O₂ 1 mol 载入后 O₂ 为限量试剂，剩余 H₂ 恰为 1 mol，与 fixtures/sample.json 的参考值一致。',
      reactants: ['H2', 'O2'],
      products: ['H2O'],
      initial: { 'H2': { amount: '3', unit: 'mol' }, 'O2': { amount: '1', unit: 'mol' } },
      batches: [
        { 'H2': { amount: '1', unit: 'mol' } }
      ]
    }
  ];

  return {
    Q, QZERO, QONE, primitiveIntegerVector,
    ATOMIC_MASS_DECIMAL, ATOMIC_MASSES, MASS_Q, ELEMENT_NAMES,
    normalizeFormulaInput, parseFormula, molarMassOf, renderFormulaHTML,
    splitSpeciesText, escapeHTML,
    rrefMatrix, nullspace, solveAugmented,
    STATUS, solveBalance, analyze, applyConstraints, makePlan, buildMatrix,
    UNIT_DEFS, UNIT_OPTIONS, quantityToMoles, molesToUnit, convertQuantity, formatQ,
    ReactionSim, EXAMPLES, CHARGE_KEY
  };
});
