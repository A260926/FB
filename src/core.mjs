// src/core.mjs
// 多尺码针织说明校对原型 —— 纯 Node 内置 ESM 试算核心。
//
// 记号语言（自造有限语言，不解释任何现实品牌缩写）：
//   k / p   消费 1 针，产出 1 个新身份针
//   yo      不消费，产出 1 个新身份针
//   dec2    消费 2 针，产出 1 个新身份针（记录两个来源）
//   sl      消费 1 针并把同一身份原样移入输出
//   repeat  { count: 正整数, ops: [...] }  按次数展开，展开实例保留源码路径与迭代序号
//   size    { cases: { [size]: [...] } }   按请求尺码选择子列表
//   turn    只允许作为某一行最外层 ops 的最后一条；结束本行并反转方向
//
// 行几何模型（严格按任务语义）：
//   整条针床是一条有序线性针列 line（物理左→右）。每个行边界保存
//   { direction, anchorIndex }：direction 是下一行遍历方向（1=左→右，-1=右→左），
//   anchorIndex 是下一行冻结序列在 line 中的起点针下标。
//   行开始时冻结“从 anchor 沿 direction 走到物理边缘”的连续针身份序列 frozen；
//   消费操作只能按顺序从 frozen 头部取针；本行新产出的针进入 worked，绝不回灌冻结队列。
//   普通行必须耗尽 frozen，否则记 UNDERCONSUMED；turn 行允许剩余（短行），
//   并把边界移动到本次遍历的前端、反转方向，使下一短行沿反向穿过刚形成的针段，
//   之后的完整行沿新方向走到边缘时会把先前保留区重新纳入，而不是凭空增针。

export const OP_TYPES = Object.freeze(['k', 'p', 'yo', 'dec2', 'sl', 'repeat', 'size', 'turn']);

// 每种原语操作消费的起始针数（yo 不消费）。
export const CONSUME_ARITY = Object.freeze({ k: 1, p: 1, sl: 1, dec2: 2, yo: 0 });

/** 把路径段数组格式化成可读的 operationPath 字符串，如 rows[0].ops[0].cases.S[0].ops[1]。 */
export function formatPath(path) {
  let out = '';
  path.forEach((seg, i) => {
    if (typeof seg === 'number') {
      out += `[${seg}]`;
    } else if (/^[A-Za-z_$][A-Za-z0-9_$]*$/.test(String(seg))) {
      out += i === 0 ? String(seg) : `.${seg}`;
    } else {
      out += `[${JSON.stringify(String(seg))}]`;
    }
  });
  return out;
}

/** 按路径数组从根对象取节点（测试与编辑器定位共用）。 */
export function resolvePath(root, path) {
  let cur = root;
  for (const seg of path) {
    if (cur === null || cur === undefined) return undefined;
    cur = cur[seg];
  }
  return cur;
}

class RowAbort extends Error {
  constructor(error) {
    super(error.message);
    this.name = 'RowAbort';
    this.error = error;
  }
}

/**
 * 试算一个尺码。
 * @param {{castOn: Record<string, number>, rows: Array<{id?: string, ops: any[]}>}} pattern
 * @param {string} size
 * @returns {{rows: any[], errors: any[], size: string, castOnCount: number|null, line: string[], stitches: object, ok: boolean}}
 */
