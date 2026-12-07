// src/core.mjs
// 纯函数的部分暂存计划器：精确行 token LCS 分块 + 块级 stage/unstage 重建。
// 不依赖 Node API、不碰 Git/文件系统，可直接被浏览器页面以 ES module 导入。
//
// 约定：
//   - head/index/worktree 三个快照均为 UTF-8 文本 string，或 null（文件不存在）。
//     空字符串 "" 表示“文件存在但为空”，与 null 严格区分。
//   - 行 token 保留行终止符：按 '\n' 切分且把 '\n' 留在 token 末尾，
//     因此 "a\r\n" 是一个完整 token（CRLF 被保留），末行无 '\n' 时整体成为最后一个 token。
//   - LCS 使用前缀 DP；回溯时在同分（最优）分支上优先消费旧侧删除，再处理新侧插入。
//   - 连续的非 equal 操作合并为一个 change block；块按旧侧顺序从 0 编号。
//     显示用的 equal 上下文行不属于任何块，也不能被选择。

export const MAX_LINES = 200;

/**
 * 把文本切成保留行终止符的精确行 token。
 * @param {string|null} text
 * @returns {string[]}
 */
export function splitLineTokens(text) {
  if (text === null || text === undefined) return [];
  const tokens = [];
  let start = 0;
  for (let i = 0; i < text.length; i += 1) {
    if (text.charCodeAt(i) === 10) { // '\n'
      tokens.push(text.slice(start, i + 1));
      start = i + 1;
    }
  }
  if (start < text.length) tokens.push(text.slice(start));
  return tokens;
}

/**
 * 计算 oldText -> newText 的 LCS 编辑脚本与变更块。
 * @returns {{oldTokens:string[], newTokens:string[], ops:Array<object>, blocks:Array<Block>}}
 */
