/**
 * 二元理想精馏 McCabe-Thiele 计算核心。
 *
 * 模型约定：
 *  - 恒相对挥发度 α，平衡线 y = αx / (1 + (α−1)x)
 *  - 全凝器不计理论级：第一级平衡蒸气的组成等于 xD
 *  - 饱和液体进料（q = 1）：进料线为 x = xF
 *  - 精馏段操作线 y = R x/(R+1) + xD/(R+1)
 *  - 提馏段操作线过进料交点 (xF, yF) 与 (xB, xB)
 *  - 液相组成跨过 xF 后，下一段竖线改用提馏线
 */

export const DEFAULT_PARAMS = Object.freeze({
  alpha: 2.0,
  xF: 0.4,
  xD: 0.9,
  xB: 0.1,
  R: 3.0,
});

export const MAX_STAGES = 600;

export function equilibriumY(alpha, x) {
  return (alpha * x) / (1 + (alpha - 1) * x);
}

export function equilibriumX(alpha, y) {
  return y / (alpha - (alpha - 1) * y);
}

export function validateParams(params) {
  const { alpha, xF, xD, xB, R } = params;
  const errors = [];

  if (!Number.isFinite(alpha) || alpha <= 1) {
    errors.push('相对挥发度 α 必须是大于 1 的有限数（本模型只讨论轻组分富集的理想物系）。');
  }
  if (!Number.isFinite(xF) || !Number.isFinite(xD) || !Number.isFinite(xB)) {
    errors.push('塔顶、进料、塔底组成必须是有限数值。');
  } else {
    if (!(xB > 0 && xB < 1)) {
      errors.push(`塔底组成 xB=${xB} 必须落在开区间 (0, 1) 内。`);
    }
    if (!(xF > 0 && xF < 1)) {
      errors.push(`进料组成 xF=${xF} 必须落在开区间 (0, 1) 内。`);
    }
    if (!(xD > 0 && xD < 1)) {
      errors.push(`塔顶组成 xD=${xD} 必须落在开区间 (0, 1) 内。`);
    }
    if (!(xB < xF)) {
      errors.push(`组成顺序无效：要求 xB < xF，当前 xB=${xB}、xF=${xF}。`);
    }
    if (!(xF < xD)) {
      errors.push(`组成顺序无效：要求 xF < xD，当前 xF=${xF}、xD=${xD}。`);
    }
  }
  if (!Number.isFinite(R) || R <= 0) {
    errors.push('回流比 R 必须是大于 0 的有限数。');
  }

  return { valid: errors.length === 0, errors };
}

/**
 * 给定回流比、进料与产品组成时的最小回流比：
 * 精馏操作线若在 x = xF 处穿过 (xF, y_eq(xF))，对应 R_min。
 * 当 xD 不高于进料平衡蒸气组成时，操作线本来就位于平衡线下方，
 * 不存在“回流比不足”的夹点；此时返回 null，由数值推演直接给结果。
 */
export function minimumReflux(params) {
  const validation = validateParams(params);
  if (!validation.valid) return null;
  const yEq = equilibriumY(params.alpha, params.xF);
  if (!(params.xD > yEq)) return null;
  return (params.xD - yEq) / (yEq - params.xF);
}

/**
 * 用求根公式找操作线与平衡线的交点。
 * 平衡线化为 y(1 + (α−1)x) = αx，与 y = m x + b 联立后得到二次方程。
 * 返回落在 [xLower, xUpper] 内的根；没有实根时返回 null。
 */
function quadraticIntersection(alpha, slope, intercept, xLower, xUpper) {
  const a = slope * (alpha - 1);
  const b = slope + intercept * (alpha - 1) - alpha;
  const c = intercept;
  if (Math.abs(a) < 1e-14) {
    if (Math.abs(b) < 1e-14) return null;
    const x = -c / b;
    return x >= xLower - 1e-12 && x <= xUpper + 1e-12 ? x : null;
  }
  const discriminant = b * b - 4 * a * c;
  if (discriminant < 0) return null;
  const sqrtD = Math.sqrt(discriminant);
  const roots = [(-b - sqrtD) / (2 * a), (-b + sqrtD) / (2 * a)];
  const inside = roots.filter((x) => x >= xLower - 1e-12 && x <= xUpper + 1e-12);
  if (inside.length === 0) return null;
  // 夹点取离进料组成较近（也就是上方最先遇到的）交点
  return inside.sort((p, q) => Math.abs(p - xLower) - Math.abs(q - xLower))[0];
}

