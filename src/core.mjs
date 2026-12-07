/**
 * 双开关分组扫描输入 —— 纯状态机（同构 ESM，浏览器与 Node 服务端共用）。
 *
 * 公开 API：
 *   createScanner(config) -> state
 *   dispatch(scanner, event) -> { state, committed, announcements, error? }
 *   getView(state, now?) -> 面向页面的只读视图
 *
 * 时间语义（详见 README「事件与时钟契约」）：
 *   - 逻辑时钟初始为 0；每个【有效】事件先把时钟推进到 event.at，
 *     推进过程中按 scanMs 处理到期的扫描边界（恰好在 at 的边界也算），
 *     然后才处理事件本身；tick 只触发时钟推进，不额外多走一步。
 *   - event.at < state.clock 即过期（at === lastAt 不过期，同刻事件按输入顺序处理）。
 *   - 两个开关各自维护 held 边沿状态与 lastAcceptedAt：
 *     press 仅在「未按住（新边沿）」且「距上次被接受的 press >= debounceMs」时被接受；
 *     release 只解除 held，不重置去抖计时；按住期间的重复 press 一律不产生动作。
 *   - 纯函数式：dispatch 不修改传入的 state / config；错误事件返回 error 且 state 原样返回。
 */

export const CORE_VERSION = 1;

export const SWITCHES = Object.freeze({ select: 'select', back: 'back' });

const MAX_CATCHUP_STEPS = 100000;

/* ------------------------------------------------------------------ */
/* 状态构造                                                            */
/* ------------------------------------------------------------------ */

/**
 * 把 fixtures 里的树归一化为可序列化的索引表：
 *   nodes[id] = { id, label, kind:'group'|'leaf', text?, enabled, parentId, children:[ids], depth }
 * 不保留对传入 config 的任何引用。
 */
function buildNodes(root) {
  const nodes = {};
  const walk = (node, parentId, depth) => {
    if (!node || typeof node.id !== 'string' || node.id.length === 0) {
      throw new Error('createScanner: 树节点缺少稳定 id');
    }
    if (Object.prototype.hasOwnProperty.call(nodes, node.id)) {
      throw new Error(`createScanner: 节点 id 重复: ${node.id}`);
    }
    const isGroup = Array.isArray(node.children);
    const ownEnabled = node.enabled === false ? false : true;
    nodes[node.id] = {
      id: node.id,
      label: typeof node.text === 'string' && node.text.length > 0 ? node.text : node.id,
      kind: isGroup ? 'group' : 'leaf',
      text: isGroup ? null : (typeof node.text === 'string' ? node.text : ''),
      enabled: ownEnabled,
      parentId: parentId ?? null,
      children: isGroup ? node.children.map((child) => child.id) : [],
      depth,
    };
    if (isGroup) {
      for (const child of node.children) walk(child, node.id, depth + 1);
    }
  };
  walk(root, null, 0);
  return nodes;
}

/**
 * 创建初始扫描状态。
 * 根层即当前层级；进入任意组（含初始根层）时高亮首个可用项。
 */
export function createScanner(config) {
  if (!config || typeof config !== 'object' || !config.root) {
    throw new Error('createScanner: 需要 config.root 树');
  }
  const scanMs = Number(config.scanMs) > 0 ? Number(config.scanMs) : 400;
  const debounceMs = Number(config.debounceMs) >= 0 ? Number(config.debounceMs) : 40;
  const nodes = buildNodes(config.root);
  const rootId = config.root.id;
  if (!nodes[rootId] || nodes[rootId].kind !== 'group') {
    throw new Error('createScanner: config.root 必须是带 children 的组节点');
  }

  const state = {
    version: CORE_VERSION,
    rootId,
    scanMs,
    debounceMs,
    // 稳定 id -> 归一化节点（纯数据，可 JSON 持久化）
    nodes,
    // enable 事件带来的动态 enabled 覆盖：id -> boolean（缺省取节点自身 enabled）
    overrides: {},
    // 逻辑时钟（已处理事件的最大 at）
    clock: 0,
    // 从根到当前组的组 id 路径；[] 表示根层
    path: [],
    // 当前层级中正在高亮的子项 id（整组无可用项时为 null）
    cursorId: null,
    // 当前层级是否处于「整组无可用项、等待恢复」状态
    waiting: false,
    // 下一个自动扫描边界的逻辑时间；waiting 时为 null（停止推进）
    nextScanAt: scanMs,
    // 两个开关的按住状态（边沿检测用）
    held: { select: false, back: false },
    // 每个开关上次【被接受】的 press 的 at；null 表示尚无
    lastAcceptedAt: { select: null, back: null },
    // 已提交叶子历史：{ seq, id, text, at }
    history: [],
    seq: 0,
  };

  const first = findAvailableFrom(state, rootId, 0);
  if (first) {
    state.cursorId = first.id;
    state.waiting = false;
    state.nextScanAt = scanMs; // 初始锚点为时钟 0，首个边界在 scanMs
  } else {
    state.cursorId = null;
    state.waiting = true;
    state.nextScanAt = null;
  }
  return state;
}

