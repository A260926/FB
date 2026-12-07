// 浏览器端：渲染 JSON 文档树、选择段落/表格目标、异步读取剪贴板、与 Node 服务协商粘贴。
// 仅使用浏览器原生能力，核心规则复用 /src/core.mjs（同一份 ESM）。
import { pasteDocument } from '/src/core.mjs';

const DOC_ID = 'demo';
const $ = (id) => document.getElementById(id);

const state = {
  entry: null, // { document, history }
  target: { path: [0], selection: { start: 0, end: 0 }, version: 1 },
  tableMode: false,
  dragSel: null,
};

// ---------------------------------------------------------------------------
// API
// ---------------------------------------------------------------------------
async function api(path, options = {}) {
  const res = await fetch(path, {
    headers: { 'content-type': 'application/json' },
    ...options,
  });
  const payload = await res.json();
  return { ok: res.ok, status: res.status, payload };
}

async function ensureDocument() {
  let r = await api(`/api/documents/${DOC_ID}`);
  if (r.status === 404) {
    const initial = {
      document: {
        type: 'doc', version: 1,
        children: [
          { type: 'paragraph', children: [{ type: 'text', text: '起点段落，点击这里再粘贴。', marks: [] }] },
          {
            type: 'list', ordered: false,
            children: [{ type: 'listItem', children: [{ type: 'paragraph', children: [{ type: 'text', text: '原有列表项', marks: [] }] }] }],
          },
          {
            type: 'table',
            children: [
              { type: 'row', children: [cell('甲'), cell('乙')] },
              { type: 'row', children: [cell('丙'), cell('丁')] },
            ],
          },
        ],
      },
    };
    r = await api(`/api/documents/${DOC_ID}`, { method: 'PUT', body: JSON.stringify(initial) });
  }
  state.entry = r.payload;
  state.target.version = state.entry.document.version;
}

function cell(text) {
  return { type: 'cell', children: [{ type: 'paragraph', children: [{ type: 'text', text, marks: [] }] }] };
}

// ---------------------------------------------------------------------------
// 渲染
// ---------------------------------------------------------------------------
function renderDoc() {
  const host = $('docView');
  host.replaceChildren();
  host.appendChild(renderBlocks(state.entry.document.children, []));
  $('docVersion').textContent = `v${state.entry.document.version}`;
  renderHistory();
  syncTargetInputs();
  highlightTarget();
}

function renderBlocks(nodes, basePath) {
  const frag = document.createDocumentFragment();
  nodes.forEach((node, i) => frag.appendChild(renderNode(node, basePath.concat(i))));
  return frag;
}

function renderNode(node, path) {
  if (node.type === 'paragraph') return renderParagraph(node, path);
  if (node.type === 'list') {
    const el = document.createElement(node.ordered ? 'ol' : 'ul');
    node.children.forEach((item, i) => {
      const li = document.createElement('li');
      li.dataset.path = JSON.stringify(path.concat(i));
      li.appendChild(renderBlocks(item.children, path.concat(i)));
      el.appendChild(li);
    });
    return el;
  }
  if (node.type === 'table') return renderTable(node, path);
  return document.createTextNode('');
}

function renderParagraph(node, path) {
  const p = document.createElement('p');
  p.dataset.path = JSON.stringify(path);
  for (const t of node.children) {
    if (t.type !== 'text') continue;
    let el = document.createTextNode(t.text);
    for (const mark of t.marks) {
      const span = document.createElement('span');
      if (mark.type === 'bold') span.className = 'text-bold';
      else if (mark.type === 'italic') span.className = 'text-italic';
      else if (mark.type === 'link') { span.className = 'text-link'; span.title = mark.href; }
      span.appendChild(el);
      el = span;
    }
    p.appendChild(el);
  }
  p.addEventListener('click', () => {
    if (state.tableMode) return;
    state.target.path = path;
    const sel = window.getSelection();
    if (sel.rangeCount && sel.anchorNode && p.contains(sel.anchorNode)) {
      const { start, end } = rangeToCodePoints(p, sel.getRangeAt(0));
      state.target.selection = { start, end };
    } else {
      state.target.selection = { start: 0, end: 0 };
    }
    syncTargetInputs();
    highlightTarget();
  });
  return p;
}

