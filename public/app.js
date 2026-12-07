// public/app.js — 锁页修订客户端前端（原生 ES Module，无依赖）。
// 预览与打印都直接使用 /core.mjs 的 layoutLockedScript 布局对象；
// 编辑状态（含撤销快照、草稿/已保存对比）来自 /editor.mjs。

import { layoutLockedScript } from '/core.mjs';
import { renderPrintHtml } from '/print.mjs';
import { createEditorState, diffScripts } from '/editor.mjs';

const $ = (id) => document.getElementById(id);

const els = {
  papers: $('papers'),
  previewScroll: $('preview-scroll'),
  summary: $('layout-summary'),
  errorPanel: $('error-panel'),
  windowTabs: $('window-tabs'),
  windowEditor: $('window-editor'),
  inpColumns: $('inp-columns'),
  inpPageRows: $('inp-pagerows'),
  revisionBadge: $('revision-badge'),
  dirtyBadge: $('dirty-badge'),
  btnUndo: $('btn-undo'),
  btnRedo: $('btn-redo'),
  btnCompare: $('btn-compare'),
  btnCompareClose: $('btn-compare-close'),
  btnCompareClose2: $('btn-compare-close-2'),
  btnCompareSave: $('btn-compare-save'),
  btnReopen: $('btn-reopen'),
  btnPrint: $('btn-print'),
  btnSave: $('btn-save'),
  btnAddAction: $('btn-add-action'),
  btnAddDialogue: $('btn-add-dialogue'),
  modal: $('compare-modal'),
  compareBody: $('compare-body'),
  toast: $('toast'),
};

let state = null;
let activeWindowId = null;
let selectedRowKey = null;
let toastTimer = null;

function h(tag, className, text) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text !== undefined && text !== null) node.textContent = text;
  return node;
}

function toast(message, isError = false) {
  els.toast.textContent = message;
  els.toast.className = `toast${isError ? ' toast-error' : ''}`;
  els.toast.hidden = false;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => { els.toast.hidden = true; }, 3200);
}

// ---------------------------------------------------------------- 初始化

async function loadInitial() {
  let input = null;
  let revision = 0;
  try {
    const res = await fetch('/api/script', { cache: 'no-store' });
    if (res.ok) {
      const data = await res.json();
      input = data.input;
      revision = data.revision || 0;
    }
  } catch {
    /* 落到 /fixture.json 种子 */
  }
  if (!input) {
    try {
      const res = await fetch('/fixture.json', { cache: 'no-store' });
      input = await res.json();
      toast('未连接服务 API，已载入公开样例种子（保存将不可用）', true);
    } catch {
      els.papers.replaceChildren(
        h('div', 'preview-empty', '无法加载剧本：请通过 `node server.mjs` 启动服务后访问页面。'),
      );
      throw new Error('initial script unavailable');
    }
  }
  state = createEditorState(input);
  state.reopen(input, revision);
  activeWindowId = state.draft.windows[0]?.id ?? null;

  state.subscribe(() => {
    renderChrome();
    renderPreview();
  });

  bindStaticEvents();
  renderAll();
}

function renderAll() {
  renderChrome();
  renderTabs();
  renderEditor();
  renderPreview();
}

// ---------------------------------------------------------------- 顶栏状态

function renderChrome() {
  const view = state.view();
  els.revisionBadge.textContent = `修订 #${view.revision || '–'}`;
  if (view.dirty) {
    els.dirtyBadge.textContent = '● 有未保存稿';
    els.dirtyBadge.className = 'badge badge-dirty';
  } else {
    els.dirtyBadge.textContent = '已与服务端一致';
    els.dirtyBadge.className = 'badge badge-clean';
  }
  els.btnUndo.disabled = !view.canUndo;
  els.btnRedo.disabled = !view.canRedo;
  if (document.activeElement !== els.inpColumns) els.inpColumns.value = String(state.draft.columns ?? '');
  if (document.activeElement !== els.inpPageRows) els.inpPageRows.value = String(state.draft.pageRows ?? '');
}

// ---------------------------------------------------------------- 左：窗口标签

function renderTabs() {
  els.windowTabs.replaceChildren();
  for (const win of state.draft.windows) {
    const tab = h('button', 'window-tab' + (win.id === activeWindowId ? ' active' : ''));
    tab.type = 'button';
    tab.dataset.windowId = win.id;
    tab.append(h('span', 'tab-num', String(win.number)));
    tab.append(h('span', 'tab-id', win.id));
    if (win.blocks.length === 0) tab.append(h('span', 'tab-omitted', 'OMITTED'));
    tab.addEventListener('click', () => {
      activeWindowId = win.id;
      selectedRowKey = null;
      renderTabs();
      renderEditor();
    });
    els.windowTabs.append(tab);
  }
}