/* ------------------------------------------------------------------ */
/* 可用性判定                                                          */
/* ------------------------------------------------------------------ */

export function currentGroupId(state) {
  return state.path.length > 0 ? state.path[state.path.length - 1] : state.rootId;
}

/** 节点自身 enabled（含 enable 覆盖） */
function ownEnabled(state, id) {
  const node = state.nodes[id];
  if (!node) return false;
  if (Object.prototype.hasOwnProperty.call(state.overrides, id)) {
    return state.overrides[id] === true;
  }
  return node.enabled === true;
}

/**
 * 有效 enabled：节点自身及其所有祖先组都必须 enabled。
 * 组自身被 disabled 会屏蔽整棵后代子树。
 */
export function isEffectiveEnabled(state, id) {
  let cur = id;
  const guard = new Set();
  while (cur != null) {
    if (guard.has(cur)) return false; // 防御环
    guard.add(cur);
    if (!ownEnabled(state, cur)) return false;
    const node = state.nodes[cur];
    if (!node) return false;
    cur = node.parentId;
  }
  return true;
}

function groupHasAvailableDescendant(state, groupId, memo = new Map()) {
  if (memo.has(groupId)) return memo.get(groupId);
  const node = state.nodes[groupId];
  let result = false;
  if (node && node.kind === 'group') {
    for (const childId of node.children) {
      if (!isEffectiveEnabled(state, childId)) continue;
      const child = state.nodes[childId];
      if (child.kind === 'leaf') {
        result = true;
        break;
      }
      if (groupHasAvailableDescendant(state, childId, memo)) {
        result = true;
        break;
      }
    }
  }
  memo.set(groupId, result);
  return result;
}

/**
 * 项是否可被高亮/提交：
 *   叶子：有效 enabled；
 *   分组：有效 enabled 且至少有一个可用后代（INPUTS.md 契约）。
 */
export function isAvailable(state, id) {
  if (!isEffectiveEnabled(state, id)) return false;
  const node = state.nodes[id];
  if (!node) return false;
  if (node.kind === 'leaf') return true;
  return groupHasAvailableDescendant(state, id);
}

/**
 * 从 groupId 的 children[startIndex]（含）开始，按树顺序循环寻找首个可用项。
 * 返回 { id, index } 或 null。
 */
function findAvailableFrom(state, groupId, startIndex) {
  const kids = state.nodes[groupId]?.children ?? [];
  const n = kids.length;
  if (n === 0) return null;
  const begin = ((startIndex % n) + n) % n;
  for (let step = 0; step < n; step += 1) {
    const index = (begin + step) % n;
    const id = kids[index];
    if (isAvailable(state, id)) return { id, index };
  }
  return null;
}

function displayName(state, id) {
  if (id === state.rootId) return '根层级';
  return state.nodes[id]?.label ?? id;
}

function switchName(sw) {
  return sw === 'select' ? '选择开关' : '返回开关';
}

function makeAnnouncement(code, message, extra = {}) {
  return { code, message, ...extra };
}

/* ------------------------------------------------------------------ */
/* 时钟推进与自动扫描                                                  */
/* ------------------------------------------------------------------ */

/**
 * 把逻辑时钟推进到 at，并处理所有到期的扫描边界。
 * 每个边界只推进一步（到下一个可用项）；整组无可用项时进入 waiting 并停止。
 */
function advanceClock(state, at, announcements) {
  state.clock = at;
  if (state.waiting || state.nextScanAt == null) return;

  let guard = 0;
  while (at >= state.nextScanAt) {
    guard += 1;
    if (guard > MAX_CATCHUP_STEPS) {
      announcements.push(makeAnnouncement('scan-overflow', '扫描边界积压过多，已停止追赶以保护状态机', { at }));
      break;
    }
    const moved = stepScanBoundary(state, at, announcements);
    if (state.waiting) break; // 本边界发现整组无可用项，已暂停
    state.nextScanAt += state.scanMs;
    if (!moved) break;
  }
}