function renderTable(node, path) {
  const table = document.createElement('table');
  node.children.forEach((row, r) => {
    const tr = document.createElement('tr');
    row.children.forEach((c, cidx) => {
      const td = document.createElement('td');
      td.dataset.rc = JSON.stringify([r, cidx]);
      td.dataset.path = JSON.stringify(path);
      td.appendChild(renderBlocks(c.children, path));
      tr.appendChild(td);
      td.addEventListener('mousedown', (e) => {
        if (!state.tableMode) return;
        e.preventDefault();
        state.dragSel = { start: [r, cidx], end: [r, cidx], tablePath: path };
        highlightTarget();
      });
      td.addEventListener('mouseenter', () => {
        if (!state.tableMode || !state.dragSel) return;
        state.dragSel.end = [r, cidx];
        highlightTarget();
      });
    });
    table.appendChild(tr);
  });
  document.addEventListener('mouseup', () => {
    if (!state.dragSel) return;
    state.target.path = state.dragSel.tablePath;
    state.target.selection = { start: state.dragSel.start, end: state.dragSel.end };
    state.dragSel = null;
    syncTargetInputs();
  });
  return table;
}

// UTF-16 DOM 偏移 -> Unicode 码点偏移（INPUTS 契约要求）。
function rangeToCodePoints(paragraph, range) {
  const full = paragraph.textContent;
  const preRange = document.createRange();
  preRange.selectNodeContents(paragraph);
  preRange.setEnd(range.startContainer, range.startOffset);
  const start16 = preRange.toString().length;
  const end16 = start16 + range.toString().length;
  return { start: Array.from(full.slice(0, start16)).length, end: Array.from(full.slice(0, end16)).length };
}

function highlightTarget() {
  document.querySelectorAll('.cur-block,.sel,.cur').forEach((el) => el.classList.remove('cur-block', 'sel', 'cur'));
  const pathKey = JSON.stringify(state.target.path);
  if (state.tableMode) {
    const r1 = Math.min(state.target.selection.start[0], state.target.selection.end[0]);
    const r2 = Math.max(state.target.selection.start[0], state.target.selection.end[0]);
    const c1 = Math.min(state.target.selection.start[1], state.target.selection.end[1]);
    const c2 = Math.max(state.target.selection.start[1], state.target.selection.end[1]);
    document.querySelectorAll('td[data-rc]').forEach((td) => {
      const [r, c] = JSON.parse(td.dataset.rc);
      if (td.dataset.path === pathKey && r >= r1 && r <= r2 && c >= c1 && c <= c2) td.classList.add('sel');
    });
  } else {
    const el = document.querySelector(`[data-path="${cssEscape(pathKey)}"]`);
    if (el) el.classList.add('cur-block');
  }
  const kind = nodeAt(state.entry.document, state.target.path)?.type ?? '路径无效';
  $('targetKind').textContent = `目标类型：${kind}｜target.version=${state.target.version}，document.version=${state.entry.document.version}`;
}