// ---------------------------------------------------------------- 左：块编辑

function renderEditor() {
  const win = state.draft.windows.find((w) => w.id === activeWindowId) || state.draft.windows[0];
  if (!win) {
    els.windowEditor.replaceChildren(h('div', 'empty-window', '没有可编辑的窗口。'));
    return;
  }
  activeWindowId = win.id;
  els.windowEditor.replaceChildren();

  if (win.blocks.length === 0) {
    els.windowEditor.append(
      h('div', 'empty-window', `基准页 ${win.number}（window ${win.id}）当前没有任何块：右侧基准页将保留一行 OMITTED。新增段落即可恢复内容。`),
    );
  }

  for (const block of win.blocks) {
    els.windowEditor.append(renderBlockCard(win, block));
  }
}

function renderBlockCard(win, block) {
  const card = h('div', 'block-card');
  card.dataset.windowId = win.id;
  card.dataset.blockId = block.id;

  const head = h('div', 'block-head');
  head.append(h('span', `block-kind kind-${block.kind}`, block.kind === 'dialogue' ? '台词 DIALOGUE' : '动作 ACTION'));
  head.append(h('span', 'block-id', block.id));
  head.append(h('span', 'spacer'));

  if (block.kind === 'action') {
    const splitBtn = h('button', 'icon-btn split', '逐行拆成多段');
    splitBtn.type = 'button';
    splitBtn.title = '按 LF 逻辑行把这个动作段拆成多个动作块（空行也保留）';
    splitBtn.addEventListener('click', () => {
      state.splitActionIntoLines(win.id, block.id);
      renderAll();
      focusCard(win.id, block.id, 'textarea');
    });
    head.append(splitBtn);
  }

  const delBtn = h('button', 'icon-btn', '删除段落');
  delBtn.type = 'button';
  delBtn.addEventListener('click', () => {
    state.removeBlock(win.id, block.id);
    // 删空整个窗口时布局会生成 OMITTED 基准页；撤销可连同页序一起恢复。
    renderAll();
  });
  head.append(delBtn);
  card.append(head);

  if (block.kind === 'dialogue') {
    const speakerLabel = h('label', 'field-label', '人物名 speaker（不含换行；需容纳 9 格后缀 “ (CONT\'D)”）');
    const speakerRow = h('div', 'speaker-row');
    const speakerInput = document.createElement('input');
    speakerInput.type = 'text';
    speakerInput.value = block.speaker ?? '';
    speakerInput.maxLength = 64;
    speakerInput.dataset.field = 'speaker';
    speakerInput.addEventListener('focus', () => state.checkpoint());
    speakerInput.addEventListener('input', () => state.setBlockField(win.id, block.id, 'speaker', speakerInput.value));
    const count = h('span', 'speaker-count', `${[...speakerInput.value].length}/${state.draft.columns - 9} 格`);
    speakerInput.addEventListener('input', () => { count.textContent = `${[...speakerInput.value].length}/${state.draft.columns - 9} 格`; });
    speakerRow.append(speakerInput, count);
    card.append(speakerLabel, speakerRow);
  }

  const textLabel = h('label', 'field-label', block.kind === 'dialogue' ? '台词正文 text（LF 分行；硬折行由布局按 columns 完成）' : '动作正文 text（LF 分行；空字符串表示明确的一空行）');
  const textarea = document.createElement('textarea');
  textarea.dataset.field = 'text';
  textarea.value = block.text ?? '';
  textarea.rows = Math.min(12, Math.max(2, (block.text ?? '').split('\n').length + 1));
  textarea.spellcheck = false;
  textarea.addEventListener('focus', () => state.checkpoint());
  textarea.addEventListener('input', () => state.setBlockField(win.id, block.id, 'text', textarea.value));
  card.append(textLabel, textarea);

  return card;
}

function focusCard(windowId, blockId, selector) {
  const card = [...els.windowEditor.querySelectorAll('.block-card')].find(
    (c) => c.dataset.blockId === blockId,
  );
  if (!card) return;
  card.classList.add('loc-target', 'flash');
  const target = card.querySelector(selector) || card;
  target.focus();
  card.scrollIntoView({ behavior: 'smooth', block: 'center' });
  setTimeout(() => card.classList.remove('flash'), 1200);
}