export function simulatePattern(pattern, size) {
  if (!pattern || typeof pattern !== 'object' || Array.isArray(pattern)) {
    throw new TypeError('simulatePattern(pattern, size): pattern 必须是 { castOn, rows } 对象');
  }

  const errors = [];
  const rows = [];
  const stitchMeta = new Map();
  let stitchSeq = 0;
  const nextStitchId = () => `st-${++stitchSeq}`;

  const castOnTable = pattern.castOn && typeof pattern.castOn === 'object' && !Array.isArray(pattern.castOn)
    ? pattern.castOn
    : {};
  const castOnCount = Number(castOnTable[size]);

  if (!Number.isInteger(castOnCount) || castOnCount <= 0) {
    return {
      size,
      castOnCount: null,
      rows,
      errors: [
        {
          code: 'UNKNOWN_SIZE',
          message: `尺码 ${JSON.stringify(size)} 在 pattern.castOn 中没有正整数初始针数（实际值：${JSON.stringify(castOnTable[size])}）`,
          rowId: null,
          rowIndex: null,
          operationPath: `castOn[${JSON.stringify(size)}]`,
          path: ['castOn', size],
          iterations: [],
        },
      ],
      line: [],
      stitches: {},
      ok: false,
    };
  }

  // 初始 castOn 针：每针有内部稳定身份 cast-0..cast-N-1。
  let line = [];
  for (let i = 0; i < castOnCount; i += 1) {
    const id = `cast-${i}`;
    stitchMeta.set(id, { id, kind: 'castOn', sources: [], rowIndex: -1, operationPath: 'castOn' });
    line.push(id);
  }

  // 行边界状态：初始方向左→右，锚点在最左端。
  let direction = 1;
  let anchorIndex = 0;

  const rowNodes = Array.isArray(pattern.rows) ? pattern.rows : [];
  rowNodes.forEach((rowNode, rowIndex) => {
    const rowId = rowNode && typeof rowNode.id === 'string' && rowNode.id
      ? rowNode.id
      : `row-${rowIndex + 1}`;

    const outcome = executeRow({
      rowNode,
      rowIndex,
      rowId,
      startLine: line,
      direction,
      anchorIndex,
      size,
      stitchMeta,
      nextStitchId,
    });

    rows.push(outcome.record);
    errors.push(...outcome.errors);

    // 只有零错误的完整行才提交新的针列与边界；错误行保留其逐步轨迹供查看，
    // 后续行从最近一个完整成功行的状态继续解释，避免错误位置串到新操作上。
    if (outcome.committed) {
      line = outcome.lineAfter;
      direction = outcome.directionAfter;
      anchorIndex = outcome.anchorAfter;
    }
  });

  return {
    size,
    castOnCount,
    rows,
    errors,
    ok: errors.length === 0,
    line,
    stitches: Object.fromEntries(stitchMeta),
    summary: { rowCount: rows.length, errorCount: errors.length },
  };
}

/** 对所有 castOn 中定义的尺码分别试算（服务保存版本时使用）。 */
export function simulateAllSizes(pattern, sizes) {
  const list = Array.isArray(sizes) && sizes.length > 0
    ? sizes
    : Object.keys(pattern?.castOn ?? {});
  const out = {};
  for (const size of list) out[size] = simulatePattern(pattern, size);
  return out;
}

