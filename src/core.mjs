// src/core.mjs
// 锁页剧本 (locked-page screenplay) layout model.
//
// 公开排版模型（见 INPUTS.md）：
//   - 每个 Unicode 标量算一格；不使用浏览器字体量测，也不使用 Unicode 宽度表。
//   - 文本先按 LF 拆逻辑行，再按 columns 把每个逻辑行硬折成最长 columns 格的行。
//   - 每个 window 是已锁定的基准页窗口，只允许向自己的 A..Z 字母续页溢出，
//     绝不把后窗内容提前补空，也不把前窗溢出推到后窗原页。
//   - 所有标记（人物行 / (CONT'D) / (MORE) / OMITTED）都占 pageRows 正文预算。
//
// 本模块只使用 Node 内置能力；浏览器端 public/app.js 直接 import 同一份实现。

export const LIMITS = Object.freeze({
  columnsMin: 16,
  columnsMax: 40,
  pageRowsMin: 5,
  pageRowsMax: 20,
  windowsMin: 1,
  windowsMax: 8,
  blocksPerWindowMax: 16,
  maxTextScalars: 4096,
  continuationMax: 26, // 续页标签 A..Z
  contSuffixLength: 9, // " (CONT'D)" 的标量数
});

const CONT_SUFFIX = " (CONT'D)";
const MORE_TEXT = '(MORE)';
const OMITTED_TEXT = 'OMITTED';

/** 统计字符串的 Unicode 标量数（不是 UTF-16 代码单元数）。 */
export function scalarLength(text) {
  let n = 0;
  // for...of 按码点迭代；未配对代理项会作为 D800..DFFF 的孤立码点出现。
  // 输入校验已拒绝未配对代理项，这里对合法字符串即标量数。
  // eslint-disable-next-line no-unused-vars
  for (const _ch of text) n += 1;
  return n;
}

/**
 * 硬折行：先按 LF 分逻辑行，再按 Unicode 标量序列切成最长 columns 的片段。
 * 空逻辑行产生一个 '' 行；末尾 LF 保留末尾空行；不折叠空格、不按词折行。
 * 返回的数组下标就是该块正文的 lineIndex。
 */
export function wrapHard(text, columns) {
  const out = [];
  for (const logicalLine of text.split('\n')) {
    const scalars = Array.from(logicalLine); // 按码点切分（代理对合并为一个元素）
    if (scalars.length === 0) {
      out.push('');
      continue;
    }
    for (let i = 0; i < scalars.length; i += columns) {
      out.push(scalars.slice(i, i + columns).join(''));
    }
  }
  return out;
}

export function escapeHtml(value) {
  return String(value ?? '')
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;')
    .replaceAll("'", '&#39;');
}

function isPlainObject(v) {
  return v !== null && typeof v === 'object' && !Array.isArray(v);
}

/**
 * 完整校验输入。返回 errors 数组；每项 {path, message}，path 明确到字段/下标。
 * 只校验、不修改输入。
 */