// ---------------------------------------------------------------- 右：纸张预览

function renderPreview() {
  if (!state) return;
  const layout = layoutLockedScript(state.draft);

  els.summary.replaceChildren();
  if (layout.status !== 'ok') {
    els.summary.append(h('span', `pill ${layout.status}`, layout.status === 'limit' ? '续页限制 limit' : '草稿无效 invalid'));
    renderErrorPanel(layout);
    els.papers.replaceChildren(
      h('div', 'preview-empty', layout.status === 'limit'
        ? '某个锁定窗口的字母续页超过 A..Z（26 张），布局不发布半套页。请精简内容后重试。'
        : '当前草稿未通过输入校验，右侧不显示任何纸张（不会用已保存稿冒充这份草稿的结果）。请按左侧错误路径修正。'),
    );
    return;
  }

  renderErrorPanel(null);
  els.summary.append(
    h('span', 'pill', `${layout.pages.length} 页`),
    h('span', 'pill', `columns=${state.draft.columns}`),
    h('span', 'pill', `pageRows=${state.draft.pageRows}`),
  );

  const frag = document.createDocumentFragment();
  for (const page of layout.pages) frag.append(renderPaper(page));
  els.papers.replaceChildren(frag);

  if (selectedRowKey) {
    const row = els.papers.querySelector(`.p-row[data-row-key="${CSS.escape(selectedRowKey)}"]`);
    if (row) row.classList.add('row-selected');
    else selectedRowKey = null;
  }
}

function renderErrorPanel(layout) {
  if (!layout || layout.status === 'ok') {
    els.errorPanel.hidden = true;
    els.errorPanel.replaceChildren();
    return;
  }
  els.errorPanel.hidden = false;
  els.errorPanel.className = `error-panel${layout.status === 'limit' ? ' limit' : ''}`;
  const title = h('h3', null, layout.status === 'limit' ? '续页限制（status=limit）' : '输入校验错误（status=invalid）');
  const ul = h('ul');
  for (const err of layout.errors) {
    const li = h('li');
    li.append(h('code', null, err.path || '$'), document.createTextNode(`：${err.message}`));
    ul.append(li);
  }
  els.errorPanel.replaceChildren(title, ul);
}

function renderPaper(page) {
  const paper = h('article', `paper${page.omitted ? ' omitted-paper' : ''}`);
  paper.dataset.windowId = page.windowId;
  paper.dataset.label = page.label;

  const head = h('div', 'paper-head');
  const label = h('span', 'paper-label', page.label);
  const meta = h('span', 'paper-meta');
  meta.append(document.createTextNode(`window ${page.windowId}`));
  const badges = h('span', 'paper-badges');
  if (page.continued) badges.append(h('span', 'paper-badge cont', '字母续页'));
  if (page.omitted) badges.append(h('span', 'paper-badge omit', 'OMITTED'));
  meta.append(badges);
  head.append(label, meta);
  paper.append(head);

  const body = h('div', 'paper-body');
  page.rows.forEach((row, index) => {
    const key = `${page.label}:${index}:${row.blockId ?? 'null'}:${row.kind}`;
    const node = h('div', `p-row kind-${row.kind}`);
    node.dataset.windowId = page.windowId;
    node.dataset.blockId = row.blockId ?? '';
    node.dataset.rowKind = row.kind;
    node.dataset.rowKey = key;
    if (Number.isInteger(row.lineIndex)) node.dataset.lineIndex = String(row.lineIndex);
    node.textContent = row.text; // 保留空白；空行由 min-height 行盒显示
    node.title = `点击定位：基准窗口 ${page.windowId} / 段落 ${row.blockId ?? '—'} / 行 ${index + 1}`;
    body.append(node);
  });
  paper.append(body);

  paper.append(h('div', 'paper-foot', `${page.label} · 正文行 ${page.rows.length}/${state.draft.pageRows} · 行序即打印行序`));
  return paper;
}

// 点一片（任意页面行）→ 定位所属基准窗口与段落
els.papers.addEventListener('click', (event) => {
  const row = event.target.closest('.p-row');
  if (!row) return;
  const windowId = row.dataset.windowId;
  const blockId = row.dataset.blockId;
  selectedRowKey = row.dataset.rowKey;
  els.papers.querySelectorAll('.p-row.row-selected').forEach((n) => n.classList.remove('row-selected'));
  row.classList.add('row-selected');

  activeWindowId = windowId;
  renderTabs();
  renderEditor();
  if (blockId) {
    requestAnimationFrame(() => focusCard(windowId, blockId, 'textarea, input'));
  } else {
    const tab = [...els.windowTabs.querySelectorAll('.window-tab')].find((t) => t.dataset.windowId === windowId);
    tab?.scrollIntoView({ block: 'nearest', inline: 'center' });
  }
});

