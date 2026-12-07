// 统一设置中心：四层（default/machine/user/window）分层解析 + live/restart 双快照运行时。
// 本模块是纯函数集合：不执行任何任意代码，schema 与跨键约束只采用 fixtures 中的声明形式；
// 所有导出函数都不修改入参，返回的 state 均为重新构造的对象。

export const LAYERS = ['default', 'machine', 'user', 'window'];

const clone = (value) => structuredClone(value);

function makeError(code, message, extra = {}) {
  return { code, message, ...extra };
}

function jsonTypeName(value) {
  if (value === null) return 'null';
  if (Array.isArray(value)) return 'array';
  return typeof value;
}

// 单值校验：类型（含 nullable）与值域（enum / min / max）。
function checkValue(key, spec, layer, value) {
  const errors = [];
  if (value === null) {
    if (spec.nullable !== true) {
      errors.push(makeError(
        'TYPE_MISMATCH',
        `键 ${key} 在 ${layer} 层写入了 null，但 schema 未声明 nullable，null 不是该键的合法实际值`,
        { layer, key, actual: null },
      ));
    }
    return errors;
  }
  const actualType = jsonTypeName(value);
  if (actualType !== spec.type) {
    errors.push(makeError(
      'TYPE_MISMATCH',
      `键 ${key} 在 ${layer} 层的类型为 ${actualType}，schema 要求 ${spec.type}`,
      { layer, key, expectedType: spec.type, actualType },
    ));
    return errors;
  }
  if (Array.isArray(spec.enum) && !spec.enum.includes(value)) {
    errors.push(makeError(
      'VALUE_DOMAIN',
      `键 ${key} 在 ${layer} 层的值 ${JSON.stringify(value)} 不在允许集合 [${spec.enum.join(', ')}] 内`,
      { layer, key, allowed: clone(spec.enum), actual: value },
    ));
  }
  if (actualType === 'number') {
    if (typeof spec.min === 'number' && value < spec.min) {
      errors.push(makeError(
        'VALUE_DOMAIN',
        `键 ${key} 在 ${layer} 层的值 ${value} 小于 schema 最小值 ${spec.min}`,
        { layer, key, min: spec.min, actual: value },
      ));
    }
    if (typeof spec.max === 'number' && value > spec.max) {
      errors.push(makeError(
        'VALUE_DOMAIN',
        `键 ${key} 在 ${layer} 层的值 ${value} 大于 schema 最大值 ${spec.max}`,
        { layer, key, max: spec.max, actual: value },
      ));
    }
  }
  return errors;
}

// 结构与每层已存值的合法性校验。
function validateInput(input) {
  if (!input || typeof input !== 'object' || Array.isArray(input)) {
    return [makeError('INVALID_REQUEST', '输入必须是包含 schema / layers 的对象')];
  }
  const { schema, layers, constraints } = input;
  const errors = [];
  if (!schema || typeof schema !== 'object' || Array.isArray(schema)) {
    errors.push(makeError('INVALID_REQUEST', '缺少合法的 schema 对象'));
  }
  if (!layers || typeof layers !== 'object' || Array.isArray(layers)) {
    errors.push(makeError('INVALID_REQUEST', '缺少合法的 layers 对象'));
  }
  if (errors.length) return errors;
  if (constraints !== undefined && !Array.isArray(constraints)) {
    errors.push(makeError('INVALID_REQUEST', 'constraints 必须是数组'));
  }
  for (const layer of LAYERS) {
    const bag = layers[layer];
    if (bag === undefined) continue;
    if (typeof bag !== 'object' || Array.isArray(bag)) {
      errors.push(makeError('INVALID_REQUEST', `层 ${layer} 必须是键值对象`, { layer }));
      continue;
    }
    for (const [key, value] of Object.entries(bag)) {
      const spec = schema[key];
      if (!spec) {
        errors.push(makeError('UNKNOWN_KEY', `键 ${key} 不存在于 schema 中`, { layer, key }));
        continue;
      }
      const allowed = Array.isArray(spec.layers) ? spec.layers : [];
      if (!allowed.includes(layer)) {
        errors.push(makeError(
          'LAYER_NOT_ALLOWED',
          `键 ${key} 不允许出现在 ${layer} 层，允许的层为 [${allowed.join(', ')}]`,
          { layer, key, allowedLayers: clone(allowed) },
        ));
        continue;
      }
      errors.push(...checkValue(key, spec, layer, value));
    }
  }
  return errors;
}

function normalizeLayers(layers) {
  const out = {};
  for (const layer of LAYERS) {
    out[layer] = layers && layers[layer] ? clone(layers[layer]) : {};
  }
  return out;
}