export function validateInput(input) {
  const errors = [];

  if (!isPlainObject(input)) {
    return [{ path: '$', message: '输入必须是对象 {columns, pageRows, windows}' }];
  }

  const { columns, pageRows, windows } = input;

  if (!Number.isInteger(columns) || columns < LIMITS.columnsMin || columns > LIMITS.columnsMax) {
    errors.push({ path: 'columns', message: `columns 必须是 ${LIMITS.columnsMin}..${LIMITS.columnsMax} 的整数` });
  }
  if (!Number.isInteger(pageRows) || pageRows < LIMITS.pageRowsMin || pageRows > LIMITS.pageRowsMax) {
    errors.push({ path: 'pageRows', message: `pageRows 必须是 ${LIMITS.pageRowsMin}..${LIMITS.pageRowsMax} 的整数` });
  }

  if (!Array.isArray(windows) || windows.length < LIMITS.windowsMin || windows.length > LIMITS.windowsMax) {
    errors.push({ path: 'windows', message: `windows 必须是 ${LIMITS.windowsMin}..${LIMITS.windowsMax} 项的数组` });
    return errors; // 没有窗口数组就无法继续逐项校验
  }

  const windowIds = new Set();
  const blockIds = new Set();
  const numbers = new Set();
  let totalTextScalars = 0;
  let previousNumber = null;

  const checkTextChars = (value, path, { allowLF = true } = {}) => {
    if (typeof value !== 'string') {
      errors.push({ path, message: '必须是字符串' });
      return;
    }
    for (const ch of value) {
      const cp = ch.codePointAt(0);
      if (cp >= 0xd800 && cp <= 0xdfff) {
        errors.push({ path, message: '包含未配对代理项（unpaired surrogate）' });
        return;
      }
      // C0 控制符 U+0000..U+001F：正文只允许 LF(U+000A)；speaker 连 LF 也不允许。
      if (cp < 0x20 && (allowLF ? cp !== 0x0a : true)) {
        errors.push({ path, message: `包含不允许的 C0 控制符 U+${cp.toString(16).toUpperCase().padStart(4, '0')}` });
        return;
      }
    }
  };

  windows.forEach((win, wi) => {
    const wp = `windows[${wi}]`;
    if (!isPlainObject(win)) {
      errors.push({ path: wp, message: 'window 必须是对象 {id, number, blocks}' });
      return;
    }

    const { id, number, blocks } = win;

    if (typeof id !== 'string' || id.length === 0 || Array.from(id).some((ch) => ch.codePointAt(0) > 0x7f)) {
      errors.push({ path: `${wp}.id`, message: 'window id 必须是非空 ASCII 字符串' });
    } else if (windowIds.has(id)) {
      errors.push({ path: `${wp}.id`, message: `window id 全局重复: ${JSON.stringify(id)}` });
    } else {
      windowIds.add(id);
    }

    if (!Number.isInteger(number) || number < 1 || number > 999) {
      errors.push({ path: `${wp}.number`, message: 'number 必须是 1..999 的正整数' });
    } else {
      if (numbers.has(number)) {
        errors.push({ path: `${wp}.number`, message: `基准页号重复: ${number}` });
      }
      numbers.add(number);
      // 输入契约：windows 按 number 递增排列；原号不必连续，但顺序锁定。
      if (previousNumber !== null && number <= previousNumber) {
        errors.push({ path: `${wp}.number`, message: `windows 必须按 number 严格递增（前一项为 ${previousNumber}）` });
      }
      previousNumber = number;
    }

    if (!Array.isArray(blocks)) {
      errors.push({ path: `${wp}.blocks`, message: 'blocks 必须是数组' });
      return;
    }
    if (blocks.length > LIMITS.blocksPerWindowMax) {
      errors.push({ path: `${wp}.blocks`, message: `每个 window 最多 ${LIMITS.blocksPerWindowMax} 个块（实际 ${blocks.length}）` });
    }

    blocks.forEach((block, bi) => {
      const bp = `${wp}.blocks[${bi}]`;
      if (!isPlainObject(block)) {
        errors.push({ path: bp, message: 'block 必须是对象' });
        return;
      }
      const { id: blockId, kind } = block;

      if (typeof blockId !== 'string' || blockId.length === 0) {
        errors.push({ path: `${bp}.id`, message: 'block id 必须是非空字符串' });
      } else if (blockIds.has(blockId)) {
        errors.push({ path: `${bp}.id`, message: `block id 全剧重复: ${JSON.stringify(blockId)}` });
      } else {
        blockIds.add(blockId);
      }

      if (kind === 'action') {
        if (typeof block.text !== 'string') {
          errors.push({ path: `${bp}.text`, message: 'action.text 必须是字符串（空字符串合法，占一空行）' });
        } else {
          checkTextChars(block.text, `${bp}.text`);
          totalTextScalars += scalarLength(block.text);
        }
      } else if (kind === 'dialogue') {
        if (typeof block.text !== 'string') {
          errors.push({ path: `${bp}.text`, message: 'dialogue.text 必须是字符串' });
        } else {
          checkTextChars(block.text, `${bp}.text`);
          if (scalarLength(block.text) === 0) {
            errors.push({ path: `${bp}.text`, message: 'dialogue.text 不能为空' });
          }
          totalTextScalars += scalarLength(block.text);
        }
        if (typeof block.speaker !== 'string') {
          errors.push({ path: `${bp}.speaker`, message: 'dialogue.speaker 必须是字符串' });
        } else {
          checkTextChars(block.speaker, `${bp}.speaker`, { allowLF: false });
          const speakerCells = scalarLength(block.speaker);
          if (speakerCells === 0) {
            errors.push({ path: `${bp}.speaker`, message: 'speaker 不能为空' });
          } else if (Number.isInteger(columns) && columns >= LIMITS.columnsMin && speakerCells > columns - LIMITS.contSuffixLength) {
            errors.push({
              path: `${bp}.speaker`,
              message: `speaker 为 ${speakerCells} 格，超过 columns-9=${columns - LIMITS.contSuffixLength}（需容纳 "${CONT_SUFFIX}"）`,
            });
          }
        }
      } else {
        errors.push({ path: `${bp}.kind`, message: `kind 只能是 'action' 或 'dialogue'（收到 ${JSON.stringify(kind)}）` });
      }
    });
  });

  if (totalTextScalars > LIMITS.maxTextScalars) {
    errors.push({ path: 'windows', message: `所有 block.text 的 Unicode 标量总数为 ${totalTextScalars}，超过上限 ${LIMITS.maxTextScalars}` });
  }

  return errors;
}

