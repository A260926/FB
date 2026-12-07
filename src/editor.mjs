// src/editor.mjs
// 与 DOM 无关的锁页剧本编辑状态：
//   - draft 始终是当前未保存稿（用户正在编辑的结构化输入）；
//   - saved 是最近一次服务端保存 / 重新打开的当前稿（比较基线）；
//   - 撤销栈保存整份草稿快照：撤销时页序与内容由 core 从快照重新派生，
//     因此“页序与内容一起恢复”，不存在只回滚文本不回滚分页的情况。
// 浏览器 public/app.js 与 test/task.test.mjs 共用本模块。

function clone(value) {
  return structuredClone(value);
}

export function deepEqual(a, b) {
  if (Object.is(a, b)) return true;
  if (typeof a !== typeof b || a === null || b === null) return false;
  if (Array.isArray(a) || Array.isArray(b)) {
    if (!Array.isArray(a) || !Array.isArray(b) || a.length !== b.length) return false;
    return a.every((item, i) => deepEqual(item, b[i]));
  }
  if (typeof a === 'object' && typeof b === 'object') {
    const ka = Object.keys(a);
    const kb = Object.keys(b);
    if (ka.length !== kb.length) return false;
    return ka.every((k) => Object.hasOwn(b, k) && deepEqual(a[k], b[k]));
  }
  return false;
}

let idSequence = 0;

/** 在全剧 block id 集合中生成一个保证唯一的新 block id。 */
export function makeBlockId(draft) {
  const used = new Set();
  for (const win of draft.windows ?? []) {
    for (const block of win.blocks ?? []) used.add(block.id);
  }
  let id;
  do {
    idSequence += 1;
    id = `blk-${Date.now().toString(36)}-${idSequence.toString(36)}-${Math.random().toString(36).slice(2, 6)}`;
  } while (used.has(id));
  return id;
}

function findWindow(draft, windowId) {
  return (draft.windows ?? []).find((w) => w.id === windowId) || null;
}

function findBlock(draft, windowId, blockId) {
  const win = findWindow(draft, windowId);
  if (!win) return { win: null, block: null, index: -1 };
  const index = (win.blocks ?? []).findIndex((b) => b.id === blockId);
  return { win, block: index >= 0 ? win.blocks[index] : null, index };
}

/**
 * 比较未保存稿 draft 与当前已保存稿 saved，返回结构化变更条目。
 * 条目类型：setting / block-add / block-remove / block-change / window-add / window-remove。
 */
export function diffScripts(draft, saved) {
  const changes = [];

  for (const field of ['columns', 'pageRows']) {
    if (!Object.is(draft?.[field], saved?.[field])) {
      changes.push({ type: 'setting', field, from: saved?.[field], to: draft?.[field] });
    }
  }

  const savedWindows = new Map((saved?.windows ?? []).map((w) => [w.id, w]));
  for (const win of draft?.windows ?? []) {
    const oldWin = savedWindows.get(win.id);
    if (!oldWin) {
      changes.push({ type: 'window-add', windowId: win.id });
      continue;
    }
    const oldBlocks = new Map((oldWin.blocks ?? []).map((b) => [b.id, b]));
    const newIds = new Set();
    for (const block of win.blocks ?? []) {
      newIds.add(block.id);
      const oldBlock = oldBlocks.get(block.id);
      if (!oldBlock) {
        changes.push({ type: 'block-add', windowId: win.id, blockId: block.id, block: clone(block) });
        continue;
      }
      const fields = [];
      for (const field of ['kind', 'text', 'speaker']) {
        if (!Object.is(block[field], oldBlock[field])) {
          fields.push({ field, from: oldBlock[field] ?? null, to: block[field] ?? null });
        }
      }
      if (fields.length > 0) {
        changes.push({ type: 'block-change', windowId: win.id, blockId: block.id, fields });
      }
    }
    for (const oldBlock of oldWin.blocks ?? []) {
      if (!newIds.has(oldBlock.id)) {
        changes.push({ type: 'block-remove', windowId: win.id, blockId: oldBlock.id, block: clone(oldBlock) });
      }
    }
  }
  const draftWindowIds = new Set((draft?.windows ?? []).map((w) => w.id));
  for (const win of saved?.windows ?? []) {
    if (!draftWindowIds.has(win.id)) changes.push({ type: 'window-remove', windowId: win.id });
  }

  return changes;
}