/** 处理一个扫描边界：从当前高亮的下一项开始找可用项（循环）。 */
function stepScanBoundary(state, at, announcements) {
  const groupId = currentGroupId(state);
  const kids = state.nodes[groupId].children;
  const beforeId = state.cursorId;
  let startIndex = 0;
  if (beforeId) {
    const i = kids.indexOf(beforeId);
    startIndex = i >= 0 ? i + 1 : 0;
  }
  const found = findAvailableFrom(state, groupId, startIndex);
  if (!found) {
    state.waiting = true;
    state.cursorId = null;
    state.nextScanAt = null;
    announcements.push(makeAnnouncement(
      'scan-pause',
      `扫描边界到达，但「${displayName(state, groupId)}」整组没有可用项：停止推进并显示等待`,
      { at, groupId }
    ));
    return false;
  }
  state.waiting = false;
  state.cursorId = found.id;
  if (found.id !== beforeId) {
    announcements.push(makeAnnouncement(
      'scan',
      `自动扫描推进：${beforeId ? `「${displayName(state, beforeId)}」` : '（无高亮）'} → 「${displayName(state, found.id)}」（满 ${state.scanMs}ms 边界）`,
      { at, groupId, from: beforeId, to: found.id }
    ));
  } else {
    announcements.push(makeAnnouncement(
      'scan-cycle',
      `扫描边界到达并循环回到「${displayName(state, found.id)}」（当前组内只有这一个可用项）`,
      { at, groupId, to: found.id }
    ));
  }
  return true;
}

/* ------------------------------------------------------------------ */
/* 事件处理                                                            */
/* ------------------------------------------------------------------ */

function handleRelease(state, event, at, announcements) {
  const sw = event.switch;
  state.held[sw] = false;
  announcements.push(makeAnnouncement(
    'release',
    `松开${switchName(sw)}：按住状态解除；去抖计时仍从上次被接受的 press 起算，不因 release 重置`,
    { at, switch: sw }
  ));
}

/**
 * press 边沿 + 去抖双重门控。
 * 返回 true 表示该 press 被接受并已执行动作。
 */
function acceptPress(state, event, at, announcements) {
  const sw = event.switch;
  const wasHeld = state.held[sw] === true;
  // press 事件代表按下边沿：先如实记录按住状态（即使被去抖拒绝，物理上也已按下）
  state.held[sw] = true;

  if (wasHeld) {
    announcements.push(makeAnnouncement(
      'hold-repeat-blocked',
      `${switchName(sw)}仍处于按住状态：按下边沿只产生一次动作，本次 press 忽略（保持按住不连发）`,
      { at, switch: sw }
    ));
    return false;
  }

  const last = state.lastAcceptedAt[sw];
  if (last !== null && at - last < state.debounceMs) {
    announcements.push(makeAnnouncement(
      'debounce-blocked',
      `${switchName(sw)}距上次被接受的 press 仅 ${at - last}ms（去抖间隔 ${state.debounceMs}ms）：本次按下不触发；release 不重置该计时`,
      { at, switch: sw, elapsedMs: at - last, debounceMs: state.debounceMs }
    ));
    return false;
  }

  state.lastAcceptedAt[sw] = at;
  return true;
}

function handlePress(state, event, at, announcements, committed) {
  const sw = event.switch;
  if (!acceptPress(state, event, at, announcements)) return;
  if (sw === 'select') doSelect(state, at, announcements, committed);
  else doBack(state, at, announcements);
}

function doSelect(state, at, announcements, committed) {
  if (state.waiting || !state.cursorId) {
    announcements.push(makeAnnouncement(
      'select-waiting',
      `当前层级「${displayName(state, currentGroupId(state))}」没有可用项：选择开关不提交也不进入，等待 enabled 恢复`,
      { at, groupId: currentGroupId(state) }
    ));
    return;
  }
  const id = state.cursorId;
  const node = state.nodes[id];
  if (!node) {
    announcements.push(makeAnnouncement('select-missing', `高亮项 ${id} 不存在，忽略本次选择`, { at, id }));
    return;
  }
  if (node.kind === 'group') {
    enterGroup(state, id, at, announcements);
  } else {
    commitLeaf(state, node, at, announcements, committed);
  }
}

