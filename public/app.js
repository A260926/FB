// 工作台前端：消息编辑、变量/槽编辑、并排预览、错误定位、历史切换。
// 仅使用浏览器原生能力；渲染结果用 DOM 节点构建，绝不拼接 HTML 后 innerHTML。

import { renderMessage, analyzeMessage, checkTranslation } from '/src/core.mjs';
import { createPreviewKeeper } from '/src/preview.mjs';

const SAFE_TAGS = ['strong', 'em', 'b', 'i', 'u', 'span', 'code', 'small', 'mark', 'sub', 'sup', 'a'];
const SAFE_TAG_SET = new Set(SAFE_TAGS);

const $ = (sel) => document.querySelector(sel);

const state = {
  project: null,
  versions: [],
  currentKey: null,
  draftSeq: 0,
  keepers: new Map(), // `${key}::${locale}` -> keeper
  textareas: new Map(), // locale -> textarea
  previewPanes: new Map(), // locale -> { badge, body }
  errors: [],
  refreshTimer: null,
};

async function api(path, options) {
  const res = await fetch(path, options);
  if (!res.ok) throw new Error(`${res.status}: ${await res.text()}`);
  return res.json();
}

function setStatus(text) {
  $('#status').textContent = text;
}

function keeperFor(key, locale) {
  const id = `${key}::${locale}`;
  if (!state.keepers.has(id)) state.keepers.set(id, createPreviewKeeper());
  return state.keepers.get(id);
}

// ---------- 数据 ----------

function varNames() {
  const p = state.project;
  const names = new Set([...Object.keys(p.values ?? {}), ...Object.keys(p.variableTypes ?? {})]);
  for (const lv of Object.values(p.localeValues ?? {})) {
    for (const k of Object.keys(lv)) names.add(k);
  }
  return [...names];
}

function effectiveValues(locale) {
  const p = state.project;
  const raw = { ...(p.values ?? {}) };
  for (const [k, v] of Object.entries(p.localeValues?.[locale] ?? {})) {
    if (v !== '' && v != null) raw[k] = v;
  }
  const out = {};
  for (const [k, v] of Object.entries(raw)) {
    if (p.variableTypes?.[k] === 'number') {
      out[k] = v === '' ? undefined : Number(v);
    } else {
      out[k] = v;
    }
  }
  return out;
}

// ---------- 渲染 ----------

function nodesToDOM(nodes) {
  const frag = document.createDocumentFragment();
  for (const n of nodes) {
    if (n.type === 'text') {
      frag.append(document.createTextNode(n.text));
    } else if (n.type === 'tag') {
      const declared = state.project.slots?.[n.name];
      const tagName = SAFE_TAG_SET.has(declared?.tag) ? declared.tag : 'span';
      const el = document.createElement(tagName); // 只生成 slots 声明的白名单标签
      el.dataset.slot = n.name;
      el.append(nodesToDOM(n.children));
      frag.append(el);
    }
  }
  return frag;
}

function refresh() {
  const p = state.project;
  const key = state.currentKey;
  if (!p || !key) return;
  state.draftSeq += 1;
  const draft = state.draftSeq;
  const sourceMsg = p.messages[key]?.[p.sourceLocale] ?? '';
  const sourceOK = analyzeMessage(sourceMsg).errors.length === 0;
  const allErrors = [];

  for (const locale of p.locales) {
    const msg = p.messages[key]?.[locale] ?? '';
    const result = renderMessage({ message: msg, locale, values: effectiveValues(locale), slots: p.slots ?? {} });
    let errors = result.errors.map((e) => ({ ...e, locale }));
    if (locale !== p.sourceLocale && sourceOK) {
      errors = errors.concat(
        checkTranslation({ source: sourceMsg, translation: msg, variableTypes: p.variableTypes ?? {} }).map(
          (e) => ({ ...e, locale }),
        ),
      );
    }
    const preview = keeperFor(key, locale).update(draft, { nodes: result.nodes, text: result.text, errors });
    updatePreviewPane(locale, preview);
    allErrors.push(...errors);
  }
  state.errors = allErrors;
  renderErrors();
}

function scheduleRefresh() {
  clearTimeout(state.refreshTimer);
  state.refreshTimer = setTimeout(refresh, 150);
}

function updatePreviewPane(locale, preview) {
  const pane = state.previewPanes.get(locale);
  if (!pane) return;
  pane.body.replaceChildren(nodesToDOM(preview.nodes));
  pane.badge.textContent = preview.stale
    ? preview.sourceVersion == null
      ? '当前草稿无效，且没有可回退的成功预览'
      : `预览来源：草稿 #${preview.sourceVersion}（当前草稿无效，保留上一版成功预览）`
    : `预览来源：草稿 #${preview.sourceVersion}`;
  pane.badge.classList.toggle('stale', preview.stale);
}