export function solve(params, options = {}) {
  const maxStages = options.maxStages ?? MAX_STAGES;
  const validation = validateParams(params);
  if (!validation.valid) {
    return { valid: false, errors: validation.errors, params: { ...params } };
  }

  const { alpha, xF, xD, xB, R } = params;

  const feedY = (R * xF + xD) / (R + 1);
  const rectifying = {
    slope: R / (R + 1),
    intercept: xD / (R + 1),
    at: (x) => (R * x + xD) / (R + 1),
  };
  const stripping = {
    slope: (feedY - xB) / (xF - xB),
    intercept: xB - ((feedY - xB) / (xF - xB)) * xB,
    at: undefined,
  };
  stripping.at = (x) => stripping.slope * x + stripping.intercept;

  const feedEquilibriumY = equilibriumY(alpha, xF);
  const rMin = minimumReflux({ alpha, xF, xD, xB, R });

  // 回流比不足时，精馏操作线与平衡线在 x ≥ xF 处相交，台阶只能无限逼近夹点。
  const pinchByReflux =
    rMin !== null && R <= rMin + 1e-9 * Math.max(1, Math.abs(rMin));

  let pinchPoint = null;
  if (pinchByReflux) {
    const xPinch = quadraticIntersection(
      alpha,
      rectifying.slope,
      rectifying.intercept,
      xF,
      xD,
    );
    if (xPinch !== null) {
      pinchPoint = { x: xPinch, y: rectifying.at(xPinch), section: 'rectifying' };
    }
  }

  const points = [];
  const segments = [];
  let y = xD;
  let switchStage = null;
  let status = null;
  let stallPoint = null;
  let completedX = null;
  // 第一级从塔顶出发，先视为精馏段；若该级液相已低于 xF，本级下降即切换到提馏线。
  let lastSection = 'rectifying';
  let lastX = xD;

  const stopTolerance = pinchByReflux ? 1e-8 : 1e-11;

  for (let stage = 1; stage <= maxStages; stage += 1) {
    const x = equilibriumX(alpha, y);
    const section = x < xF ? 'stripping' : 'rectifying';
    if (section === 'stripping' && lastSection === 'rectifying') {
      switchStage = stage;
    }
    lastSection = section;

    // 液相跨过 xF 后的这一级，水平段仍由上一级的竖直下降决定；
    // 阶梯从 (lastX, y) 水平走到平衡线，再竖直降到当前段的操作线。
    segments.push({
      kind: 'horizontal',
      stage,
      section,
      from: [lastX, y],
      to: [x, y],
    });

    const point = {
      stage,
      x,
      y,
      section,
      yNext: null,
      switched: switchStage === stage,
    };
    points.push(point);

    if (x <= xB) {
      completedX = x;
      status = 'completed';
      break;
    }

    const yNext = section === 'rectifying' ? rectifying.at(x) : stripping.at(x);
    point.yNext = yNext;

    // 竖直下降趋近于 0：台阶在操作线与平衡线的交点附近打转。
    if (y - yNext <= stopTolerance * Math.max(1, Math.abs(y))) {
      stallPoint = { x, y, section, stage };
      status = pinchByReflux ? 'pinch' : 'limit';
      break;
    }

    segments.push({
      kind: 'vertical',
      stage,
      section,
      from: [x, y],
      to: [x, yNext],
    });

    lastX = x;
    y = yNext;
  }

  if (status === null) {
    // 已知存在回流比不足的夹点时，即使数值逼近在绘制上限内还没触发停滞，
    // 也应判定为夹点，而不是把循环上限当作结果。
    status = pinchByReflux ? 'pinch' : 'limit';
  }

  if (status === 'pinch' && pinchPoint === null && stallPoint) {
    pinchPoint = {
      x: stallPoint.x,
      y: stallPoint.y,
      section: stallPoint.section,
    };
  }

  const stageCount = status === 'completed' ? points.length : null;

  if (status === 'completed') {
    const last = points[points.length - 1];
    // 最后一级也补画到操作线，形成完整的阶梯收尾。
    const yEnd = last.section === 'rectifying' ? rectifying.at(last.x) : stripping.at(last.x);
    last.yNext = yEnd;
    segments.push({
      kind: 'finish',
      stage: last.stage,
      section: last.section,
      from: [last.x, last.y],
      to: [last.x, yEnd],
    });
  }

  const termination = buildTermination({
    status,
    alpha,
    xD,
    xF,
    xB,
    R,
    rMin,
    feedEquilibriumY,
    pinchPoint,
    points,
    stageCount,
    maxStages,
    completedX,
  });

  return {
    valid: true,
    params: { ...params },
    alpha,
    xF,
    xD,
    xB,
    R,
    feedPoint: { x: xF, y: feedY },
    feedEquilibriumY,
    rMin,
    pinchByReflux,
    rectifying,
    stripping,
    diagonal: { slope: 1, intercept: 0 },
    points,
    segments,
    switchStage,
    stageCount,
    status,
    termination,
    pinchPoint,
    stallPoint,
    completedX,
  };
}

