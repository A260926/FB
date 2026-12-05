/**
 * Stability of a planar equilibrium from the linearisation (Jacobian).
 *
 * A single deterministic band around Re λ = 0 decides whether the state is
 * hyperbolic.  Inside the band the result is always reported as "临界 / 未决"
 * instead of being forced into stable or unstable; no state or colour is
 * carried over from a previous frame, so the verdict cannot flip randomly.
 */

export const DEFAULT_CRITICAL_TOLERANCE = 1e-7;

export const STABILITY_COLORS = Object.freeze({
  stable: '#1f6feb',
  unstable: '#d6336c',
  saddle: '#b7791f',
  critical: '#7048e8',
  undetermined: '#495057',
});

export const STABILITY_LABELS = Object.freeze({
  stable: '稳定',
  unstable: '不稳定',
  saddle: '鞍点',
  critical: '临界 / 未决',
  undetermined: '未决',
});

function finiteEigenvalue(value) {
  return value && Number.isFinite(value.re) && Number.isFinite(value.im);
}

export function classifyEigenvalues(eigenvalues, options = {}) {
  const tolerance = options.criticalTolerance ?? DEFAULT_CRITICAL_TOLERANCE;
  const eigs = Array.isArray(eigenvalues) ? eigenvalues : [];
  if (eigs.length < 2 || !eigs.every(finiteEigenvalue)) {
    return {
      kind: 'undetermined',
      label: STABILITY_LABELS.undetermined,
      shortLabel: '未决',
      color: STABILITY_COLORS.undetermined,
      hyperbolic: false,
      critical: true,
      index: null,
      eigenvalues: eigs,
      tolerance,
      nearestRealPart: null,
      reason: '特征值无法可靠计算',
    };
  }

  const realParts = eigs.map((eigenvalue) => eigenvalue.re);
  const imagParts = eigs.map((eigenvalue) => eigenvalue.im);
  const hasImaginaryPart = eigs.some((eigenvalue) => Math.abs(eigenvalue.im) > tolerance);
  const nearZero = realParts.map((value) => Math.abs(value) <= tolerance);
  const nearestRealPart = Math.min(...realParts.map((value) => Math.abs(value)));
  const positiveCount = realParts.filter((value) => value > tolerance).length;
  const negativeCount = realParts.filter((value) => value < -tolerance).length;

  if (nearZero.some(Boolean)) {
    const allNearZero = nearZero.every(Boolean);
    let detail;
    if (hasImaginaryPart && allNearZero) {
      detail = '纯虚特征值：中心型临界';
    } else if (hasImaginaryPart) {
      detail = '一对复特征值的实部接近零';
    } else {
      detail = '非双曲平衡点：至少一个实特征值接近零';
    }
    return {
      kind: 'critical',
      label: STABILITY_LABELS.critical,
      shortLabel: '临界',
      color: STABILITY_COLORS.critical,
      hyperbolic: false,
      critical: true,
      index: positiveCount,
      eigenvalues: eigs,
      tolerance,
      nearestRealPart,
      reason: detail,
    };
  }

  let kind;
  let label;
  if (positiveCount === 0) {
    kind = 'stable';
    label = hasImaginaryPart ? '稳定焦点' : '稳定结点';
  } else if (negativeCount === 0) {
    kind = 'unstable';
    label = hasImaginaryPart ? '不稳定焦点' : '不稳定结点';
  } else if (positiveCount === 1 && negativeCount === 1) {
    kind = 'saddle';
    label = hasImaginaryPart ? '鞍型（复特征值）' : '鞍点';
  } else {
    return {
      kind: 'undetermined',
      label: STABILITY_LABELS.undetermined,
      shortLabel: '未决',
      color: STABILITY_COLORS.undetermined,
      hyperbolic: false,
      critical: true,
      index: null,
      eigenvalues: eigs,
      tolerance,
      nearestRealPart,
      reason: '特征值符号组合未能分类',
    };
  }

  return {
    kind,
    label,
    shortLabel: STABILITY_LABELS[kind],
    color: STABILITY_COLORS[kind],
    hyperbolic: true,
    critical: false,
    index: positiveCount,
    eigenvalues: eigs,
    tolerance,
    nearestRealPart,
    reason: hasImaginaryPart ? '复共轭特征值' : '实特征值',
  };
}

export function formatEigenvalue(eigenvalue, digits = 6) {
  if (!eigenvalue || !Number.isFinite(eigenvalue.re)) return '—';
  const real = eigenvalue.re.toFixed(digits);
  if (Math.abs(eigenvalue.im) < 10 ** -digits) return real;
  const sign = eigenvalue.im >= 0 ? '+' : '−';
  return `${real} ${sign} ${Math.abs(eigenvalue.im).toFixed(digits)}i`;
}

export function classifyJacobian(jacobian, options = {}) {
  // Kept for callers that have not yet computed eigenvalues.
  // Dynamic import avoidance: the 2×2 formula is inlined here.
  const [[a, b], [c, d]] = jacobian;
  const trace = a + d;
  const det = a * d - b * c;
  const discriminant = trace * trace - 4 * det;
  const eigenvalues = discriminant >= 0
    ? [
        { re: (trace + Math.sqrt(discriminant)) / 2, im: 0 },
        { re: (trace - Math.sqrt(discriminant)) / 2, im: 0 },
      ]
    : [
        { re: trace / 2, im: Math.sqrt(-discriminant) / 2 },
        { re: trace / 2, im: -Math.sqrt(-discriminant) / 2 },
      ];
  return classifyEigenvalues(eigenvalues, options);
}