export function createEditorState(initialInput) {
  let draft = clone(initialInput);
  let saved = clone(initialInput);
  let revision = 0;
  const past = [];
  const future = [];
  const listeners = new Set();
  const HISTORY_LIMIT = 200;

  function view() {
    return {
      draft,
      saved,
      revision,
      canUndo: past.length > 0,
      canRedo: future.length > 0,
      dirty: !deepEqual(draft, saved),
      historyDepth: past.length,
    };
  }

  function emit() {
    const snapshot = view();
    for (const listener of listeners) listener(snapshot);
  }

  /** 把当前草稿压入撤销栈（在一次离散修改/聚焦编辑区之前调用）。 */
  function checkpoint() {
    const top = past[past.length - 1];
    if (top && deepEqual(top, draft)) return; // 连续聚焦未改动时不制造空撤销步
    past.push(clone(draft));
    if (past.length > HISTORY_LIMIT) past.shift();
    future.length = 0;
    emit();
  }

  /** 一次离散结构性修改：先存快照再改。 */
  function run(mutator) {
    checkpoint();
    mutator(draft);
    emit();
  }

  return {
    get draft() {
      return draft;
    },
    get saved() {
      return saved;
    },
    get revision() {
      return revision;
    },
    view,
    subscribe(listener) {
      listeners.add(listener);
      return () => listeners.delete(listener);
    },
    checkpoint,

    // ---- 实时字段编辑（每个输入事件更新预览，但不逐键制造撤销步；
    //      输入框 focus 时已 checkpoint）----
    setSetting(field, value) {
      draft[field] = value;
      emit();
    },
    setBlockField(windowId, blockId, field, value) {
      const { block } = findBlock(draft, windowId, blockId);
      if (!block) return;
      block[field] = value;
      emit();
    },

    // ---- 离散结构操作 ----
    addBlock(windowId, kind) {
      let newId = null;
      run((d) => {
        const win = findWindow(d, windowId);
        if (!win) return;
        newId = makeBlockId(d);
        if (kind === 'dialogue') {
          win.blocks.push({ id: newId, kind: 'dialogue', speaker: 'ADA', text: '新台词' });
        } else {
          win.blocks.push({ id: newId, kind: 'action', text: '' });
        }
      });
      return newId;
    },

    removeBlock(windowId, blockId) {
      run((d) => {
        const win = findWindow(d, windowId);
        if (!win) return;
        win.blocks = win.blocks.filter((b) => b.id !== blockId);
      });
    },

    /**
     * 动作段逐行拆：把一个 action 块按 LF 逻辑行拆成多个 action 块，
     * 每个逻辑行（含空行）一个块；首块保留原 id。布局行序不变，但归属段落更细。
     */
    splitActionIntoLines(windowId, blockId) {
      run((d) => {
        const win = findWindow(d, windowId);
        if (!win) return;
        const index = win.blocks.findIndex((b) => b.id === blockId);
        if (index < 0 || win.blocks[index].kind !== 'action') return;
        const original = win.blocks[index];
        const lines = original.text.split('\n');
        const replacements = lines.map((text, i) => ({
          id: i === 0 ? original.id : makeBlockId(d),
          kind: 'action',
          text,
        }));
        win.blocks.splice(index, 1, ...replacements);
      });
    },

    undo() {
      if (past.length === 0) return false;
      future.push(clone(draft));
      draft = past.pop();
      emit();
      return true;
    },

    redo() {
      if (future.length === 0) return false;
      past.push(clone(draft));
      draft = future.pop();
      emit();
      return true;
    },

    /** 保存成功后确认服务端版本：基线更新为服务端返回的输入与修订号。 */
    markSaved(serverInput, rev) {
      draft = clone(serverInput);
      saved = clone(serverInput);
      revision = rev;
      emit();
    },

    /** 重新打开服务端当前稿：丢弃未保存稿与撤销栈。 */
    reopen(serverInput, rev) {
      draft = clone(serverInput);
      saved = clone(serverInput);
      revision = rev;
      past.length = 0;
      future.length = 0;
      emit();
    },
  };
}

export default createEditorState;
