/**
 * The two fixed, polynomial planar systems available in the workbench.
 *
 * There is deliberately no expression parser: the UI can only switch between
 * these definitions and vary their parameters / initial conditions.
 */

function saddleNodeEquilibria(mu) {
  if (mu < 0 || !Number.isFinite(mu)) return [];
  const x = Math.sqrt(mu);
  if (x === 0) return [{ x: 0, y: 0, label: '折叠点 x = 0' }];
  return [
    { x, y: 0, label: '右支 x = +√μ' },
    { x: -x, y: 0, label: '左支 x = −√μ' },
  ];
}

function hopfEquilibria() {
  return [{ x: 0, y: 0, label: '原点 O' }];
}

export const SYSTEMS = {
  saddleNode: {
    id: 'saddleNode',
    name: '鞍结系统',
    shortName: 'SN',
    family: '鞍结分岔',
    parameterName: 'μ',
    parameterRange: { min: -2, max: 2, step: 0.001 },
    defaultMu: 1,
    view: { minX: -3.1, maxX: 3.1, minY: -3.1, maxY: 3.1 },
    equations: [
      'x′ = μ − x²',
      'y′ = −y',
    ],
    note: '当 μ 穿过 0 时，两支平衡点在 (0, 0) 合并后消失；平衡分支在 μ = 0 处折返。',
    defaultInitialPoints: [
      { x: 1.55, y: 0.75 },
      { x: -0.55, y: 0.75 },
    ],
    f(x, y, mu) {
      return [mu - x * x, -y];
    },
    jacobian(x, y, mu) {
      return [
        [-2 * x, 0],
        [0, -1],
      ];
    },
    // Jacobian of F = (x′, y′) with respect to (x, y, μ), used by continuation.
    jacobianU(x, y, mu) {
      return [
        [-2 * x, 0, 1],
        [0, -1, 0],
      ];
    },
    equilibria: saddleNodeEquilibria,
    branchCoordinate: 'x',
    referenceCurves(mu) {
      if (mu <= 0) return [];
      const x = Math.sqrt(mu);
      return [
        {
          kind: 'vertical',
          x,
          label: 'x′ = 0',
        },
        {
          kind: 'vertical',
          x: -x,
          label: 'x′ = 0',
        },
      ];
    },
  },

  hopf: {
    id: 'hopf',
    name: 'Hopf 标准型',
    shortName: 'Hopf',
    family: 'Hopf 分岔',
    parameterName: 'μ',
    parameterRange: { min: -2, max: 2, step: 0.001 },
    defaultMu: 0.5,
    view: { minX: -3.1, maxX: 3.1, minY: -3.1, maxY: 3.1 },
    equations: [
      'x′ = μx − y − x(x² + y²)',
      'y′ = x + μy − y(x² + y²)',
    ],
    note: '原点在 μ = 0 处经历超临界 Hopf 分岔：μ < 0 为稳定焦点，μ > 0 为不稳定焦点，并出现半径 √μ 的极限环。',
    defaultInitialPoints: [
      { x: 1.1, y: 0.2 },
      { x: -0.25, y: -0.15 },
    ],
    f(x, y, mu) {
      const r2 = x * x + y * y;
      return [
        mu * x - y - x * r2,
        x + mu * y - y * r2,
      ];
    },
    jacobian(x, y, mu) {
      const r2 = x * x + y * y;
      return [
        [mu - 3 * x * x - y * y, -1 - 2 * x * y],
        [1 - 2 * x * y, mu - x * x - 3 * y * y],
      ];
    },
    jacobianU(x, y, mu) {
      const r2 = x * x + y * y;
      return [
        [mu - 3 * x * x - y * y, -1 - 2 * x * y, x],
        [1 - 2 * x * y, mu - x * x - 3 * y * y, y],
      ];
    },
    equilibria: hopfEquilibria,
    branchCoordinate: 'x',
    referenceCurves(mu) {
      if (mu <= 0) return [];
      return [
        {
          kind: 'circle',
          radius: Math.sqrt(mu),
          label: '极限环 r = √μ',
        },
      ];
    },
  },
};

export const SYSTEM_LIST = [SYSTEMS.saddleNode, SYSTEMS.hopf];

export function getSystem(id) {
  const system = SYSTEMS[id];
  if (!system) throw new Error(`Unknown system: ${id}`);
  return system;
}

export function referenceCurvePoints(system, mu, samples = 180) {
  const curves = system.referenceCurves(mu);
  return curves.map((curve) => {
    if (curve.kind === 'circle') {
      const points = [];
      for (let i = 0; i <= samples; i += 1) {
        const angle = (2 * Math.PI * i) / samples;
        points.push({
          x: curve.radius * Math.cos(angle),
          y: curve.radius * Math.sin(angle),
        });
      }
      return { ...curve, points };
    }
    return { ...curve, points: [] };
  });
}