// ---------------------------------------------------------------- 工具栏动作

function bindStaticEvents() {
  els.btnUndo.addEventListener('click', () => {
    if (state.undo()) renderAll();
  });
  els.btnRedo.addEventListener('click', () => {
    if (state.redo()) renderAll();
  });

  els.btnAddAction.addEventListener('click', () => {
    const id = state.addBlock(activeWindowId, 'action');
    renderAll();
    if (id) focusCard(activeWindowId, id, 'textarea');
  });
  els.btnAddDialogue.addEventListener('click', () => {
    const id = state.addBlock(activeWindowId, 'dialogue');
    renderAll();
    if (id) focusCard(activeWindowId, id, 'input[type="text"]');
  });

  // 明确的行宽 / 页行数：聚焦时存撤销点，输入实时改草稿并刷新纸张。
  for (const [input, field] of [[els.inpColumns, 'columns'], [els.inpPageRows, 'pageRows']]) {
    input.addEventListener('focus', () => state.checkpoint());
    input.addEventListener('input', () => {
      const value = input.valueAsNumber;
      state.setSetting(field, Number.isFinite(value) ? value : NaN);
    });
  }

  els.btnSave.addEventListener('click', saveDraft);
  els.btnReopen.addEventListener('click', reopenSaved);
  els.btnPrint.addEventListener('click', printDraft);

  els.btnCompare.addEventListener('click', openCompare);
  els.btnCompareClose.addEventListener('click', closeCompare);
  els.btnCompareClose2.addEventListener('click', closeCompare);
  els.btnCompareSave.addEventListener('click', async () => {
    closeCompare();
    await saveDraft();
  });
  els.modal.addEventListener('click', (e) => { if (e.target === els.modal) closeCompare(); });

  document.addEventListener('keydown', (e) => {
    const mod = e.ctrlKey || e.metaKey;
    if (!mod) return;
    const key = e.key.toLowerCase();
    if (key === 'z') {
      e.preventDefault();
      if (e.shiftKey) { if (state.redo()) renderAll(); }
      else if (state.undo()) renderAll();
    } else if (key === 'y') {
      e.preventDefault();
      if (state.redo()) renderAll();
    } else if (key === 's') {
      e.preventDefault();
      saveDraft();
    }
  });
}

async function saveDraft() {
  const layout = layoutLockedScript(state.draft);
  if (layout.status !== 'ok') {
    renderPreview();
    toast('草稿未通过校验，服务端不会保存；请先修正错误', true);
    return;
  }
  try {
    const res = await fetch('/api/script', {
      method: 'PUT',
      headers: { 'content-type': 'application/json' },
      body: JSON.stringify({ input: state.draft }),
    });
    const data = await res.json();
    if (res.ok && data.ok) {
      state.markSaved(data.input, data.revision);
      renderAll();
      toast(`已保存结构化剧本版本 · 修订 #${data.revision}`);
    } else {
      renderErrorPanel(data);
      toast(`保存被拒绝：${(data.errors || []).map((e) => e.path).join(', ') || '校验失败'}`, true);
    }
  } catch (err) {
    toast(`保存请求失败：${err.message}`, true);
  }
}

async function reopenSaved() {
  if (state.view().dirty && !window.confirm('当前有未保存稿。重新打开将丢弃未保存修改，确定继续？')) return;
  try {
    const res = await fetch('/api/script', { cache: 'no-store' });
    const data = await res.json();
    state.reopen(data.input, data.revision);
    activeWindowId = state.draft.windows[0]?.id ?? null;
    selectedRowKey = null;
    renderAll();
    toast(`已重新打开服务端当前稿 · 修订 #${data.revision}`);
  } catch (err) {
    toast(`重新打开失败：${err.message}`, true);
  }
}

// ---------------------------------------------------------------- 对比

const DIFF_LABEL = {
  setting: '设置变更',
  'block-add': '新增段落',
  'block-remove': '删除段落',
  'block-change': '修改段落',
  'window-add': '新增窗口',
  'window-remove': '删除窗口',
};
const FIELD_LABEL = { columns: '行宽 columns', pageRows: '页行数 pageRows', text: '正文 text', speaker: '人物 speaker', kind: '类型 kind' };

