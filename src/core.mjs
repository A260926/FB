// 离线多资源加权主导份额 max-min 分配器。
// 一个租户只有一个单位数 x_i，对所有资源按 x_i * d_ir 同比例消耗。
// 主导份额 s_i = x_i * max_r(d_ir / C_r) / w_i，
// 目标是把全部 s_i 排序后的向量做字典序最大化（带 min/max 上下界）。

const EPS_ABS = 1e-9;
const EPS_REL = 1e-9;
const MAX_TENANTS = 8;
const MAX_RESOURCES = 4;

function isFiniteNumber(v) {
  return typeof v === 'number' && Number.isFinite(v);
}

function isPlainObject(v) {
  return v !== null && typeof v === 'object' && !Array.isArray(v);
}

// 绝对 1e-9 + 相对 1e-9 的比较尺度。
function tolerance(a, b) {
  return EPS_ABS + EPS_REL * Math.max(Math.abs(a), Math.abs(b));
}

// a < b / a == b / a > b，返回 -1 / 0 / 1。
function cmp(a, b) {
  const diff = a - b;
  if (Math.abs(diff) <= tolerance(a, b)) return 0;
  return diff < 0 ? -1 : 1;
}

function closeTo(a, b) {
  return cmp(a, b) === 0;
}

function failure(status, errors) {
  return {
    status,
    allocations: null,
    used: null,
    dominantShares: null,
    explanations: [],
    errors: [...errors],
  };
}

function validate(input) {
  const errors = [];
  if (!isPlainObject(input)) {
    errors.push('输入必须是对象');
    return null;
  }
  if (!isPlainObject(input.capacities)) {
    errors.push('capacities 必须是对象');
    return null;
  }
  const resources = Object.keys(input.capacities);
  if (resources.length < 1 || resources.length > MAX_RESOURCES) {
    errors.push(`资源种类必须在 1 到 ${MAX_RESOURCES} 之间`);
  }
  const capacities = Object.create(null);
  for (const r of resources) {
    const c = input.capacities[r];
    if (!isFiniteNumber(c) || cmp(c, 0) <= 0) {
      errors.push(`资源 ${r} 的容量必须是严格为正的有限数`);
    } else {
      capacities[r] = c;
    }
  }
  if (!Array.isArray(input.tenants)) {
    errors.push('tenants 必须是数组');
    return null;
  }
  if (input.tenants.length < 1 || input.tenants.length > MAX_TENANTS) {
    errors.push(`租户数量必须在 1 到 ${MAX_TENANTS} 之间`);
  }
  const seenIds = new Set();
  const tenants = [];
  input.tenants.forEach((raw, idx) => {
    const label = `第 ${idx + 1} 个租户`;
    if (!isPlainObject(raw)) {
      errors.push(`${label} 必须是对象`);
      return;
    }
    if (typeof raw.id !== 'string' || raw.id.length === 0) {
      errors.push(`${label} 的 id 必须是非空字符串`);
    } else if (seenIds.has(raw.id)) {
      errors.push(`租户 id 重复: ${raw.id}`);
    } else {
      seenIds.add(raw.id);
    }
    if (!isPlainObject(raw.demand)) {
      errors.push(`${label} 的 demand 必须是对象`);
      return;
    }
    const demandKeys = Object.keys(raw.demand);
    const missing = resources.filter((r) => !Object.prototype.hasOwnProperty.call(raw.demand, r));
    const extra = demandKeys.filter((k) => !resources.includes(k));
    if (missing.length || extra.length) {
      if (missing.length) errors.push(`${label} 的 demand 缺少资源键: ${missing.join(', ')}`);
      if (extra.length) errors.push(`${label} 的 demand 含未知资源键: ${extra.join(', ')}`);
      return;
    }
    const demand = Object.create(null);
    let positiveCount = 0;
    for (const r of resources) {
      const d = raw.demand[r];
      if (!isFiniteNumber(d) || cmp(d, 0) < 0) {
        errors.push(`${label} 对资源 ${r} 的需求必须是非负有限数`);
        return;
      }
      demand[r] = d;
      if (cmp(d, 0) > 0) positiveCount += 1;
    }
    if (positiveCount === 0) {
      errors.push(`${label} 的需求至少要有一项严格大于 0`);
      return;
    }
    if (!isFiniteNumber(raw.weight) || cmp(raw.weight, 0) <= 0) {
      errors.push(`${label} 的 weight 必须是严格为正的有限数`);
      return;
    }
    if (!isFiniteNumber(raw.minUnits) || cmp(raw.minUnits, 0) < 0) {
      errors.push(`${label} 的 minUnits 必须是非负有限数`);
      return;
    }
    if (!isFiniteNumber(raw.maxUnits)) {
      errors.push(`${label} 的 maxUnits 必须是有限数`);
      return;
    }
    if (cmp(raw.minUnits, raw.maxUnits) > 0) {
      errors.push(`${label} 的 minUnits 不能大于 maxUnits`);
      return;
    }
    tenants.push({
      id: raw.id,
      demand,
      weight: raw.weight,
      minUnits: raw.minUnits,
      maxUnits: raw.maxUnits,
    });
  });
  if (errors.length) return null;
  return { resources, capacities, tenants };
}

