// 智能家居场景模拟器 —— 纯决议引擎（无 I/O、无 npm 依赖、不执行任何 JavaScript 规则）
// 规则是声明式的 all/any 条件 + priority + actions；本文件只做条件求值与整组淘汰决议。

export const OVERRIDE_PRIORITY = Number.MAX_SAFE_INTEGER;

const OPERATORS = {
  eq: (a, b) => a === b,
  ne: (a, b) => a !== b,
  lt: (a, b) => a < b,
  lte: (a, b) => a <= b,
  gt: (a, b) => a > b,
  gte: (a, b) => a >= b,
};

const propKey = (device, property) => `${device}\u0000${property}`;
const splitKey = (key) => key.split('\u0000');

// ---------------------------------------------------------------------------
// 条件求值：缺失 / null / undefined 一律 unknown，绝不按 false 处理
// ---------------------------------------------------------------------------

function evalOneCondition(cond, values) {
  if (!Object.hasOwn(values, cond.sensor)) return 'unknown';
  const actual = values[cond.sensor];
  if (actual === null || actual === undefined) return 'unknown';
  const op = OPERATORS[cond.op];
  if (!op) return 'unknown';
  return op(actual, cond.value) ? 'true' : 'false';
}

function evalList(list, mode, values, missing) {
  if (!list || list.length === 0) return 'true'; // 空条件视为成立
  const results = [];
  let sawTrue = false;
  let sawUnknown = false;
  for (const cond of list) {
    const result = evalOneCondition(cond, values);
    results.push(result);
    if (result === 'unknown') {
      sawUnknown = true;
      missing.add(cond.sensor);
    } else if (result === 'true') {
      sawTrue = true;
    }
  }
  if (mode === 'all') {
    // all：任一条件值缺失即 unknown（unknown 优先于 false，绝不把缺失当 false）
    if (sawUnknown) return 'unknown';
    if (results.includes('false')) return 'false';
    return 'true';
  }
  // any：有 true 即成立；否则有 unknown 则悬置，不能当 false
  if (sawTrue) return 'true';
  return sawUnknown ? 'unknown' : 'false';
}

function combineStatus(a, b) {
  if (a === 'false' || b === 'false') return 'false';
  if (a === 'unknown' || b === 'unknown') return 'unknown';
  return 'true';
}

function evaluateRuleConditions(rule, snapshot) {
  const missing = new Set();
  if (
    snapshot.expiresAt !== undefined &&
    snapshot.expiresAt !== null &&
    snapshot.at >= snapshot.expiresAt
  ) {
    return { status: 'unknown', reason: 'snapshot-expired', missing: [] };
  }
  const allStatus = evalList(rule.all, 'all', snapshot.values, missing);
  const anyStatus = evalList(rule.any, 'any', snapshot.values, missing);
  const status = combineStatus(allStatus, anyStatus);
  return {
    status,
    reason: status === 'unknown' ? 'waiting-sensor' : undefined,
    missing: [...missing],
  };
}

// ---------------------------------------------------------------------------
// 候选规则：自动规则 + 手动接管（接管合成最高优先级的单动作候选）
// ---------------------------------------------------------------------------

function toCandidateRule(rule) {
  return {
    id: rule.id,
    kind: 'rule',
    priority: rule.priority,
    actions: rule.actions.map((a) => ({ ...a, ruleId: rule.id })),
  };
}

function toOverrideCandidate(override) {
  const id = override.id || `override:${override.device}:${override.property}`;
  return {
    id,
    kind: 'override',
    priority: OVERRIDE_PRIORITY,
    actions: [
      {
        device: override.device,
        property: override.property,
        value: override.value,
        ruleId: id,
      },
    ],
  };
}

function ruleWritesProp(rule, key) {
  return rule.actions.some((a) => propKey(a.device, a.property) === key);
}

function writersOfProps(liveRules, device, properties) {
  const ids = new Set();
  for (const rule of liveRules) {
    for (const action of rule.actions) {
      if (action.device === device && properties.includes(action.property)) {
        ids.add(rule.id);
      }
    }
  }
  return ids;
}

// ---------------------------------------------------------------------------
// 主入口
// ---------------------------------------------------------------------------