function executeRow(env) {
  const {
    rowNode, rowIndex, rowId, startLine, direction: rowDir, anchorIndex: startAnchor,
    size, stitchMeta, nextStitchId,
  } = env;

  const rowErrors = [];
  const operations = [];
  const activeIterations = []; // 当前嵌套 repeat 的迭代链

  const makeError = (code, message, pathArr, extra = {}) => ({
    code,
    message,
    rowId,
    rowIndex,
    operationPath: formatPath(pathArr),
    path: pathArr.slice(),
    iterations: activeIterations.map((x) => ({ ...x })),
    ...extra,
  });

  const abort = (error) => {
    throw new RowAbort(error);
  };

  const record = {
    id: rowId,
    rowIndex,
    rowPath: ['rows', rowIndex],
    operationPath: formatPath(['rows', rowIndex]),
    direction: rowDir, // 本行实际遍历方向：1=L→R，-1=R→L
    directionLabel: rowDir === 1 ? 'ltr' : 'rtl',
    directionArrow: rowDir === 1 ? '→' : '←',
    turn: false,
    status: 'ok', // 'ok' | 'error'
    inputCount: startLine.length,
    outputCount: null,
    unworkedCount: null,
    consumedIdentityCount: 0,
    yoCount: 0,
    dec2Count: 0,
    frozen: [],        // 行开始冻结的可消费身份，按遍历方向排序
    frozenPhysical: [],// 同一序列按物理左→右排序
    frozenCount: 0,
    reserved: [],      // 行开始时在冻结段之外、另一侧暂不可达的针（物理顺序）
    anchorIndexAtStart: startAnchor,
    operations,
    error: null,
    lineAfter: null,
    anchorAfter: null,
    directionAfter: rowDir,
  };

  // ---- 行节点结构校验 ----
  if (!rowNode || typeof rowNode !== 'object' || Array.isArray(rowNode)) {
    const err = makeError('INVALID_ROW', `rows[${rowIndex}] 必须是包含 id 与 ops 的对象`, ['rows', rowIndex]);
    rowErrors.push(err);
    record.status = 'error';
    record.error = err;
    record.unworkedCount = 0;
    record.outputCount = startLine.length;
    return { record, errors: rowErrors, committed: false, lineAfter: startLine, directionAfter: rowDir, anchorAfter: startAnchor };
  }
  if (!Array.isArray(rowNode.ops)) {
    const err = makeError('ROW_OPS_MISSING', `行 ${rowId} 的 ops 必须是操作列表`, ['rows', rowIndex, 'ops']);
    rowErrors.push(err);
    record.status = 'error';
    record.error = err;
    record.unworkedCount = startLine.length;
    record.outputCount = startLine.length;
    record.frozen = startLine.slice();
    record.frozenPhysical = startLine.slice();
    record.frozenCount = startLine.length;
    return { record, errors: rowErrors, committed: false, lineAfter: startLine, directionAfter: rowDir, anchorAfter: startAnchor };
  }

  // ---- 行开始：冻结该方向可消费的针身份序列 ----
  const a = startLine.length === 0 ? 0 : Math.min(Math.max(startAnchor, 0), startLine.length - 1);
  let frozenQueue; // 遍历顺序的冻结队列
  let prefixIds = []; // rowDir=1 时锚点左侧、本行不可达的保留区
  let suffixIds = []; // rowDir=-1 时锚点右侧、本行不可达的保留区
  if (rowDir === 1) {
    frozenQueue = startLine.slice(a);
    prefixIds = startLine.slice(0, a);
  } else {
    frozenQueue = startLine.slice(0, a + 1).reverse();
    suffixIds = startLine.slice(a + 1);
  }
  record.frozen = frozenQueue.slice();
  record.frozenPhysical = rowDir === 1 ? frozenQueue.slice() : frozenQueue.slice().reverse();
  record.frozenCount = frozenQueue.length;
  record.reserved = rowDir === 1 ? prefixIds.slice() : suffixIds.slice();

  // ---- 执行期可变状态 ----
  let ptr = 0;                 // frozenQueue 已消费前缀长度（按针数）
  const worked = [];           // 本行产出段，按遍历/产出顺序的身份 id（sl 为原身份）
  const consumedIds = [];      // 本行成功消费过的起始针身份（按消费顺序）
  const consumedSet = new Set();
  let turned = false;
  let seq = 0;

  const brief = (id) => {
    const meta = stitchMeta.get(id);
    return meta ? { ...meta } : { id, kind: 'unknown', sources: [] };
  };

  // 按当前进度投影出“此刻针床的物理顺序”，供逐步视图渲染。
  const provisionalLine = () => {
    const rest = frozenQueue.slice(ptr); // 尚未消费的冻结尾段（遍历顺序）
    if (rowDir === 1) return [...prefixIds, ...worked, ...rest];
    return [...rest.reverse(), ...worked.slice().reverse(), ...suffixIds];
  };

  const needleSnapshot = () => ({
    direction: rowDir,
    anchorIndex: a,
    line: provisionalLine().map(brief),
    frozenOrder: frozenQueue.slice(),
    consumedOrder: consumedIds.slice(),
    worked: worked.slice(),
    frozenPointer: ptr,
    turned,
  });
  // 行首快照：没有展开步骤的行（如空 ops / 结构错误）也能渲染针床。
  record.needleStart = needleSnapshot();

  const iterationChain = () => activeIterations.map((x) => ({ ...x }));

  const pushStep = (fields) => {
    const step = {
      seq: seq += 1,
      ok: true,
      type: null,
      operationPath: null,
      path: [],
      iterations: iterationChain(),
      consumes: [],
      produces: [],
      ...fields,
      needle: needleSnapshot(),
    };
    operations.push(step);
    return step;
  };

  // ---- AST 递归展开（不做字符串替换，每个出现都带源码路径）----
  const runOps = (ops, pathArr, topLevel) => {
    ops.forEach((node, i) => {
      runNode(node, pathArr.concat(i), {
        topLevel,
        isLastTopLevel: topLevel && i === ops.length - 1,
      });
    });
  };

  const runNode = (node, pathArr, ctx) => {
    const type = node && typeof node === 'object' ? node.type : undefined;

    if (type === 'repeat') return runRepeat(node, pathArr);
    if (type === 'size') return runSize(node, pathArr);
    if (type === 'turn') return runTurn(node, pathArr, ctx);
    if (type === 'k' || type === 'p' || type === 'yo' || type === 'dec2' || type === 'sl') {
      return runPrimitive(node, pathArr);
    }
    throw new RowAbort(makeError(
      'UNKNOWN_OP',
      `未知操作类型 ${JSON.stringify(type)}；只支持 k/p/yo/dec2/sl/repeat/size/turn`,
      pathArr,
    ));
  };

  const runRepeat = (node, pathArr) => {
    const count = node.count;
    if (!Number.isInteger(count) || count <= 0) {
      throw new RowAbort(makeError(
        'INVALID_REPEAT_COUNT',
        `repeat.count 必须是正整数，实际为 ${JSON.stringify(count)}`,
        pathArr.concat('count'),
        { repeatCount: count },
      ));
    }
    if (!Array.isArray(node.ops)) {
      throw new RowAbort(makeError(
        'INVALID_REPEAT_OPS',
        `repeat 节点（${formatPath(pathArr)}）缺少操作列表 ops`,
        pathArr.concat('ops'),
      ));
    }
    const repeatPathText = formatPath(pathArr);
    for (let iteration = 1; iteration <= count; iteration += 1) {
      activeIterations.push({ operationPath: repeatPathText, count, iteration });
      try {
        runOps(node.ops, pathArr.concat('ops'), false);
      } finally {
        activeIterations.pop();
      }
    }
    return undefined;
  };

  const runSize = (node, pathArr) => {
    const cases = node.cases;
    if (!cases || typeof cases !== 'object' || Array.isArray(cases) || !Array.isArray(cases[size])) {
      throw new RowAbort(makeError(
        'SIZE_CASE_MISSING',
        `size 节点（${formatPath(pathArr)}）没有为尺码 ${JSON.stringify(size)} 提供操作列表`,
        pathArr.concat('cases'),
        { requestedSize: size },
      ));
    }
    runOps(cases[size], pathArr.concat('cases', size), false);
    return undefined;
  };

  const runTurn = (node, pathArr, ctx) => {
    if (!ctx.topLevel || !ctx.isLastTopLevel) {
      throw new RowAbort(makeError(
        'TURN_NOT_LAST',
        'turn 只允许作为一行最外层 ops 的最后一条操作；不能放在 repeat/size 子列表中，其后也不能再有操作',
        pathArr,
      ));
    }
    turned = true;
    pushStep({
      type: 'turn',
      operationPath: formatPath(pathArr),
      path: pathArr.slice(),
      turn: true,
    });
    return undefined;
  };

  const runPrimitive = (node, pathArr) => {
    const type = node.type;
    const arity = CONSUME_ARITY[type];
    const opPath = formatPath(pathArr);
    const available = frozenQueue.length - ptr;

    // 原子消费检查：不足则该操作不生效，保留上一成功步骤的状态快照。
    if (arity > available) {
      const error = makeError(
        'OVERCONSUMED',
        `操作 ${type}（${opPath}）需要消费 ${arity} 针，但本行冻结序列只剩 ${available} 针可消费`,
        pathArr,
        { required: arity, available, frozenRemaining: frozenQueue.slice(ptr) },
      );
      operations.push({
        seq: seq += 1,
        ok: false,
        type,
        operationPath: opPath,
        path: pathArr.slice(),
        iterations: iterationChain(),
        consumes: frozenQueue.slice(ptr, ptr + arity),
        produces: [],
        error,
        needle: needleSnapshot(),
      });
      throw new RowAbort(error);
    }

    const consumed = frozenQueue.slice(ptr, ptr + arity);
    for (const id of consumed) {
      if (consumedSet.has(id)) {
        throw new RowAbort(makeError(
          'DOUBLE_CONSUME',
          `针身份 ${id} 在同一行被消费两次`,
          pathArr,
          { duplicateId: id },
        ));
      }
    }

    ptr += arity;
    consumed.forEach((id) => {
      consumedIds.push(id);
      consumedSet.add(id);
    });
    record.consumedIdentityCount += arity;

    let produces = [];
    if (type === 'sl') {
      // sl：同一身份原样进入输出段，不产生新身份。
      const id = consumed[0];
      produces = [{ id, kind: 'sl', preserved: true, sources: [] }];
      worked.push(id);
    } else if (type === 'yo') {
      const id = nextStitchId();
      stitchMeta.set(id, { id, kind: 'yo', sources: [], rowIndex, operationPath: opPath });
      produces = [{ id, kind: 'yo', sources: [] }];
      worked.push(id);
      record.yoCount += 1;
    } else if (type === 'dec2') {
      const id = nextStitchId();
      stitchMeta.set(id, { id, kind: 'dec2', sources: consumed.slice(), rowIndex, operationPath: opPath });
      produces = [{ id, kind: 'dec2', sources: consumed.slice() }];
      worked.push(id);
      record.dec2Count += 1;
    } else {
      // k / p：消费一针，产出一个带来源的新身份。
      const id = nextStitchId();
      stitchMeta.set(id, { id, kind: type, sources: [consumed[0]], rowIndex, operationPath: opPath });
      produces = [{ id, kind: type, sources: [consumed[0]] }];
      worked.push(id);
    }

    return pushStep({
      type,
      operationPath: opPath,
      path: pathArr.slice(),
      consumes: consumed.slice(),
      produces,
    });
  };

  // ---- 执行整行 ----
  let aborted = null;
  try {
    runOps(rowNode.ops, ['rows', rowIndex, 'ops'], true);
  } catch (err) {
    if (err instanceof RowAbort) aborted = err.error;
    else throw err;
  }

  // 行结束时的物理针列投影。
  const lineAfter = rowDir === 1
    ? [...prefixIds, ...worked, ...frozenQueue.slice(ptr)]
    : [...frozenQueue.slice(ptr).reverse(), ...worked.slice().reverse(), ...suffixIds];

  record.outputCount = lineAfter.length;
  record.unworkedCount = record.inputCount - record.consumedIdentityCount;
  record.lineAfter = lineAfter;

  if (aborted) {
    record.status = 'error';
    record.error = aborted;
    rowErrors.push(aborted);
    return {
      record,
      errors: rowErrors,
      committed: false,
      lineAfter: startLine, // 错误行不提交，全局状态回退到本行开始前
      directionAfter: rowDir,
      anchorAfter: startAnchor,
    };
  }

  record.turn = turned;

  // 普通行必须耗尽本行该方向冻结的可消费序列；turn 行允许剩余（短行保留区）。
  if (!turned && ptr < frozenQueue.length) {
    const remainingIds = frozenQueue.slice(ptr);
    const err = makeError(
      'UNDERCONSUMED',
      `普通行 ${rowId} 的操作只消费了 ${ptr} 针，冻结序列还剩 ${remainingIds.length} 针未消费；请补足操作或改用 turn 结束短行`,
      ['rows', rowIndex, 'ops'],
      { remainingCount: remainingIds.length, remainingIds },
    );
    record.status = 'error';
    record.error = err;
    rowErrors.push(err);
    return {
      record,
      errors: rowErrors,
      committed: false, // 平衡错误同样不提交，保证后续行从完整状态继续
      lineAfter: startLine,
      directionAfter: rowDir,
      anchorAfter: startAnchor,
    };
  }

  // ---- 计算下一行边界 ----
  let directionAfter = rowDir;
  let anchorAfter;
  if (!turned) {
    // 完整普通行：方向不变，锚点回到该方向的起边，下一行冻结整幅针列。
    anchorAfter = rowDir === 1 ? 0 : Math.max(0, lineAfter.length - 1);
  } else if (worked.length === 0) {
    // 只有 turn、没有任何产出：边界未移动。
    anchorAfter = Math.min(a, Math.max(0, lineAfter.length - 1));
    directionAfter = -rowDir;
  } else if (rowDir === 1) {
    // 新方向为 -1；下一冻结从本次遍历前端（worked 最后一个产出，位于 U 之前）起向左到边缘。
    directionAfter = -1;
    anchorAfter = prefixIds.length + worked.length - 1;
  } else {
    // 新方向为 +1；新针列 = reverse(U) + reverse(worked) + suffix，
    // 锚点取 reverse(worked) 的第一个元素（= worked 最后一个产出）。
    directionAfter = 1;
    anchorAfter = frozenQueue.length - ptr; // U.length
  }
  anchorAfter = Math.min(Math.max(anchorAfter, 0), Math.max(0, lineAfter.length - 1));
  record.directionAfter = directionAfter;
  record.anchorAfter = anchorAfter;

  return {
    record,
    errors: rowErrors,
    committed: true,
    lineAfter,
    directionAfter,
    anchorAfter,
  };
}