function enterGroup(state, groupId, at, announcements) {
  state.path.push(groupId);
  const first = findAvailableFrom(state, groupId, 0);
  if (!first) {
    state.waiting = true;
    state.cursorId = null;
    state.nextScanAt = null;
    announcements.push(makeAnnouncement(
      'enter-empty-group',
      `选择开关进入分组「${displayName(state, groupId)}」，但组内没有可用项：显示等待并停止推进`,
      { at, groupId }
    ));
    return;
  }
  state.waiting = false;
  state.cursorId = first.id;
  // 进入组后从首个可用项开始，完整间隔后才到下一边界
  state.nextScanAt = at + state.scanMs;
  announcements.push(makeAnnouncement(
    'enter-group',
    `选择开关进入分组「${displayName(state, groupId)}」：从首个可用项开始高亮 → 「${displayName(state, first.id)}」`,
    { at, groupId, cursorId: first.id }
  ));
}

function commitLeaf(state, node, at, announcements, committed) {
  // committed 只带契约要求的 id/text 两个字段（固定消费者用 deepEqual 精确比对）
  const committedEntry = { id: node.id, text: node.text };
  state.seq += 1;
  state.history.push({ seq: state.seq, id: node.id, text: node.text, at });
  committed.push(committedEntry);
  announcements.push(makeAnnouncement(
    'commit',
    `选择开关提交叶子「${node.text}」（id=${node.id}）：已追加到已输入文本与提交历史；本次只提交一次，仍停留在「${displayName(state, currentGroupId(state))}」继续扫描`,
    { at, id: node.id, text: node.text, historyLength: state.history.length }
  ));
  // 注意：提交叶子不移动高亮、不重置扫描相位——移动只由时钟边界驱动；
  // 「只提交一次」由按住边沿门控保证，再次提交需要新的按下边沿。
}

function doBack(state, at, announcements) {
  if (state.path.length === 0) {
    // 根层返回：不清空已输入内容
    announcements.push(makeAnnouncement(
      'back-root',
      `已在根层级：返回开关不切换层级，也不清空已输入文本（保留 ${state.history.length} 条提交历史）`,
      { at }
    ));
    return;
  }

  const leftId = state.path.pop();
  const parentId = currentGroupId(state); // 弹出后可能是 rootId
  const kids = state.nodes[parentId].children;
  const idx = kids.indexOf(leftId);

  // 优先恢复刚才进入的分组位置；若该分组此刻已不可用，则从原位置向后找下一个可用项
  let found = null;
  let restored = false;
  if (idx >= 0 && isAvailable(state, leftId)) {
    found = { id: leftId, index: idx };
    restored = true;
  } else {
    found = findAvailableFrom(state, parentId, Math.max(idx, 0));
  }

  if (!found) {
    state.waiting = true;
    state.cursorId = null;
    state.nextScanAt = null;
    announcements.push(makeAnnouncement(
      'back-parent-empty',
      `返回父组「${displayName(state, parentId)}」，但该层已无可用项：显示等待`,
      { at, parentId, fromGroup: leftId }
    ));
    return;
  }

  state.waiting = false;
  state.cursorId = found.id;
  state.nextScanAt = at + state.scanMs; // 恢复位置后给完整 dwell 间隔
  announcements.push(makeAnnouncement(
    'back',
    restored
      ? `返回父组「${displayName(state, parentId)}」：恢复刚才进入的分组位置「${displayName(state, leftId)}」`
      : `返回父组「${displayName(state, parentId)}」：原分组「${displayName(state, leftId)}」已不可用，从其位置向后找到「${displayName(state, found.id)}」`,
    { at, parentId, fromGroup: leftId, cursorId: found.id, restored }
  ));
}

function handleEnable(state, event, at, announcements) {
  const { id, enabled } = event;
  const hadOverride = Object.prototype.hasOwnProperty.call(state.overrides, id);
  const previous = hadOverride ? state.overrides[id] : state.nodes[id].enabled;
  state.overrides[id] = enabled === true;

  announcements.push(makeAnnouncement(
    'enable',
    `动态${enabled ? '启用' : '禁用'}节点「${displayName(state, id)}」（id=${id}）：${previous ? '可用' : '不可用'} → ${enabled ? '可用' : '不可用'}；组禁用会屏蔽其后代`,
    { at, id, enabled: enabled === true, previous: previous === true }
  ));

  reconcileCurrentLevel(state, at, announcements, id);
}

/**
 * enable 之后协调当前层级：
 *   - 整层无可用项 -> waiting，停止推进；
 *   - 之前在 waiting -> 恢复，从【首个可用项】开始并重置扫描相位（不补发停用期间边界）；
 *   - 当前高亮变得不可用 -> 从原位置（含）向后寻找下一个可用项。
 */
