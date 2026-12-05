/** 显示格式化 —— 纯函数，不参与物理计算。 */

const MINUS = '−';
const SUBSCRIPT_DIGITS = '₀₁₂₃₄₅₆₇₈₉';

export function formatNumber(value, digits = 3) {
  if (!Number.isFinite(value)) return '—';
  const threshold = 0.5 * 10 ** -digits;
  const rounded = Math.abs(value) < threshold ? 0 : value;
  const text = rounded.toFixed(digits);
  return text.startsWith('-') ? `${MINUS}${text.slice(1)}` : text;
}
export function formatComplex(component, digits = 3) {
  const threshold = 0.5 * 10 ** -digits;
  const reZero = Math.abs(component.re) < threshold;
  const imZero = Math.abs(component.im) < threshold;
  if (reZero && imZero) return formatNumber(0, digits);
  if (imZero) return formatNumber(component.re, digits);
  if (reZero) return `${formatNumber(component.im, digits)}i`;
  const sign = component.im >= 0 ? '+' : MINUS;
  return `${formatNumber(component.re, digits)} ${sign} ${formatNumber(Math.abs(component.im), digits)}i`;
}

export function formatJones(jones, digits = 3) {
  return `(${formatComplex(jones[0], digits)}, ${formatComplex(jones[1], digits)})`;
}

export function formatPercent(ratio, digits = 1) {
  if (!Number.isFinite(ratio)) return '—';
  const text = (ratio * 100).toFixed(digits);
  return text.startsWith('-') ? `${MINUS}${text.slice(1)}%` : `${text}%`;
}

export function formatAngle(angleDeg, digits = 1) {
  if (!Number.isFinite(angleDeg)) return '—';
  let value = angleDeg % 180;
  if (value < 0) value += 180;
  if (Math.abs(value - 180) < 10 ** -digits) value = 0;
  return `${value.toFixed(digits)}°`;
}

export function formatPhase(phaseRad, digits = 0) {
  if (!Number.isFinite(phaseRad)) return '—';
  let deg = (phaseRad / Math.PI) * 180;
  if (Math.abs(deg) < 0.5 * 10 ** -digits) deg = 0;
  return `${deg.toFixed(digits)}°`;
}

/** 把整数转成下标字符，用于 E₀、E₁ 之类的标签。 */
export function subscript(number) {
  return String(number)
    .split('')
    .map((digit) => SUBSCRIPT_DIGITS[Number(digit)] ?? digit)
    .join('');
}