function openCompare() {
  const changes = diffScripts(state.draft, state.saved);
  els.compareBody.replaceChildren();
  if (changes.length === 0) {
    els.compareBody.append(h('div', 'diff-empty', '未保存稿与当前已保存稿完全一致，没有差异。'));
  } else {
    const groups = new Map();
    for (const change of changes) {
      const key = change.type;
      if (!groups.has(key)) groups.set(key, []);
      groups.get(key).push(change);
    }
    for (const [type, list] of groups) {
      const group = h('div', 'diff-group');
      group.append(h('h3', null, `${DIFF_LABEL[type] || type}（${list.length}）`));
      for (const change of list) group.append(renderDiffItem(change));
      els.compareBody.append(group);
    }
  }
  els.modal.hidden = false;
}

function renderDiffItem(change) {
  const item = h('div', 'diff-item');
  const tagClass = { setting: 'setting', 'block-add': 'add', 'block-remove': 'remove', 'block-change': 'change' }[change.type] || 'change';
  const tag = h('span', `diff-tag ${tagClass}`, DIFF_LABEL[change.type] || change.type);
  item.append(tag);

  if (change.type === 'setting') {
    item.append(h('span', 'diff-path', FIELD_LABEL[change.field] || change.field));
    const fields = h('div', 'diff-field');
    fields.append(h('span', 'diff-from', formatValue(change.from)));
    fields.append(h('span', 'diff-arrow', ' → '));
    fields.append(h('span', 'diff-to', formatValue(change.to)));
    item.append(fields);
  } else if (change.type === 'block-change') {
    item.append(h('span', 'diff-path', `${change.windowId} / ${change.blockId}`));
    for (const f of change.fields) {
      const row = h('div', 'diff-field');
      row.append(h('strong', null, FIELD_LABEL[f.field] || f.field));
      row.append(h('div', 'diff-from', formatValue(f.from)));
      row.append(h('div', null, '↓'));
      row.append(h('div', 'diff-to', formatValue(f.to)));
      item.append(row);
    }
  } else if (change.type === 'block-add' || change.type === 'block-remove') {
    item.append(h('span', 'diff-path', `${change.windowId} / ${change.blockId}（${change.block?.kind ?? ''}）`));
    const preview = change.block?.kind === 'dialogue'
      ? `${change.block.speaker ?? ''}: ${change.block.text ?? ''}`
      : (change.block?.text ?? '');
    item.append(h('div', change.type === 'block-add' ? 'diff-to' : 'diff-from', preview || '（空）'));
  } else {
    item.append(h('span', 'diff-path', change.windowId || ''));
  }
  return item;
}

function formatValue(value) {
  if (value === null || value === undefined) return '∅';
  if (typeof value === 'string') return value === '' ? '（空字符串）' : value;
  return String(value);
}

function closeCompare() {
  els.modal.hidden = true;
}

// ---------------------------------------------------------------- 打印

function printDraft() {
  const layout = layoutLockedScript(state.draft);
  if (layout.status !== 'ok') {
    renderPreview();
    toast('草稿未通过校验，无法生成打印分页 HTML', true);
    return;
  }
  // 与右侧预览完全相同的 pages 对象 → 同一套行序；print.mjs 只做显式分页 HTML。
  const html = renderPrintHtml(layout, { title: `锁页剧本 · 修订 #${state.revision}` });

  const win = window.open('', '_blank');
  if (!win) {
    // 弹窗被拦截时退化为隐藏 iframe + 打印。
    const frame = $('print-frame');
    frame.srcdoc = html;
    frame.addEventListener('load', function onLoad() {
      frame.removeEventListener('load', onLoad);
      try { frame.contentWindow.focus(); frame.contentWindow.print(); } catch { toast('请允许浏览器弹窗后重试打印', true); }
    });
    toast('已在隐藏打印帧中生成同序分页 HTML');
    return;
  }
  let printed = false;
  const doPrint = () => {
    if (printed) return;
    printed = true;
    try { win.focus(); } catch { /* ignore */ }
    try { win.print(); } catch { /* 用户仍可在新窗口手动打印 */ }
  };
  win.document.open();
  win.document.write(html);
  win.document.close();
  win.addEventListener('load', () => setTimeout(doPrint, 120));
  setTimeout(doPrint, 600); // 兜底：load 事件在 document.write 场景可能不触发
  toast('已按预览同序生成打印分页 HTML');
}

loadInitial().catch((err) => console.error(err));