function reconcileCurrentLevel(state, at, announcements, changedId) {
  const groupId = currentGroupId(state);
  const kids = state.nodes[groupId].children;
  const availableCount = kids.filter((id) => isAvailable(state, id)).length;

  if (availableCount === 0) {
    if (!state.waiting) {
      announcements.push(makeAnnouncement(
        'group-paused',
        `当前层级「${displayName(state, groupId)}」整组无可用项：明确显示等待并停止扫描推进`,
        { at, groupId }
      ));
    }
    state.waiting = true;
    state.cursorId = null;
    state.nextScanAt = null;
    return;
  }

  if (state.waiting) {
    const first = findAvailableFrom(state, groupId, 0);
    state.waiting = false;
    state.cursorId = first.id;
    state.nextScanAt = at + state.scanMs;
    announcements.push(makeAnnouncement(
      'group-resumed',
      `「${displayName(state, groupId)}」恢复可用：从首个可用项「${displayName(state, first.id)}」重新开始扫描；停用期间的扫描边界与提交不补发`,
      { at, groupId, cursorId: first.id }
    ));
    return;
  }

  if (state.cursorId == null || !isAvailable(state, state.cursorId)) {
    const currentId = state.cursorId ?? changedId;
    const curIdx = currentId ? kids.indexOf(currentId) : -1;
    const start = curIdx >= 0 ? curIdx : 0; // 从原位置（含）向后
    const found = findAvailableFrom(state, groupId, start);
    if (found) {
      const fromId = state.cursorId ?? changedId;
      state.cursorId = found.id;
      // 不重置扫描相位：仍按既有边界表推进
      announcements.push(makeAnnouncement(
        'cursor-relocated',
        `已禁用/不可用的高亮项「${displayName(state, fromId)}」不能被提交：从原位置向后寻找下一个可用项 → 「${displayName(state, found.id)}」`,
        { at, groupId, from: fromId, to: found.id, changedId }
      ));
    }
  }
}

function handleUndo(state, at, announcements) {
  const last = state.history[state.history.length - 1];
  if (!last) {
    announcements.push(makeAnnouncement(
      'undo-empty',
      '没有可撤销的已提交叶子：扫描位置与当前高亮保持不变',
      { at }
    ));
    return;
  }
  state.history.pop();
  announcements.push(makeAnnouncement(
    'undo',
    `撤销最近一次提交「${last.text}」（id=${last.id}，seq=${last.seq}）：已从输入文本与历史移除；保留当前扫描位置，不引发新的选择`,
    { at, undone: { id: last.id, text: last.text, seq: last.seq }, historyLength: state.history.length }
  ));
}

/* ------------------------------------------------------------------ */
/* 入口                                                                */
/* ------------------------------------------------------------------ */

function errorResult(scanner, code, message, extra = {}) {
  // 错误不改变会话：state 原样返回（调用方不得持久化）
  return { state: scanner, committed: [], announcements: [], error: { code, message, ...extra } };
}

/**
 * 处理一个事件。纯函数：不修改 scanner。
 * 成功返回 { state, committed, announcements }；
 * 过期/非法返回 { state: scanner, committed: [], announcements: [], error }。
 */
