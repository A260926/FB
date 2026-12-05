// 精确有理数的教学显示格式化（分数为主，近似小数为辅）。
import { Rat } from './rat.mjs';

const SUBSCRIPTS = ['₀', '₁', '₂', '₃', '₄', '₅', '₆', '₇', '₈', '₉'];

/** 0-based 下标转 Unicode 下标，例如 subscript(0) = '₀'，subscript(12) = '₁₂'。 */
export function subscript(i) {
  return String(i).split('').map((d) => SUBSCRIPTS[Number(d)] ?? d).join('');
}

/** Rat 向量 → `(1/2, 1/2)`。 */
export function formatVec(v) {
  return '(' + v.map((x) => (x instanceof Rat ? x.toString() : Rat.of(x).toString())).join(', ') + ')';
}

/** Rat 区间 → `[2/5, 1]`；端点相等时返回 `= 1/2` 形式由调用方决定。 */
export function formatInterval(lo, hi) {
  return `[${lo.toString()}, ${hi.toString()}]`;
}

function termText(coeff, label) {
  if (coeff.isZero()) return null;
  const c = coeff.toString();
  if (c === '1') return label;
  if (c === '-1') return `-${label}`;
  return `${c}·${label}`;
}

/**
 * 线性式格式化：coeff[k] 对应 labels[k]，渲染为
 * `3·p₁ - 2·p₂`（自动省略零项、处理 ±1 系数）。
 */
export function formatExpr(coeff, labels, opts = {}) {
  const terms = [];
  coeff.forEach((c, k) => {
    const t = termText(c, labels[k] ?? `x${k + 1}`);
    if (t) terms.push(t);
  });
  let body;
  if (terms.length === 0) body = '0';
  else {
    body = terms
      .map((t, idx) => {
        if (idx === 0) return t.startsWith('-') ? `-${t.slice(1)}` : t;
        return t.startsWith('-') ? ` - ${t.slice(1)}` : ` + ${t}`;
      })
      .join('');
  }
  if (opts.prefix) return `${opts.prefix}${body}`;
  if (opts.rhs !== undefined) return `${body} = ${opts.rhs instanceof Rat ? opts.rhs.toString() : opts.rhs}`;
  return body;
}

/** 分数 + 近似小数的友好文本，如 `1/2（≈0.5）`；整数只显示整数。 */
export function formatRatWithApprox(r) {
  const s = r.toString();
  if (r.isInteger()) return s;
  return `${s}（≈${r.toApprox(4)}）`;
}

/** 时间戳 → HH:MM:SS。 */
export function formatTime(ts) {
  const d = new Date(ts);
  const p = (x) => String(x).padStart(2, '0');
  return `${p(d.getHours())}:${p(d.getMinutes())}:${p(d.getSeconds())}`;
}

/** 时间戳 → MM-DD HH:MM。 */
export function formatDateTime(ts) {
  const d = new Date(ts);
  const p = (x) => String(x).padStart(2, '0');
  return `${p(d.getMonth() + 1)}-${p(d.getDate())} ${p(d.getHours())}:${p(d.getMinutes())}`;
}