function buildTermination(info) {
  const {
    status, xD, xF, xB, R, rMin, feedEquilibriumY, pinchPoint,
    points, stageCount, maxStages, completedX,
  } = info;

  if (status === 'completed') {
    const last = points[points.length - 1];
    return {
      code: 'completed',
      title: `推演完成：${stageCount} 个理论级`,
      detail:
        `第 ${stageCount} 级液相组成 x = ${fmt(last.x)} ≤ xB = ${fmt(xB)}。` +
        `全凝器不计理论级；按部分再沸器计，最后一级对应再沸器。`,
    };
  }

  if (status === 'pinch') {
    const at = pinchPoint
      ? `x ≈ ${fmt(pinchPoint.x)}、y ≈ ${fmt(pinchPoint.y)}`
      : '进料点附近';
    const rminText =
      rMin !== null
        ? `当前 R = ${fmt(R, 3)}，最小回流比 R_min = ${fmt(rMin, 3)}。`
        : `当前 R = ${fmt(R, 3)}；进料平衡蒸气组成 y_eq(xF) = ${fmt(feedEquilibriumY, 3)} 高于（或等于）xD。`;
    return {
      code: 'pinch',
      title: '夹点：无法在有限级内达到目标',
      detail:
        `${rminText}操作线与平衡线在 ${at} 相交，台阶只能无限逼近该夹点，` +
        `每级组成不再实质前进。因此不存在有限理论级能达到 xB = ${fmt(xB)}，` +
        `这里不给出板数；需要提高回流比（或改变组成/进料条件）。`,
    };
  }

  return {
    code: 'limit',
    title: `计算上限：${maxStages} 级内未判定完成`,
    detail:
      `在 ${maxStages} 级的绘制上限内仍未到达 xB = ${fmt(xB)}。` +
      `这通常意味着分离要求很苛刻、回流比接近最小回流比，或 α 接近 1，` +
      `理论级数可能远超课堂演示范围。${maxStages} 级是绘制上限，不是理论板数；` +
      `这里不给出板数，请增大回流比或放宽分离要求后重试。`,
  };
}

function fmt(value, digits = 4) {
  if (value === null || value === undefined || !Number.isFinite(value)) return '—';
  return Number(value).toFixed(digits).replace(/0+$/, '').replace(/\.$/, '');
}

/**
 * 取出用于绘制的台阶线段。maxStage 为已展示到第几级（含）。
 * finish 虚线只在已展示完全部台阶且推演完成时出现。
 */
export function visibleSegments(plan, maxStage) {
  if (!plan || !plan.valid) return [];
  return plan.segments.filter((segment) => {
    if (segment.kind === 'finish') {
      return plan.status === 'completed' && maxStage >= plan.points.length;
    }
    return segment.stage <= maxStage;
  });
}

export function summary(plan) {
  if (!plan || !plan.valid) return null;
  return {
    alpha: plan.alpha,
    xF: plan.xF,
    xD: plan.xD,
    xB: plan.xB,
    R: plan.R,
    rMin: plan.rMin,
    status: plan.status,
    stageCount: plan.stageCount,
    switchStage: plan.switchStage,
  };
}