export function allocateFairly(rawInput) {
  const errors = [];
  const model = validate(rawInput, errors);
  if (!model) {
    return failure('invalid', errors.length ? errors : ['输入不合法']);
  }
  const { resources, capacities, tenants } = model;
  const R = resources.length;
  const n = tenants.length;
  const cap = resources.map((r) => capacities[r]);
  const d = tenants.map((t) => resources.map((r) => t.demand[r]));
  const w = tenants.map((t) => t.weight);
  const lo = tenants.map((t) => t.minUnits);
  const hi = tenants.map((t) => t.maxUnits);

  // 主导系数 a_i = max_r d_ir / C_r，需求至少一项为正，故 a_i > 0。
  const a = tenants.map((t, i) => {
    let m = 0;
    for (let k = 0; k < R; k += 1) m = Math.max(m, d[i][k] / cap[k]);
    return m;
  });

  // 保底可行性：保底本身不可行直接 infeasible，不做任何比例削减。
  const minUsed = new Array(R).fill(0);
  for (let i = 0; i < n; i += 1) {
    for (let k = 0; k < R; k += 1) minUsed[k] += lo[i] * d[i][k];
  }
  for (let k = 0; k < R; k += 1) {
    if (cmp(minUsed[k], cap[k]) > 0) {
      return failure('infeasible', [
        `保底方案在资源 ${resources[k]} 上总消耗 ${minUsed[k]} 超过容量 ${cap[k]}`,
      ]);
    }
  }

  const x = lo.slice();
  const frozen = new Array(n).fill(false);
  // 每个租户被冻结的原因：是否触达 maxUnits，以及哪些在用资源同时饱和。
  const hitMax = new Array(n).fill(false);
  const hitResources = Array.from({ length: n }, () => new Set());

  const share = (i) => (x[i] * a[i]) / w[i];
  const remaining = () => {
    const rem = cap.slice();
    for (let k = 0; k < R; k += 1) {
      for (let i = 0; i < n; i += 1) rem[k] -= x[i] * d[i][k];
    }
    return rem;
  };

  // 多轮水位增长：每轮让当前最低主导份额的一批租户齐步抬升，
  // 遇到租户上限或某资源饱和就冻结受约束的租户，其余租户继续下一轮。
  let iterations = 0;
  const iterationLimit = n * (R + 2) + 4;
  while (iterations < iterationLimit) {
    iterations += 1;
    const unfrozen = [];
    for (let i = 0; i < n; i += 1) if (!frozen[i]) unfrozen.push(i);
    if (unfrozen.length === 0) break;

    let level = Infinity;
    for (const i of unfrozen) level = Math.min(level, share(i));
    // 与最低水位同高的租户参与本轮齐步增长；保底更高的租户暂时原地等待，
    // 等水位追上来再加入（保底导致的先后水位）。
    const growing = unfrozen.filter((i) => closeTo(share(i), level));
    const held = unfrozen.filter((i) => !closeTo(share(i), level));

    let nextLevel = Infinity;
    let capEvent = false;
    let resourceEvent = false;
    let bindingResource = -1;

    // 租户上限对应的份额水位。
    for (const i of growing) {
      nextLevel = Math.min(nextLevel, (hi[i] * a[i]) / w[i]);
    }
    // 每个资源饱和对应的份额水位（只统计本轮增长租户的消耗斜率）。
    const rem = remaining();
    for (let k = 0; k < R; k += 1) {
      let denom = 0;
      let current = 0;
      for (const i of growing) {
        denom += (w[i] / a[i]) * d[i][k];
        current += x[i] * d[i][k];
      }
      if (cmp(denom, 0) > 0) {
        const resourceLevel = (rem[k] + current) / denom;
        if (resourceLevel < nextLevel) {
          nextLevel = resourceLevel;
          bindingResource = k;
        }
      }
    }
    // 等待中的租户在哪个份额水位加入增长。
    let joinLevel = Infinity;
    for (const i of held) joinLevel = Math.min(joinLevel, share(i));
    nextLevel = Math.min(nextLevel, joinLevel);

    if (!Number.isFinite(nextLevel)) {
      // maxUnits 有限，理论上不会走到这里；防御性兜底，避免死循环。
      for (const i of growing) frozen[i] = true;
      continue;
    }

    for (const i of growing) {
      let target = (nextLevel * w[i]) / a[i];
      if (closeTo(target, hi[i])) target = hi[i];
      if (cmp(target, lo[i]) < 0) target = lo[i];
      x[i] = target;
    }

    const joined = held.some((i) => closeTo(share(i), nextLevel));
    capEvent = growing.some((i) => closeTo(x[i], hi[i]));
    if (bindingResource >= 0) {
      const remAfter = remaining();
      resourceEvent = closeTo(remAfter[bindingResource], 0) || cmp(remAfter[bindingResource], 0) <= 0;
    }
    // 加入事件不冻结任何人，下一轮自然并入增长集合。
    if (joined && !capEvent && !resourceEvent) continue;

    for (const i of growing) {
      let froze = false;
      if (capEvent && closeTo(x[i], hi[i])) {
        hitMax[i] = true;
        froze = true;
      }
      if (resourceEvent && bindingResource >= 0 && cmp(d[i][bindingResource], 0) > 0) {
        // 不使用饱和资源的租户不被冻结。
        hitResources[i].add(bindingResource);
        froze = true;
      }
      if (froze) frozen[i] = true;
    }
  }

  const usedList = new Array(R).fill(0);
  for (let k = 0; k < R; k += 1) {
    for (let i = 0; i < n; i += 1) usedList[k] += x[i] * d[i][k];
  }

  const allocations = Object.create(null);
  const dominantShares = Object.create(null);
  const used = Object.create(null);
  resources.forEach((r, k) => {
    used[r] = usedList[k];
  });

  const explanations = tenants.map((t, i) => {
    const dominantResources = resources.filter((r, k) => closeTo(d[i][k] / cap[k], a[i]) && cmp(d[i][k], 0) > 0);
    // 全局饱和资源：实际消耗贴近容量。租户只被自己在用（d_ir>0）的饱和资源阻挡。
    const globallySaturated = resources.filter((r, k) => cmp(usedList[k], cap[k]) >= 0 || closeTo(usedList[k], cap[k]));
    const saturated = [...new Set([
      ...[...hitResources[i]].map((k) => resources[k]),
      ...globallySaturated.filter((r) => cmp(d[i][resources.indexOf(r)], 0) > 0),
    ])];
    const capped = hitMax[i];
    const guaranteedAbove = cmp(x[i], lo[i]) === 0 && cmp(lo[i], 0) > 0 && !capped && hitResources[i].size === 0;
    let reason;
    if (capped && saturated.length) reason = 'maxUnits-and-resource';
    else if (capped) reason = 'maxUnits';
    else reason = 'resource';

    const parts = [];
    parts.push(
      `租户 ${t.id} 分配 ${trimNumber(x[i])} 个单位，主导份额 s=${trimNumber(share(i))}` +
        `（主导资源: ${dominantResources.join('、')}，权重 ${trimNumber(t.weight)}）。`
    );
    if (capped) {
      parts.push(`它在单位数达到上限 maxUnits=${trimNumber(t.maxUnits)} 后停止增长。`);
    }
    if (saturated.length) {
      parts.push(
        saturated
          .map((r) => {
            const k = resources.indexOf(r);
            return `资源 ${r} 饱和（已用 ${trimNumber(usedList[k])} / 容量 ${trimNumber(cap[k])}），` +
              `而该租户对 ${r} 的单位需求为 ${trimNumber(d[i][k])} > 0，无法再增加`;
          })
          .join('；') + '。'
      );
    }
    if (guaranteedAbove) {
      parts.push(
        `它由保底 minUnits=${trimNumber(lo[i])} 托在当前水位之上，未参与后续水位增长；` +
          '若要继续增加，只能压低主导份额更小的租户，违背字典序 max-min。'
      );
    }
    if (!capped && !saturated.length && !guaranteedAbove) {
      parts.push('未观测到上限或饱和瓶颈（理论上不应出现，请检查输入）。');
    }
    return {
      id: t.id,
      units: x[i],
      dominantShare: share(i),
      dominantResources,
      capped,
      saturatedResources: saturated,
      guaranteedAbove,
      reason,
      message: parts.join(''),
    };
  });

  tenants.forEach((t, i) => {
    allocations[t.id] = x[i];
    dominantShares[t.id] = share(i);
  });

  return {
    status: 'ok',
    allocations,
    used,
    dominantShares,
    explanations,
    errors: [],
  };
}

function trimNumber(v) {
  if (Math.abs(v) < 1e-12) return 0;
  // 展示层面抹掉浮点尾差，比较仍由 cmp 的 1e-9 尺度负责。
  const rounded = Number(v.toPrecision(12));
  return rounded;
}