function cssEscape(s) { return s.replace(/"/g, '\\"'); }

function nodeAt(doc, path) {
  let n = doc;
  for (const i of path) {
    if (!n || !Array.isArray(n.children) || i < 0 || i >= n.children.length) return null;
    n = n.children[i];
  }
  return n;
}

function syncTargetInputs() {
  $('targetPath').value = JSON.stringify(state.target.path);
  $('targetStart').value = JSON.stringify(state.target.selection.start);
  $('targetEnd').value = JSON.stringify(state.target.selection.end);
}

function readTargetInputs() {
  try {
    const path = JSON.parse($('targetPath').value);
    const start = JSON.parse($('targetStart').value);
    const end = JSON.parse($('targetEnd').value);
    return { path, selection: { start, end }, version: state.entry.document.version };
  } catch {
    return null;
  }
}

// ---------------------------------------------------------------------------
// 协商结果与历史展示
// ---------------------------------------------------------------------------
function renderResult(result, { stale = false } = {}) {
  const tags = { fragment: $('tagFragment'), html: $('tagHtml'), plain: $('tagPlain') };
  Object.values(tags).forEach((t) => { t.textContent = ''; t.className = 'src-tag'; });
  if (result?.source && tags[result.source]) {
    tags[result.source].textContent = '本次采用';
    tags[result.source].className = 'src-tag picked';
  }
  for (const w of result?.warnings ?? []) {
    const key = w.code.startsWith('fragment') ? 'fragment' : w.code.startsWith('html') ? 'html' : null;
    if (key && tags[key] && !tags[key].textContent) {
      tags[key].textContent = '已退回';
      tags[key].className = 'src-tag skipped';
    }
  }
  $('resultSource').textContent = result?.source ? `source = ${result.source}` : (stale ? '版本过期，未粘贴' : '未粘贴');
  const errBox = $('resultError');
  if (result?.errors?.length) {
    errBox.hidden = false;
    errBox.textContent = `拒绝：${result.errors.map((e) => e.message).join('；')}`;
  } else {
    errBox.hidden = true;
    errBox.textContent = '';
  }
  const ul = $('warningList');
  ul.replaceChildren();
  for (const w of result?.warnings ?? []) {
    const li = document.createElement('li');
    li.textContent = `[${w.code}] ${w.message}`;
    ul.appendChild(li);
  }
}

function renderHistory() {
  const ul = $('historyList');
  ul.replaceChildren();
  const history = state.entry.history ?? [];
  history.slice().reverse().forEach((h, idx) => {
    const li = document.createElement('li');
    const meta = document.createElement('div');
    meta.className = 'meta';
    meta.innerHTML = `<strong>#${history.length - idx} source=${h.source}</strong><span>v${h.beforeVersion} → v${h.afterVersion}</span><span>${new Date(h.at).toLocaleTimeString()}</span>`;
    const btns = document.createElement('div');
    const b1 = document.createElement('button');
    b1.textContent = '查看粘贴前';
    b1.onclick = () => showSnapshot('粘贴前文档', h.before);
    const b2 = document.createElement('button');
    b2.textContent = '查看粘贴后';
    b2.onclick = () => showSnapshot('粘贴后文档', h.after);
    const b3 = document.createElement('button');
    b3.textContent = `warnings(${h.warnings.length})`;
    b3.onclick = () => showSnapshot('本次丢弃/退回说明', h.warnings);
    btns.append(b1, b2, b3);
    li.append(meta, btns);
    ul.appendChild(li);
  });
}

function showSnapshot(title, data) {
  $('snapshotContent').textContent = JSON.stringify(data, null, 2);
  $('snapshotDialog').querySelector('h3').textContent = title;
  $('snapshotDialog').showModal();
}

// ---------------------------------------------------------------------------
// 粘贴流程
// ---------------------------------------------------------------------------
function readClipboardFromInputs() {
  const parse = (id) => {
    const raw = $(id).value.trim();
    if (!raw) return undefined;
    try { return JSON.parse(raw); } catch { return undefined; }
  };
  return {
    fragment: parse('srcFragment'),
    html: $('srcHtml').value || undefined,
    plain: $('srcPlain').value || undefined,
  };
}

// 在选择来源前保存目标快照；异步读取结束后比对版本，变了就提示重试。
async function readSystemClipboard() {
  const snapshot = JSON.parse(JSON.stringify(readTargetInputs()));
  if (!snapshot) throw new Error('target 输入不合法');
  let items;
  try {
    items = await navigator.clipboard.read();
  } catch (err) {
    throw new Error(`读取系统剪贴板被拒绝或不可用：${err.message}（可改用手动来源框）`);
  }
  if (state.entry.document.version !== snapshot.version) {
    renderResult(null, { stale: true });
    throw new Error('异步读取剪贴板期间目标版本已改变，请重新选择目标后重试（本次未插入）');
  }
  const clipboard = {};
  for (const item of items) {
    for (const type of item.types) {
      const blob = await item.getType(type);
      const text = await blob.text();
      if (type === 'application/x-local-fragment') {
        try { clipboard.fragment = JSON.parse(text); } catch { /* 坏 JSON 交给协商层处理 */ }
      } else if (type === 'text/html') clipboard.html = text;
      else if (type === 'text/plain') clipboard.plain = text;
    }
  }
  return { clipboard, snapshot };
}

async function submitPaste(clipboard, target) {
  // 先在本地跑一次同一份核心规则用于即时展示，落盘以服务端结果为准。
  const preview = pasteDocument({
    document: state.entry.document, target, clipboard,
  });
  renderResult(preview);
  if (preview.errors.length) return;

  const r = await api(`/api/documents/${DOC_ID}/paste`, {
    method: 'POST',
    body: JSON.stringify({ target, clipboard }),
  });
  if (!r.ok) {
    if (r.payload.errors?.[0]?.code === 'version_stale') {
      renderResult(r.payload, { stale: true });
      alert('目标版本已改变：服务端文档已被更新，请点击“从服务重载”后重新选择目标再粘贴。');
    } else {
      renderResult(r.payload);
    }
    return;
  }
  state.entry = (await api(`/api/documents/${DOC_ID}`)).payload;
  state.target.version = state.entry.document.version;
  renderDoc();
  renderResult(r.payload);
}

async function handlePaste(clipboard, target) {
  if (!target) { alert('target 输入不合法，请检查 path/selection JSON。'); return; }
  await submitPaste(clipboard, target);
}

// ---------------------------------------------------------------------------
// 事件绑定
// ---------------------------------------------------------------------------
function bindEvents() {
  $('tableMode').addEventListener('change', (e) => {
    state.tableMode = e.target.checked;
    if (state.tableMode) {
      const tableNode = state.entry.document.children.find((n) => n.type === 'table');
      const idx = state.entry.document.children.indexOf(tableNode);
      if (idx >= 0) {
        state.target.path = [idx];
        state.target.selection = { start: [0, 0], end: [0, 0] };
      }
    } else {
      state.target.selection = { start: 0, end: 0 };
    }
    syncTargetInputs();
    highlightTarget();
  });

  $('targetPath').addEventListener('change', () => {
    const t = readTargetInputs();
    if (t) { state.target.path = t.path; highlightTarget(); }
  });
  $('targetStart').addEventListener('change', () => {
    const t = readTargetInputs();
    if (t) { state.target.selection.start = t.selection.start; highlightTarget(); }
  });
  $('targetEnd').addEventListener('change', () => {
    const t = readTargetInputs();
    if (t) { state.target.selection.end = t.selection.end; highlightTarget(); }
  });

  $('btnLoadFixture').addEventListener('click', async () => {
    const fx = await (await fetch('/fixtures/paste.json')).json();
    $('srcFragment').value = JSON.stringify(fx.clipboard.fragment, null, 2);
    $('srcHtml').value = fx.clipboard.html;
    $('srcPlain').value = fx.clipboard.plain;
    await api(`/api/documents/${DOC_ID}`, { method: 'PUT', body: JSON.stringify({ document: fx.document }) });
    state.entry = (await api(`/api/documents/${DOC_ID}`)).payload;
    state.target = { path: fx.target.path, selection: fx.target.selection, version: fx.document.version };
    state.tableMode = false;
    $('tableMode').checked = false;
    renderDoc();
    renderResult(null);
  });

  $('btnTableDemo').addEventListener('click', async () => {
    const doc = state.entry.document;
    doc.children.push({
      type: 'table',
      children: Array.from({ length: 2 }, (_, r) => ({
        type: 'row',
        children: Array.from({ length: 3 }, (_, c) => cell(`新${r + 1}-${c + 1}`)),
      })),
    });
    await api(`/api/documents/${DOC_ID}`, { method: 'PUT', body: JSON.stringify({ document: doc }) });
    state.entry = (await api(`/api/documents/${DOC_ID}`)).payload;
    renderDoc();
  });

  $('btnReload').addEventListener('click', async () => {
    state.entry = (await api(`/api/documents/${DOC_ID}`)).payload;
    state.target.version = state.entry.document.version;
    renderDoc();
  });

  $('btnUndo').addEventListener('click', async () => {
    const r = await api(`/api/documents/${DOC_ID}/undo`, { method: 'POST', body: '{}' });
    if (!r.ok) { alert(r.payload.error === 'nothing_to_undo' ? '没有可撤销的粘贴。' : '撤销失败。'); return; }
    state.entry = (await api(`/api/documents/${DOC_ID}`)).payload;
    state.target.version = state.entry.document.version;
    renderDoc();
  });

  $('btnPasteFixture').addEventListener('click', async () => {
    await handlePaste(readClipboardFromInputs(), readTargetInputs());
  });

  $('btnReadClipboard').addEventListener('click', async () => {
    try {
      const { clipboard, snapshot } = await readSystemClipboard();
      $('srcHtml').value = clipboard.html ?? '';
      $('srcPlain').value = clipboard.plain ?? '';
      $('srcFragment').value = clipboard.fragment ? JSON.stringify(clipboard.fragment, null, 2) : '';
      await handlePaste(clipboard, snapshot);
    } catch (err) {
      alert(err.message);
    }
  });

  // 文档区直接 Ctrl/⌘+V：剪贴板事件是同步可用的三类 MIME。
  $('docView').addEventListener('paste', (e) => {
    e.preventDefault();
    const dt = e.clipboardData;
    const clipboard = { html: dt.getData('text/html') || undefined, plain: dt.getData('text/plain') || undefined };
    const fragRaw = safeGetCustom(dt, 'application/x-local-fragment');
    if (fragRaw) { try { clipboard.fragment = JSON.parse(fragRaw); } catch { /* 交给协商层 */ } }
    handlePaste(clipboard, readTargetInputs());
  });
}

function safeGetCustom(dt, type) {
  try { return dt.getData(type); } catch { return undefined; }
}

(async function main() {
  bindEvents();
  await ensureDocument();
  renderDoc();
  renderResult(null);
})();