/**
 * 布局单个锁定窗口。
 * 返回 { pages } 或 { limit: true }（续页超过 A..Z，不发布半套页）。
 */
function layoutWindow(win, columns, pageRows) {
  const pages = [];
  let continuationCount = 0; // 已创建的字母续页数

  const basePage = {
    windowId: win.id,
    label: String(win.number),
    continued: false,
    omitted: false,
    rows: [],
  };
  pages.push(basePage);
  let current = basePage;

  // 开一张属于本窗口的新续页；第 27 张续页（需要 AA 或更多）触发 limit。
  const openContinuation = () => {
    if (continuationCount >= LIMITS.continuationMax) return false;
    continuationCount += 1;
    current = {
      windowId: win.id,
      label: `${win.number}${String.fromCharCode(64 + continuationCount)}`, // 1->A ... 26->Z
      continued: true,
      omitted: false,
      rows: [],
    };
    pages.push(current);
    return true;
  };

  for (const block of win.blocks) {
    if (block.kind === 'action') {
      // 动作段逐行贪心填满；每个硬折行恰好占 1 个正文行。
      const wrapped = wrapHard(block.text, columns);
      for (let lineIndex = 0; lineIndex < wrapped.length; lineIndex += 1) {
        if (current.rows.length >= pageRows && !openContinuation()) {
          return { limit: true };
        }
        current.rows.push({ kind: 'action', blockId: block.id, text: wrapped[lineIndex], lineIndex });
      }
      continue;
    }

    // ---- 台词分片（标记预算先扣，禁止孤立人物行与单行尾片）----
    const body = wrapHard(block.text, columns); // 全程 lineIndex 0..body.length-1
    let pos = 0; // 下一条未排的正文行下标
    let piece = 0; // 本片序号：0 = 首片（speaker），其后为 CONT'D 片

    while (pos < body.length) {
      const remaining = body.length - pos;
      const headerText = piece === 0 ? block.speaker : `${block.speaker}${CONT_SUFFIX}`;
      const capacity = pageRows - current.rows.length; // 当前页剩余正文行

      // 1) 优先尝试把“人物行 + 全部剩余正文”完整放入当前页（无 MORE）。
      //    首块仅 1 行的短台词由此合法落完；其他末片按分片约束至少 2 行。
      if (1 + remaining <= capacity) {
        current.rows.push({ kind: 'character', blockId: block.id, text: headerText });
        for (let i = pos; i < body.length; i += 1) {
          current.rows.push({ kind: 'dialogue', blockId: block.id, text: body[i], lineIndex: i });
        }
        pos = body.length;
        piece += 1;
        continue;
      }

      // 2) 放不下整段：从大到小选最长合法非末片前缀 k。
      //    预算：人物 1 + 本片 k 正文 + MORE 1 <= capacity => k <= capacity-2。
      //    分片约束：k >= 2（非末片至少两行）；剩余尾片 remaining-k >= 2
      //    （不得留下单行尾片；尾片将以 CONT'D 人物行开始）。
      const kUpper = Math.min(capacity - 2, remaining - 2);
      let k = 0;
      for (let candidate = kUpper; candidate >= 2; candidate -= 1) {
        k = candidate; // kUpper 本身即最大合法值
        break;
      }

      if (k >= 2) {
        current.rows.push({ kind: 'character', blockId: block.id, text: headerText });
        for (let j = 0; j < k; j += 1) {
          const lineIndex = pos + j;
          current.rows.push({ kind: 'dialogue', blockId: block.id, text: body[lineIndex], lineIndex });
        }
        current.rows.push({ kind: 'more', blockId: block.id, text: MORE_TEXT });
        pos += k;
        piece += 1;
        // 整段放不下时必有 remaining >= capacity，故 k = capacity-2 通常正好把页填满；
        // 下一轮 capacity=0 会走移页逻辑，不会在满页上硬塞。
      } else {
        // 3) 当前页没有任何合法片可放：余量留白，完整剩余台词移到本窗下一张空页。
        //    绝不在当前页先放孤立人物行。
        if (!openContinuation()) return { limit: true };
      }
    }
  }

  // 窗口内没有块：仍生成原号基准页 + 一行 OMITTED（占 1 格正文行）。
  // 只含空动作块的窗口上面已排出空 action 行，不会走到这里。
  if (win.blocks.length === 0) {
    basePage.omitted = true;
    basePage.rows = [{ kind: 'omitted', blockId: null, text: OMITTED_TEXT }];
  }

  return { pages };
}