function isUnsetMarker(change) {
  return change !== null && typeof change === 'object' && change.unset === true;
}

// 按优先级 window > user > machine > default 选出每个键的获胜层，
// 再按 schema.when 排除当前模式下不适用的键（层值保留，仅移出有效值）。
function resolveLayers(schema, rawLayers) {
  const layers = normalizeLayers(rawLayers);
  const winners = {};
  for (const key of Object.keys(schema)) {
    for (let i = LAYERS.length - 1; i >= 0; i -= 1) {
      const layer = LAYERS[i];
      const bag = layers[layer];
      if (bag && Object.prototype.hasOwnProperty.call(bag, key)) {
        winners[key] = { layer, value: clone(bag[key]) };
        break;
      }
    }
  }
  const values = {};
  for (const [key, winner] of Object.entries(winners)) {
    values[key] = clone(winner.value);
  }
  const provenance = {};
  const applicability = {};
  for (const key of Object.keys(schema)) {
    const spec = schema[key];
    let applicable = true;
    let reason = null;
    if (spec.when) {
      const actual = values[spec.when.key];
      if (actual !== spec.when.equals) {
        applicable = false;
        reason = { key: spec.when.key, equals: spec.when.equals, actual };
      }
    }
    applicability[key] = { applicable, reason };
    if (applicable && winners[key]) {
      provenance[key] = winners[key].layer;
    }
  }
  for (const key of Object.keys(schema)) {
    if (!applicability[key].applicable) {
      delete values[key];
      delete provenance[key];
    }
  }
  return { values, provenance, applicability, layers };
}

// 声明式跨键约束：when 命中时检查 require（min / max / equals）。
function evaluateConstraints(constraints, values, snapshotName) {
  const errors = [];
  for (const constraint of constraints || []) {
    const ctx = values[constraint.when.key];
    if (ctx !== constraint.when.equals) continue;
    const target = values[constraint.require.key];
    if (target === undefined) continue;
    const require = constraint.require;
    let violated = false;
    let detail = '';
    if (typeof require.max === 'number' && target > require.max) {
      violated = true;
      detail = `${require.key}=${target} 超过上限 ${require.max}`;
    }
    if (!violated && typeof require.min === 'number' && target < require.min) {
      violated = true;
      detail = `${require.key}=${target} 低于下限 ${require.min}`;
    }
    if (!violated && Object.prototype.hasOwnProperty.call(require, 'equals') && target !== require.equals) {
      violated = true;
      detail = `${require.key}=${target} 不等于要求值 ${require.equals}`;
    }
    if (violated) {
      errors.push(makeError(
        'CONSTRAINT_FAILED',
        `跨键约束 ${constraint.id} 失败：当 ${constraint.when.key}=${constraint.when.equals} 时，${detail}`,
        {
          constraint: constraint.id,
          snapshot: snapshotName,
          when: clone(constraint.when),
          require: clone(constraint.require),
          actual: clone(target),
        },
      ));
    }
  }
  return errors;
}

// 一次性解析：返回当前层级下的有效值、逐键来源层与全部错误。
export function resolveSettings(input) {
  const structural = validateInput(input);
  if (structural.length) {
    return { values: {}, provenance: {}, applicability: {}, errors: structural };
  }
  const { values, provenance, applicability } = resolveLayers(input.schema, input.layers);
  const errors = evaluateConstraints(input.constraints, values, 'resolved');
  return { values, provenance, applicability, errors };
}

// 创建运行时：generation=0，active 与 pendingRestart 都是完整初始有效配置。
export function createSettingsRuntime(input) {
  const structural = validateInput(input);
  const resolved = resolveSettings(input);
  const errors = [...structural, ...resolved.errors];
  if (errors.length) {
    return { state: null, errors };
  }
  const state = {
    schema: clone(input.schema),
    constraints: Array.isArray(input.constraints) ? clone(input.constraints) : [],
    layers: normalizeLayers(input.layers),
    active: clone(resolved.values),
    activeProvenance: clone(resolved.provenance),
    pendingRestart: clone(resolved.values),
    provenance: clone(resolved.provenance),
    applicability: clone(resolved.applicability),
    generation: 0,
    history: [],
  };
  return { state, errors: [] };
}