export function evaluateScene(input) {
  const snapshot = input.snapshot;
  const rules = input.rules ?? [];
  const devices = input.devices ?? {};
  const current = input.current ?? {};
  const rulesVersion = input.rulesVersion;
  const revision = snapshot.revision;
  const versioned = { revision, rulesVersion };

  const conflicts = [];
  const explanations = [];
  const pushConflict = (conflict) => conflicts.push({ ...conflict, ruleIds: [...conflict.ruleIds].sort() });

  // 1) 条件求值（unknown 规则不成为候选，但会给出等待解释）
  const ruleStates = new Map();
  for (const rule of rules) {
    ruleStates.set(rule.id, evaluateRuleConditions(rule, snapshot));
  }

  // 2) 手动接管租期：到期的不进候选，并记录到期事件（不恢复接管前旧动作）
  const activeOverrides = [];
  const expiredOverrides = [];
  for (const override of input.overrides ?? []) {
    const expired =
      override.expiresAt !== undefined &&
      override.expiresAt !== null &&
      snapshot.at >= override.expiresAt;
    (expired ? expiredOverrides : activeOverrides).push(override);
  }

  const candidateRules = [];
  for (const rule of rules) {
    if (ruleStates.get(rule.id).status === 'true') candidateRules.push(toCandidateRule(rule));
  }
  for (const override of activeOverrides) candidateRules.push(toOverrideCandidate(override));

  // 3) 固定的整组淘汰循环
  const eliminated = new Map(); // ruleId -> reasons[]
  const frozen = new Set(); // 评估期内一直冻结的属性

  const addElimination = (id, reason, detail) => {
    if (!eliminated.has(id)) eliminated.set(id, []);
    const bag = eliminated.get(id);
    if (!bag.some((item) => item.reason === reason)) bag.push({ reason, detail });
  };

  let guard = 0;
  let tentative = new Map(); // 最终稳定轮的暂选集（循环外生成命令时使用）
  for (;;) {
    if (++guard > 1000) throw new Error('resolution did not converge');
    const live = candidateRules.filter((rule) => !eliminated.has(rule.id));
    const roundEliminations = new Map();
    const mark = (id, reason, detail) => {
      if (!roundEliminations.has(id)) roundEliminations.set(id, []);
      const bag = roundEliminations.get(id);
      if (!bag.some((item) => item.reason === reason)) bag.push({ reason, detail });
    };

    // 3.1 单条规则内部就同时启用互锁属性：只淘汰该规则，记录内部冲突
    //     先于属性选择处理，避免它污染暂选集、衍生重复冲突
    for (const rule of live) {
      if (roundEliminations.has(rule.id)) continue;
      for (const [device, descriptor] of Object.entries(devices)) {
        for (const group of descriptor.interlocks ?? []) {
          const enabled = group.filter((property) =>
            rule.actions.some(
              (action) =>
                action.device === device &&
                action.property === property &&
                action.value === true,
            ),
          );
          if (enabled.length >= 2) {
            pushConflict({
              type: 'internal-interlock',
              ruleIds: [rule.id],
              device,
              properties: enabled,
              message: `规则 ${rule.id} 同时启用互锁属性 ${enabled.join(' / ')}，仅淘汰该规则`,
            });
            mark(rule.id, 'internal-interlock', { device, properties: enabled });
          }
        }
      }
    }

    // 3.2 每个属性选最高 priority 候选；同级不同值 -> 冻结属性并淘汰所有写入者
    const propMap = new Map();
    for (const rule of live) {
      if (roundEliminations.has(rule.id)) continue;
      for (const action of rule.actions) {
        const key = propKey(action.device, action.property);
        if (frozen.has(key)) continue;
        if (!propMap.has(key)) propMap.set(key, []);
        propMap.get(key).push({ rule, action });
      }
    }

    tentative = new Map(); // key -> {value, priority, winners:Set(ruleId)}
    for (const [key, list] of propMap) {
      const maxPriority = Math.max(...list.map((entry) => entry.rule.priority));
      const top = list.filter((entry) => entry.rule.priority === maxPriority);
      const distinctValues = [...new Set(top.map((entry) => JSON.stringify(entry.action.value)))];
      const [device, property] = splitKey(key);
      if (distinctValues.length > 1) {
        frozen.add(key); // 冻结持续整个评估，低层不能偷偷接管
        pushConflict({
          type: 'same-level-conflict',
          ruleIds: top.map((entry) => entry.rule.id),
          device,
          property,
          values: top.map((entry) => entry.action.value),
          message: `属性 ${device}.${property} 在同一优先级出现不同值，冻结该属性`,
        });
        for (const rule of live) {
          if (ruleWritesProp(rule, key)) mark(rule.id, 'property-frozen', { device, property });
        }
      } else {
        tentative.set(key, {
          value: top[0].action.value,
          priority: maxPriority,
          winners: new Set(top.map((entry) => entry.rule.id)),
        });
      }
    }

    // 3.3 整组规则完整性：拿不下全部动作的规则整组退出，不允许只发一半
    for (const rule of live) {
      if (roundEliminations.has(rule.id)) continue;
      for (const action of rule.actions) {
        const key = propKey(action.device, action.property);
        if (frozen.has(key)) {
          mark(rule.id, 'property-frozen', { device: action.device, property: action.property });
          continue;
        }
        const selection = tentative.get(key);
        if (!selection || !selection.winners.has(rule.id)) {
          mark(rule.id, 'priority-lost', { device: action.device, property: action.property });
        }
      }
    }

    // 3.4 暂选真值之间的跨规则互锁
    for (const [device, descriptor] of Object.entries(devices)) {
      for (const group of descriptor.interlocks ?? []) {
        const enabledProps = group.filter((property) => {
          const selection = tentative.get(propKey(device, property));
          return selection && selection.value === true;
        });
        if (enabledProps.length < 2) continue;

        const priorities = [
          ...new Set(
            enabledProps.map((property) => tentative.get(propKey(device, property)).priority),
          ),
        ];

        if (priorities.length === 1) {
          // 同级：冻结整个互锁组，淘汰所有写这些属性的规则
          for (const property of group) frozen.add(propKey(device, property));
          const ids = writersOfProps(live, device, group);
          pushConflict({
            type: 'interlock-same-priority',
            ruleIds: [...ids],
            device,
            properties: group,
            message: `互锁组 ${device}[${group.join(' / ')}] 同级对撞，整组冻结`,
          });
          for (const id of ids) mark(id, 'interlock-frozen', { device, properties: group });
        } else {
          // 不同 priority：淘汰较低优先级的整条规则
          const lowest = Math.min(...priorities);
          const lowProps = enabledProps.filter(
            (property) => tentative.get(propKey(device, property)).priority === lowest,
          );
          const ids = new Set();
          for (const property of lowProps) {
            for (const id of tentative.get(propKey(device, property)).winners) ids.add(id);
          }
          pushConflict({
            type: 'interlock-priority',
            ruleIds: [...ids],
            device,
            properties: enabledProps,
            message: `互锁组 ${device}[${group.join(' / ')}] 优先级对撞，淘汰较低优先级规则`,
          });
          for (const id of ids) mark(id, 'interlock-eliminated', { device, properties: lowProps });
        }
      }
    }

    // 3.5 叠到 current 后再查互锁：旧状态未被明确关闭时，淘汰尝试启用对侧的规则
    const projected = projectCurrent(current, tentative);
    for (const [device, descriptor] of Object.entries(devices)) {
      for (const group of descriptor.interlocks ?? []) {
        const currentSourcedTrue = group.filter((property) => {
          const selection = tentative.get(propKey(device, property));
          return projected[device]?.[property] === true && selection?.value !== true;
        });
        const commandTrue = group.filter(
          (property) => tentative.get(propKey(device, property))?.value === true,
        );
        if (currentSourcedTrue.length === 0 || commandTrue.length === 0) continue;
        const ids = new Set();
        for (const property of commandTrue) {
          for (const id of tentative.get(propKey(device, property)).winners) ids.add(id);
        }
        pushConflict({
          type: 'current-state-interlock',
          ruleIds: [...ids],
          device,
          properties: [...currentSourcedTrue, ...commandTrue],
          message: `现有状态已启用 ${currentSourcedTrue.join(' / ')}，且未被明确关闭，淘汰对侧启用规则（不自动补发关闭命令）`,
        });
        for (const id of ids) mark(id, 'current-interlock', { device, properties: commandTrue });
      }
    }

    // 每轮同时淘汰，已淘汰规则本次评估不得复活
    if (roundEliminations.size === 0) break;
    for (const [id, reasons] of roundEliminations) {
      for (const reason of reasons) addElimination(id, reason.reason, reason.detail);
    }
  }

  // 4) 稳定后生成命令（冻结属性不发命令，保留 current）
  const survivingIds = new Set(
    candidateRules.filter((rule) => !eliminated.has(rule.id)).map((rule) => rule.id),
  );
  const commands = [];
  for (const [key, selection] of tentative) {
    const winnerIds = [...selection.winners].filter((id) => survivingIds.has(id)).sort();
    if (winnerIds.length === 0) continue;
    const [device, property] = splitKey(key);
    commands.push({
      device,
      property,
      value: selection.value,
      ruleId: winnerIds[0],
    });
  }
  commands.sort((a, b) =>
    `${a.device}.${a.property}`.localeCompare(`${b.device}.${b.property}`),
  );

  // 5) 解释：每条解释都绑定 snapshot.revision 与 rulesVersion
  const commandIndex = new Map(
    commands.map((command) => [propKey(command.device, command.property), command]),
  );

  for (const rule of rules) {
    const state = ruleStates.get(rule.id);
    if (state.status === 'unknown') {
      explanations.push({
        ...versioned,
        kind: 'rule',
        ruleId: rule.id,
        status: 'unknown',
        reason: state.reason,
        missing: state.missing,
        message:
          state.reason === 'snapshot-expired'
            ? `规则 ${rule.id} 等待：传感快照已过期，保留现有模拟状态`
            : `规则 ${rule.id} 等待：缺少传感值 ${state.missing.join('、') || '?'}，按 unknown 悬置而非关闭设备`,
      });
      continue;
    }
    if (state.status === 'false') {
      explanations.push({
        ...versioned,
        kind: 'rule',
        ruleId: rule.id,
        status: 'not-matched',
        reason: 'conditions-not-met',
        message: `规则 ${rule.id} 未命中`,
      });
      continue;
    }
    if (eliminated.has(rule.id)) {
      explanations.push({
        ...versioned,
        kind: 'rule',
        ruleId: rule.id,
        status: 'suppressed',
        reasons: eliminated.get(rule.id),
        message: `规则 ${rule.id} 命中但被整组淘汰：${eliminated
          .get(rule.id)
          .map((item) => reasonText(item))
          .join('；')}`,
      });
      continue;
    }
    const ownCommands = rule.actions
      .map((action) => commandIndex.get(propKey(action.device, action.property)))
      .filter(Boolean);
    explanations.push({
      ...versioned,
      kind: 'rule',
      ruleId: rule.id,
      status: 'emitted',
      reason: 'rule-emitted',
      commands: ownCommands,
      message: `规则 ${rule.id} 命中并发布 ${ownCommands.length} 条命令`,
    });
  }

  for (const override of activeOverrides) {
    const id = override.id || `override:${override.device}:${override.property}`;
    const key = propKey(override.device, override.property);
    if (eliminated.has(id)) {
      explanations.push({
        ...versioned,
        kind: 'override',
        ruleId: id,
        status: 'suppressed',
        reasons: eliminated.get(id),
        message: `手动接管 ${id} 被互锁淘汰：${eliminated
          .get(id)
          .map((item) => reasonText(item))
          .join('；')}`,
      });
    } else {
      explanations.push({
        ...versioned,
        kind: 'override',
        ruleId: id,
        status: 'emitted',
        reason: 'override-active',
        expiresAt: override.expiresAt,
        command: commandIndex.get(key) ?? null,
        message: `手动接管 ${id} 作为最高优先级候选生效，租期至 ${override.expiresAt}`,
      });
    }
  }

  for (const override of expiredOverrides) {
    const id = override.id || `override:${override.device}:${override.property}`;
    explanations.push({
      ...versioned,
      kind: 'override',
      ruleId: id,
      status: 'expired',
      reason: 'override-expired',
      message: `手动接管 ${id} 租期到期，已基于最新快照 revision=${revision} 重新评估，不恢复接管前旧动作`,
    });
  }

  for (const key of frozen) {
    const [device, property] = splitKey(key);
    explanations.push({
      ...versioned,
      kind: 'freeze',
      ruleId: null,
      status: 'frozen',
      reason: 'property-frozen',
      device,
      property,
      message: `属性 ${device}.${property} 本轮冻结，不发命令并保留 current`,
    });
  }

  explanations.push({
    ...versioned,
    kind: 'summary',
    ruleId: null,
    status: 'summary',
    reason: 'evaluation-summary',
    commandCount: commands.length,
    conflictCount: conflicts.length,
    frozenCount: frozen.size,
    message: `评估完成 revision=${revision} rulesVersion=${rulesVersion}：命令 ${commands.length} 条，冲突 ${conflicts.length} 个，冻结属性 ${frozen.size} 个`,
  });

  return {
    commands,
    conflicts,
    explanations,
    meta: {
      revision,
      rulesVersion,
      at: snapshot.at,
      frozen: [...frozen].map(splitKey).map(([device, property]) => ({ device, property })),
      expiredOverrideIds: expiredOverrides.map(
        (override) => override.id || `override:${override.device}:${override.property}`,
      ),
    },
  };
}