export function computeDiff(oldText, newText) {
  const oldTokens = splitLineTokens(oldText);
  const newTokens = splitLineTokens(newText);
  const n = oldTokens.length;
  const m = newTokens.length;

  // 前缀 LCS 长度表 dp[i][j] = oldTokens[0..i-1] 与 newTokens[0..j-1] 的 LCS 长度。
  const dp = Array.from({ length: n + 1 }, () => new Uint32Array(m + 1));
  for (let i = 1; i <= n; i += 1) {
    const row = dp[i];
    const prev = dp[i - 1];
    const a = oldTokens[i - 1];
    for (let j = 1; j <= m; j += 1) {
      if (a === newTokens[j - 1]) {
        row[j] = prev[j - 1] + 1;
      } else {
        row[j] = Math.max(prev[j], row[j - 1]);
      }
    }
  }

  // 回溯生成从旧侧到新侧的操作（先按逆序收集，最后 reverse）。
  // 分支顺序体现平局规则：匹配（唯一最优）> 旧侧删除（同分优先）> 新侧插入。
  const reversedOps = [];
  let i = n;
  let j = m;
  while (i > 0 || j > 0) {
    if (i > 0 && j > 0 && oldTokens[i - 1] === newTokens[j - 1] && dp[i][j] === dp[i - 1][j - 1] + 1) {
      reversedOps.push({ kind: 'equal', oldIndex: i - 1, newIndex: j - 1, token: oldTokens[i - 1], blockId: null });
      i -= 1;
      j -= 1;
    } else if (i > 0 && dp[i][j] === dp[i - 1][j]) {
      // 消费旧侧删除；与插入分支同分时这里先命中。
      reversedOps.push({ kind: 'delete', oldIndex: i - 1, token: oldTokens[i - 1], blockId: null });
      i -= 1;
    } else {
      // 新侧插入。
      reversedOps.push({ kind: 'insert', newIndex: j - 1, token: newTokens[j - 1], blockId: null });
      j -= 1;
    }
  }
  const ops = reversedOps.reverse();

  // 最大连续非 equal 操作形成一个块。
  const blocks = [];
  for (let k = 0; k < ops.length; ) {
    if (ops[k].kind === 'equal') {
      k += 1;
      continue;
    }
    const id = blocks.length;
    const group = [];
    while (k < ops.length && ops[k].kind !== 'equal') {
      ops[k].blockId = id;
      group.push(ops[k]);
      k += 1;
    }
    const deletes = group.filter((op) => op.kind === 'delete');
    const inserts = group.filter((op) => op.kind === 'insert');
    const oldLines = deletes.map((op) => op.token);
    const newLines = inserts.map((op) => op.token);

    let oldStart;
    let oldEnd;
    if (deletes.length > 0) {
      oldStart = Math.min(...deletes.map((op) => op.oldIndex));
      oldEnd = Math.max(...deletes.map((op) => op.oldIndex)) + 1;
    } else {
      // 纯插入：旧侧位置是该间隙之前已消费的旧 token 数（取后随 equal 的旧下标，或 n）。
      const nextEqual = ops[k] && ops[k].kind === 'equal' ? ops[k] : ops.slice(k).find((op) => op.kind === 'equal');
      oldStart = oldEnd = nextEqual ? nextEqual.oldIndex : n;
    }

    let newStart;
    let newEnd;
    if (inserts.length > 0) {
      newStart = Math.min(...inserts.map((op) => op.newIndex));
      newEnd = Math.max(...inserts.map((op) => op.newIndex)) + 1;
    } else {
      const nextEqual = ops[k] && ops[k].kind === 'equal' ? ops[k] : ops.slice(k).find((op) => op.kind === 'equal');
      newStart = newEnd = nextEqual ? nextEqual.newIndex : m;
    }

    const type = oldLines.length > 0 && newLines.length > 0
      ? 'replace'
      : oldLines.length > 0 ? 'delete' : 'insert';

    blocks.push({
      id,
      type,
      // 半开 token 下标区间；纯插入/纯删除时对应侧的 Start===End 表示间隙位置。
      oldStart,
      oldEnd,
      newStart,
      newEnd,
      // 1-based 行号（token 即行，含无终止符的末行）。
      oldLineStart: oldLines.length > 0 ? oldStart + 1 : null,
      oldLineEnd: oldLines.length > 0 ? oldEnd : null,
      newLineStart: newLines.length > 0 ? newStart + 1 : null,
      newLineEnd: newLines.length > 0 ? newEnd : null,
      // 精确 token（保留行终止符）及其拼接文本。
      oldLines,
      newLines,
      oldText: oldLines.join(''),
      newText: newLines.join(''),
    });
  }

  return { oldTokens, newTokens, ops, blocks };
}

/** 只取块列表（每次调用都会重新编号）。 */
export function computeBlocks(oldText, newText) {
  return computeDiff(oldText, newText).blocks;
}

function rejected(errors) {
  // 拒绝时不产生新计划：index 为 null、两侧块为空，调用方必须先检查 errors。
  return { index: null, staged: [], remaining: [], errors };
}

/**
 * 构造一次部分暂存计划。
 *
 * direction:
 *   'stage'   —— 差异基底是 index -> worktree；只把 selectedBlocks 对应的块写入新 index。
 *   'unstage' —— 差异基底是 HEAD -> index；只撤回 selectedBlocks 对应的块，其余已暂存改动保留。
 *
 * @param {{head:string|null, index:string|null, worktree:string|null,
 *          direction:'stage'|'unstage', selectedBlocks:number[]}} input
 * @returns {{index:string|null, staged:Array, remaining:Array, errors:string[]}}
 */