export function dispatch(scanner, event) {
  if (!scanner || typeof scanner !== 'object' || !scanner.nodes) {
    return errorResult(scanner, 'INVALID_SCANNER', 'dispatch: 缺少有效的 scanner 状态（请先用 createScanner）');
  }
  if (!event || typeof event !== 'object') {
    return errorResult(scanner, 'INVALID_EVENT', '事件必须是对象');
  }
  const at = event.at;
  if (typeof at !== 'number' || !Number.isFinite(at) || at < 0) {
    return errorResult(scanner, 'INVALID_EVENT', `event.at 必须是非负有限毫秒数，收到 ${String(at)}`, { at });
  }

  // 过期判定：at < lastAt 才算过期；at === clock 的同刻事件允许按输入顺序处理
  if (at < scanner.clock) {
    return errorResult(scanner, 'STALE_EVENT',
      `过期事件被拒绝：event.at=${at} 小于逻辑时钟 lastAt=${scanner.clock}（同刻 at=${scanner.clock} 仍可处理）`,
      { at, lastAt: scanner.clock });
  }

  if (event.type === 'press' || event.type === 'release') {
    if (event.switch !== 'select' && event.switch !== 'back') {
      return errorResult(scanner, 'INVALID_EVENT', `press/release 事件的 switch 必须是 select 或 back，收到 ${String(event.switch)}`, { at });
    }
  } else if (event.type === 'enable') {
    if (typeof event.id !== 'string' || !event.id) {
      return errorResult(scanner, 'INVALID_EVENT', 'enable 事件需要字符串 id', { at });
    }
    if (typeof event.enabled !== 'boolean') {
      return errorResult(scanner, 'INVALID_EVENT', 'enable 事件的 enabled 必须是布尔值', { at, id: event.id });
    }
    if (!scanner.nodes[event.id]) {
      return errorResult(scanner, 'UNKNOWN_NODE', `enable 事件引用了树中不存在的 id: ${event.id}`, { at, id: event.id });
    }
  } else if (event.type !== 'tick' && event.type !== 'undo') {
    return errorResult(scanner, 'UNKNOWN_EVENT_TYPE', `未知事件类型: ${String(event.type)}（支持 tick/press/release/enable/undo）`, { at });
  }

  // 所有校验通过后再克隆，保证传入状态绝不被修改
  const state = structuredClone(scanner);
  const announcements = [];
  const committed = [];

  // 1) 先推进逻辑时钟（含恰好在 at 的扫描边界）
  advanceClock(state, at, announcements);

  // 2) 再处理事件本身
  switch (event.type) {
    case 'tick':
      // tick 只推进时钟；边界步进已在 advanceClock 完成，这里不额外走步
      break;
    case 'release':
      handleRelease(state, event, at, announcements);
      break;
    case 'press':
      handlePress(state, event, at, announcements, committed);
      break;
    case 'enable':
      handleEnable(state, event, at, announcements);
      break;
    case 'undo':
      handleUndo(state, at, announcements);
      break;
    default:
      // 理论不可达（前面已校验）
      return errorResult(scanner, 'UNKNOWN_EVENT_TYPE', `未知事件类型: ${String(event.type)}`, { at });
  }

  return { state, committed, announcements };
}

/* ------------------------------------------------------------------ */
/* 页面只读视图                                                        */
/* ------------------------------------------------------------------ */

function clamp01(x) {
  return Math.max(0, Math.min(1, x));
}

/**
 * 生成 UI 所需的扁平视图。now 默认为状态时钟；页面可用客户端实时时钟
 * 驱动扫描进度条。
 */
export function getView(state, now = state.clock) {
  const groupId = currentGroupId(state);
  const groupNode = state.nodes[groupId];
  const items = groupNode.children.map((id) => {
    const n = state.nodes[id];
    const effectiveEnabled = isEffectiveEnabled(state, id);
    const available = isAvailable(state, id);
    return {
      id,
      label: n.label,
      kind: n.kind,
      text: n.text,
      ownEnabled: ownEnabled(state, id),
      effectiveEnabled,
      available,
      highlighted: id === state.cursorId,
      depth: n.depth,
    };
  });
  const cursor = state.cursorId ? items.find((item) => item.id === state.cursorId) ?? null : null;
  const progress = state.waiting || state.nextScanAt == null
    ? 0
    : clamp01((now - (state.nextScanAt - state.scanMs)) / state.scanMs);

  return {
    version: state.version,
    clock: state.clock,
    scanMs: state.scanMs,
    debounceMs: state.debounceMs,
    rootId: state.rootId,
    currentGroupId: groupId,
    currentGroupLabel: displayName(state, groupId),
    path: state.path.map((id) => ({ id, label: displayName(state, id) })),
    items,
    cursorId: state.cursorId,
    cursor,
    waiting: state.waiting,
    nextScanAt: state.nextScanAt,
    scanProgress: progress,
    held: { select: state.held.select === true, back: state.held.back === true },
    lastAcceptedAt: { ...state.lastAcceptedAt },
    history: state.history.map((h) => ({ ...h })),
    output: state.history.map((h) => h.text).join(''),
    canUndo: state.history.length > 0,
    nodeOrder: Object.keys(state.nodes),
    nodes: Object.fromEntries(Object.values(state.nodes).map((n) => [n.id, {
      id: n.id, label: n.label, kind: n.kind, text: n.text,
      enabled: n.enabled, parentId: n.parentId, children: [...n.children], depth: n.depth,
      ownEnabled: ownEnabled(state, n.id), effectiveEnabled: isEffectiveEnabled(state, n.id),
      available: isAvailable(state, n.id),
    }])),
    overrides: { ...state.overrides },
  };
}