function projectCurrent(current, tentative) {
  const projected = {};
  for (const [device, props] of Object.entries(current)) {
    projected[device] = { ...props };
  }
  for (const [key, selection] of tentative) {
    const [device, property] = splitKey(key);
    if (!projected[device]) projected[device] = {};
    projected[device][property] = selection.value;
  }
  return projected;
}

function reasonText(item) {
  const detail = item.detail
    ? ` ${item.detail.device ?? ''}${item.detail.property ? '.' + item.detail.property : ''}${
        item.detail.properties ? '[' + item.detail.properties.join('/') + ']' : ''
      }`
    : '';
  const texts = {
    'property-frozen': '属性同级冲突被冻结',
    'priority-lost': '属性被更高优先级候选接管，规则整组退出',
    'internal-interlock': '规则内部互锁',
    'interlock-frozen': '同级互锁，互锁组冻结',
    'interlock-eliminated': '互锁中优先级较低，整组淘汰',
    'current-interlock': '与未明确关闭的现有状态互锁',
  };
  return `${texts[item.reason] ?? item.reason}${detail}`;
}

// ---------------------------------------------------------------------------
// 手动接管请求受理：接管不能绕过设备互锁；新接管与既有接管互锁时拒绝并保留原接管
// ---------------------------------------------------------------------------