export function makeStagePlan(input) {
  if (!input || typeof input !== 'object') {
    return rejected(['INVALID_INPUT: expected an object with head/index/worktree/direction/selectedBlocks']);
  }
  const { head, index, worktree, direction, selectedBlocks } = input;
  const errors = [];

  for (const [name, value] of [['head', head], ['index', index], ['worktree', worktree]]) {
    if (value !== null && typeof value !== 'string') {
      errors.push(`INVALID_SNAPSHOT: ${name} must be a UTF-8 string or null (missing)`);
    }
  }
  if (direction !== 'stage' && direction !== 'unstage') {
    errors.push(`INVALID_DIRECTION: direction must be 'stage' or 'unstage', got ${JSON.stringify(direction)}`);
  }
  if (!Array.isArray(selectedBlocks)) {
    errors.push('SELECTED_BLOCKS_MUST_BE_ARRAY: selectedBlocks must be an array of block ids');
  }
  if (errors.length > 0) return rejected(errors);

  // 200 行上限：避免对无限尺寸输入承担二次 LCS 负担。
  for (const [name, value] of [['head', head], ['index', index], ['worktree', worktree]]) {
    const lineCount = splitLineTokens(value).length;
    if (lineCount > MAX_LINES) {
      errors.push(`LINE_LIMIT_EXCEEDED: ${name} has ${lineCount} lines; maximum supported is ${MAX_LINES}`);
    }
  }
  if (errors.length > 0) return rejected(errors);

  // stage 的编辑基底是 index→worktree；unstage 的编辑基底是 HEAD→index。
  const baseOld = direction === 'stage' ? index : head;
  const baseNew = direction === 'stage' ? worktree : index;
  const diff = computeDiff(baseOld, baseNew);
  const blockCount = diff.blocks.length;

  const selected = new Set();
  for (const rawId of selectedBlocks) {
    if (typeof rawId !== 'number' || !Number.isInteger(rawId) || rawId < 0) {
      errors.push(`INVALID_BLOCK_ID: block id must be a non-negative integer, got ${JSON.stringify(rawId)}`);
      continue;
    }
    if (selected.has(rawId)) {
      errors.push(`DUPLICATE_BLOCK: block ${rawId} appears more than once in selectedBlocks`);
      continue;
    }
    selected.add(rawId);
    if (rawId >= blockCount) {
      errors.push(`BLOCK_OUT_OF_RANGE: block ${rawId} is out of range for ${direction} diff (${blockCount} blocks numbered 0..${blockCount - 1})`);
    }
  }
  if (errors.length > 0) return rejected(errors);

  const newIndex = rebuildIndex({ input, direction, diff, selected });

  // 每次操作后都从新 index 重算两侧；旧块编号绝不继续应用。
  const staged = computeBlocks(head, newIndex);
  const remaining = computeBlocks(newIndex, worktree);

  return { index: newIndex, staged, remaining, errors: [] };
}

/**
 * 按选择把编辑脚本重建为新的 index 快照。
 * 块是“整段选择”：选中的块取目标侧 token，未选中的块保留基底侧 token；
 * equal 锚点两侧相同，直接保留。
 */
function rebuildIndex({ input, direction, diff, selected }) {
  // 空选择 = 不改动 index，原样返回（保留 null 与 "" 的区别）。
  if (selected.size === 0) return input.index;

  const parts = [];
  let k = 0;
  while (k < diff.ops.length) {
    const op = diff.ops[k];
    if (op.kind === 'equal') {
      parts.push(op.token);
      k += 1;
      continue;
    }
    const blockId = op.blockId;
    const block = diff.blocks[blockId];
    // stage：选中块采用 worktree(新) 侧，未选中保留 index(旧) 侧。
    // unstage：选中块撤回为 HEAD(旧) 侧，未选中保留 index(新) 侧。
    const takeNewSide = direction === 'stage' ? selected.has(blockId) : !selected.has(blockId);
    parts.push(...(takeNewSide ? block.newLines : block.oldLines));
    while (k < diff.ops.length && diff.ops[k].blockId === blockId) k += 1;
  }

  const text = parts.join('');
  if (text.length > 0) return text;

  // 重建结果没有任何行 token：此时整个文档就是唯一一个被选中的整块，
  // 必须沿用所朝向快照的“存在性”——null=不存在（从索引移除条目），""=存在但为空（空 blob）。
  return direction === 'stage' ? input.worktree : input.head;
}

export default { makeStagePlan, computeBlocks, computeDiff, splitLineTokens, MAX_LINES };