function renderErrors() {
  const list = $('#errorsList');
  list.replaceChildren();
  if (state.errors.length === 0) {
    const li = document.createElement('li');
    li.className = 'ok';
    li.textContent = '没有错误';
    list.append(li);
    return;
  }
  for (const err of state.errors) {
    const li = document.createElement('li');
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.textContent = `[${err.locale}] ${err.message}（${err.start ?? 0}–${err.end ?? 0}）`;
    btn.addEventListener('click', () => locateError(err));
    li.append(btn);
    list.append(li);
  }
}

function locateError(err) {
  const ta = state.textareas.get(err.locale);
  if (!ta) return;
  ta.focus();
  const start = Math.max(0, Math.min(err.start ?? 0, ta.value.length));
  const end = Math.max(start, Math.min(err.end ?? start, ta.value.length));
  ta.setSelectionRange(start, end);
}

// ---------- 界面构建 ----------

function buildKeySelect() {
  const sel = $('#keySelect');
  sel.replaceChildren();
  for (const key of state.project.keys ?? Object.keys(state.project.messages)) {
    const opt = document.createElement('option');
    opt.value = key;
    opt.textContent = key;
    sel.append(opt);
  }
  sel.value = state.currentKey;
}

function buildVersionSelect() {
  const sel = $('#versionSelect');
  sel.replaceChildren();
  const current = document.createElement('option');
  current.value = '';
  current.textContent = '当前工作区';
  sel.append(current);
  for (const v of [...state.versions].reverse()) {
    const opt = document.createElement('option');
    opt.value = String(v.id);
    opt.textContent = `版本 #${v.id}（${v.savedAt}）`;
    sel.append(opt);
  }
  sel.value = '';
}

function buildEditors() {
  const wrap = $('#editors');
  wrap.replaceChildren();
  state.textareas.clear();
  const p = state.project;
  for (const locale of p.locales) {
    const box = document.createElement('div');
    box.className = 'editor';
    const label = document.createElement('span');
    label.className = 'editor-label';
    label.textContent = locale === p.sourceLocale ? `${locale}（源消息）` : locale;
    const ta = document.createElement('textarea');
    ta.rows = 4;
    ta.spellcheck = false;
    ta.value = p.messages[state.currentKey]?.[locale] ?? '';
    ta.addEventListener('input', () => {
      (p.messages[state.currentKey] ??= {})[locale] = ta.value;
      scheduleRefresh();
    });
    box.append(label, ta);
    wrap.append(box);
    state.textareas.set(locale, ta);
  }
}

function buildVarsTable() {
  const p = state.project;
  const tbody = $('#varsTable tbody');
  tbody.replaceChildren();
  const thead = $('#varsTable thead tr');
  thead.replaceChildren();
  for (const title of ['名称', '类型', '默认值', ...p.locales.map((l) => `${l} 覆盖`), '']) {
    const th = document.createElement('th');
    th.textContent = title;
    thead.append(th);
  }
  for (const name of varNames()) {
    const tr = document.createElement('tr');

    const tdName = document.createElement('td');
    tdName.textContent = name;

    const tdType = document.createElement('td');
    const typeSel = document.createElement('select');
    for (const t of ['number', 'string']) {
      const opt = document.createElement('option');
      opt.value = t;
      opt.textContent = t;
      typeSel.append(opt);
    }
    typeSel.value = p.variableTypes?.[name] ?? 'string';
    typeSel.addEventListener('change', () => {
      p.variableTypes[name] = typeSel.value;
      scheduleRefresh();
    });
    tdType.append(typeSel);

    const tdDef = document.createElement('td');
    const defInput = document.createElement('input');
    defInput.value = p.values?.[name] ?? '';
    defInput.addEventListener('input', () => {
      p.values[name] = defInput.value;
      scheduleRefresh();
    });
    tdDef.append(defInput);

    tr.append(tdName, tdType, tdDef);
    for (const locale of p.locales) {
      const td = document.createElement('td');
      const input = document.createElement('input');
      input.placeholder = '（用默认值）';
      input.value = p.localeValues?.[locale]?.[name] ?? '';
      input.addEventListener('input', () => {
        p.localeValues[locale] ??= {};
        p.localeValues[locale][name] = input.value;
        scheduleRefresh();
      });
      td.append(input);
      tr.append(td);
    }
    const tdDel = document.createElement('td');
    const del = document.createElement('button');
    del.type = 'button';
    del.textContent = '删除';
    del.addEventListener('click', () => {
      delete p.values[name];
      delete p.variableTypes[name];
      for (const lv of Object.values(p.localeValues ?? {})) delete lv[name];
      buildVarsTable();
      scheduleRefresh();
    });
    tdDel.append(del);
    tr.append(tdDel);
    tbody.append(tr);
  }
}