export function acceptOverride(options) {
  const { devices = {}, current = {}, overrides = [], request } = options;
  const { device, property, value, expiresAt, id } = request;
  const syntheticId = id || `override:${device}:${property}`;

  if (!device || !property) {
    return { accepted: false, status: 400, reason: 'bad-request', message: '缺少 device 或 property' };
  }

  const groups = devices[device]?.interlocks ?? [];
  if (value === true) {
    for (const group of groups) {
      if (!group.includes(property)) continue;
      for (const other of group) {
        if (other === property) continue;
        const active = overrides.find((item) => item.device === device && item.property === other);
        if (active && active.value === true) {
          return {
            accepted: false,
            status: 409,
            reason: 'override-interlock',
            conflictWith: active.id || `override:${active.device}:${active.property}`,
            message: `接管被拒绝：${device}.${property} 与仍在租期内的接管 ${device}.${other} 互锁，保留原接管`,
          };
        }
        if (current[device]?.[other] === true) {
          const turningOff = overrides.some(
            (item) => item.device === device && item.property === other && item.value === false,
          );
          if (!turningOff) {
            return {
              accepted: false,
              status: 409,
              reason: 'current-state-interlock',
              conflictWith: `${device}.${other}`,
              message: `接管被拒绝：现有状态 ${device}.${other}=true 未被明确关闭，不能绕过互锁启用 ${property}`,
            };
          }
        }
      }
    }
  }

  const next = overrides.filter(
    (item) => !(item.device === device && item.property === property),
  );
  next.push({ id: syntheticId, device, property, value, expiresAt });
  return { accepted: true, status: 200, overrides: next, override: next[next.length - 1] };
}