// 批量改一个层：{unset:true} 删除该层覆盖，其余值按 schema 校验。
// live 组合（当前 active + 本次 live 改动）与未来 restart 组合都必须通过约束，
// 任一失败则整次应用失败，layers / active / pendingRestart 全部保持原样。
export function applySettings(state, request) {
  const frozen = state ? clone(state) : state;
  if (!state || typeof state !== 'object') {
    return { state: frozen, errors: [makeError('INVALID_REQUEST', '缺少运行时 state')] };
  }
  if (!request || typeof request !== 'object' || Array.isArray(request)) {
    return { state: frozen, errors: [makeError('INVALID_REQUEST', 'apply 请求必须是 {layer, changes} 对象')] };
  }
  const { layer, changes } = request;
  if (!LAYERS.includes(layer)) {
    return {
      state: frozen,
      errors: [makeError(
        'LAYER_NOT_ALLOWED',
        `层 ${String(layer)} 不是合法设置层，固定层级为 [${LAYERS.join(', ')}]`,
        { layer: String(layer), allowedLayers: clone(LAYERS) },
      )],
    };
  }
  if (!changes || typeof changes !== 'object' || Array.isArray(changes)) {
    return { state: frozen, errors: [makeError('INVALID_REQUEST', 'changes 必须是键值对象', { layer })] };
  }

  const schema = state.schema;
  const errors = [];
  for (const [key, change] of Object.entries(changes)) {
    const spec = schema[key];
    if (!spec) {
      errors.push(makeError('UNKNOWN_KEY', `键 ${key} 不存在于 schema 中`, { layer, key }));
      continue;
    }
    const allowed = Array.isArray(spec.layers) ? spec.layers : [];
    if (!allowed.includes(layer)) {
      errors.push(makeError(
        'LAYER_NOT_ALLOWED',
        `键 ${key} 不允许写入 ${layer} 层，允许的层为 [${allowed.join(', ')}]`,
        { layer, key, allowedLayers: clone(allowed) },
      ));
      continue;
    }
    if (isUnsetMarker(change)) continue; // 删除覆盖无需类型校验
    errors.push(...checkValue(key, spec, layer, change));
  }
  if (errors.length) {
    return { state: frozen, errors };
  }

  // 在分层副本上落盘，再重新解析完整未来配置。
  const candidateLayers = normalizeLayers(state.layers);
  for (const [key, change] of Object.entries(changes)) {
    if (isUnsetMarker(change)) {
      delete candidateLayers[layer][key];
    } else {
      candidateLayers[layer][key] = clone(change);
    }
  }
  const future = resolveLayers(schema, candidateLayers);
  const futureErrors = evaluateConstraints(state.constraints, future.values, 'pendingRestart');
  if (futureErrors.length) {
    return { state: frozen, errors: futureErrors };
  }

  // live 组合：只替换本次改动中的 live 键，restart 键保留当前生效值。
  const liveValues = clone(state.active);
  const liveProvenance = clone(state.activeProvenance);
  for (const key of Object.keys(changes)) {
    const spec = schema[key];
    if (spec.effect !== 'live') continue;
    if (Object.prototype.hasOwnProperty.call(future.values, key)) {
      liveValues[key] = clone(future.values[key]);
      liveProvenance[key] = future.provenance[key];
    } else {
      delete liveValues[key];
      delete liveProvenance[key];
    }
  }
  const liveErrors = evaluateConstraints(state.constraints, liveValues, 'active');
  if (liveErrors.length) {
    return { state: frozen, errors: liveErrors };
  }

  return {
    state: {
      ...clone(state),
      layers: candidateLayers,
      active: liveValues,
      activeProvenance: liveProvenance,
      pendingRestart: clone(future.values),
      provenance: clone(future.provenance),
      applicability: clone(future.applicability),
    },
    errors: [],
  };
}

// 模拟重启：按已保存的分层重新解析，active 整体切换为新解析结果，
// pendingRestart 与 active 对齐，generation 加 1，旧代次快照进入 history 可回看。
export function restartSettings(state) {
  const frozen = state ? clone(state) : state;
  if (!state || typeof state !== 'object') {
    return { state: frozen, errors: [makeError('INVALID_REQUEST', '缺少运行时 state')] };
  }
  const resolved = resolveLayers(state.schema, state.layers);
  const errors = evaluateConstraints(state.constraints, resolved.values, 'resolved');
  if (errors.length) {
    return { state: frozen, errors };
  }
  const historyEntry = {
    generation: state.generation,
    active: clone(state.active),
    activeProvenance: clone(state.activeProvenance),
  };
  return {
    state: {
      ...clone(state),
      active: clone(resolved.values),
      activeProvenance: clone(resolved.provenance),
      pendingRestart: clone(resolved.values),
      provenance: clone(resolved.provenance),
      applicability: clone(resolved.applicability),
      generation: state.generation + 1,
      history: [...(Array.isArray(state.history) ? state.history : []), historyEntry],
    },
    errors: [],
  };
}