function buildSlotsTable() {
  const p = state.project;
  const tbody = $('#slotsTable tbody');
  tbody.replaceChildren();
  for (const [name, conf] of Object.entries(p.slots ?? {})) {
    const tr = document.createElement('tr');
    const tdName = document.createElement('td');
    tdName.textContent = `<${name}>`;
    const tdTag = document.createElement('td');
    const tagSel = document.createElement('select');
    for (const t of SAFE_TAGS) {
      const opt = document.createElement('option');
      opt.value = t;
      opt.textContent = t;
      tagSel.append(opt);
    }
    tagSel.value = SAFE_TAG_SET.has(conf?.tag) ? conf.tag : 'span';
    tagSel.addEventListener('change', () => {
      p.slots[name] = { tag: tagSel.value };
      scheduleRefresh();
    });
    tdTag.append(tagSel);
    const tdDel = document.createElement('td');
    const del = document.createElement('button');
    del.type = 'button';
    del.textContent = '删除';
    del.addEventListener('click', () => {
      delete p.slots[name];
      buildSlotsTable();
      scheduleRefresh();
    });
    tdDel.append(del);
    tr.append(tdName, tdTag, tdDel);
    tbody.append(tr);
  }
}

function buildPreviews() {
  const wrap = $('#previews');
  wrap.replaceChildren();
  state.previewPanes.clear();
  for (const locale of state.project.locales) {
    const pane = document.createElement('div');
    pane.className = 'preview-pane';
    const head = document.createElement('div');
    head.className = 'preview-head';
    const title = document.createElement('strong');
    title.textContent = locale;
    const badge = document.createElement('span');
    badge.className = 'badge';
    head.append(title, badge);
    const body = document.createElement('div');
    body.className = 'preview-body';
    pane.append(head, body);
    wrap.append(pane);
    state.previewPanes.set(locale, { badge, body });
  }
}

function rebuildAll() {
  buildKeySelect();
  buildEditors();
  buildVarsTable();
  buildSlotsTable();
  buildPreviews();
  refresh();
}

// ---------- 事件 ----------

$('#keySelect').addEventListener('change', (e) => {
  state.currentKey = e.target.value;
  state.keepers.clear();
  buildEditors();
  refresh();
});

$('#addKeyBtn').addEventListener('click', () => {
  const name = window.prompt('新消息键名称：');
  if (!name) return;
  const p = state.project;
  if (p.messages[name]) {
    setStatus(`消息键 ${name} 已存在`);
    return;
  }
  p.keys = [...(p.keys ?? []), name];
  p.messages[name] = Object.fromEntries(p.locales.map((l) => [l, '']));
  state.currentKey = name;
  state.keepers.clear();
  rebuildAll();
  setStatus(`已新增消息键 ${name}`);
});

$('#addVarBtn').addEventListener('click', () => {
  const name = window.prompt('变量名：');
  if (!name) return;
  const p = state.project;
  p.values[name] = p.values[name] ?? '';
  p.variableTypes[name] = p.variableTypes[name] ?? 'string';
  buildVarsTable();
  scheduleRefresh();
});

$('#addSlotBtn').addEventListener('click', () => {
  const name = window.prompt('槽名（如 b）：');
  if (!name) return;
  const p = state.project;
  p.slots[name] = p.slots[name] ?? { tag: 'strong' };
  buildSlotsTable();
  scheduleRefresh();
});

$('#saveBtn').addEventListener('click', async () => {
  try {
    const res = await api('/api/project', {
      method: 'PUT',
      headers: { 'content-type': 'application/json' },
      body: JSON.stringify(state.project),
    });
    const st = await api('/api/state');
    state.versions = st.versions;
    buildVersionSelect();
    setStatus(`已保存版本 #${res.version.id}（${res.version.savedAt}）`);
  } catch (err) {
    setStatus(`保存失败：${err.message}`);
  }
});

$('#versionSelect').addEventListener('change', async (e) => {
  const id = e.target.value;
  try {
    if (id === '') {
      const st = await api('/api/state');
      state.project = st.project;
      setStatus('已切回当前工作区');
    } else {
      const v = await api(`/api/version?id=${encodeURIComponent(id)}`);
      state.project = v.project;
      setStatus(`查看历史版本 #${v.id}（${v.savedAt}）；再次保存将生成新版本`);
    }
    state.keepers.clear();
    state.currentKey = state.project.keys?.[0] ?? Object.keys(state.project.messages)[0];
    rebuildAll();
  } catch (err) {
    setStatus(`切换版本失败：${err.message}`);
  }
});

// ---------- 启动 ----------

async function init() {
  try {
    const st = await api('/api/state');
    state.project = st.project;
    state.versions = st.versions;
    state.currentKey = st.project.keys?.[0] ?? Object.keys(st.project.messages)[0];
    buildVersionSelect();
    rebuildAll();
    setStatus('已加载');
  } catch (err) {
    setStatus(`加载失败：${err.message}（请先运行 node server.mjs）`);
  }
}

init();