/**
 * 布局锁定剧本。
 * @returns {{status:'ok'|'invalid'|'limit', pages:Array<object>, errors:Array<{path:string,message:string}>}}
 *   - ok:     pages 为完整页序（按输入 window 顺序，窗内基准页 + A..Z 续页）。
 *   - invalid: 输入不合法，pages=[]，errors 明确路径，不修改输入。
 *   - limit:   某窗续页超过 26 张，pages=[]（不发布半套页），errors 带 windowId。
 */
export function layoutLockedScript(input) {
  const errors = validateInput(input);
  if (errors.length > 0) {
    return { status: 'invalid', pages: [], errors };
  }

  const pages = [];
  for (let wi = 0; wi < input.windows.length; wi += 1) {
    const win = input.windows[wi];
    const result = layoutWindow(win, input.columns, input.pageRows);
    if (result.limit) {
      return {
        status: 'limit',
        pages: [],
        errors: [
          {
            path: `windows[${wi}].id`,
            windowId: win.id,
            message: `窗口 ${JSON.stringify(win.id)}（基准页 ${win.number}）溢出需要超过 ${LIMITS.continuationMax} 张字母续页（${win.number}A..${win.number}Z 已用尽），触发续页限制`,
          },
        ],
      };
    }
    pages.push(...result.pages);
  }

  return { status: 'ok', pages, errors: [] };
}

export default layoutLockedScript;
