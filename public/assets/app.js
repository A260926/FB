// 统一设置中心浏览器端：仅使用浏览器原生能力（fetch / DOM），无第三方依赖。
// 草稿按窗口分别保存，切换窗口不会把另一个窗口的覆盖编辑带过来。

const $ = (sel) => document.querySelector(sel);

const LAYER_LABEL = { default: 'default', machine: 'machine', user: 'user', window: 'window' };
const ERROR_CATEGORY = {
  LAYER_NOT_ALLOWED: '层不合法',
  TYPE_MISMATCH: '类型不匹配',
  VALUE_DOMAIN: '值域错误',
  CONSTRAINT_FAILED: '跨键约束失败',
  UNKNOWN_KEY: '未知键',
  INVALID_REQUEST: '请求不合法',
};

const state = {
  windowId: 'main',
  envelope: null,
  // 每个窗口独立的草稿：{ layer, changes: { key: value | { unset: true } } }
  drafts: new Map(),
};

function currentDraft() {
  if (!state.drafts.has(state.windowId)) {
    state.drafts.set(state.windowId, { layer: 'user', changes: {} });
  }
  return state.drafts.get(state.windowId);
}

function fmt(value) {
  if (value === undefined) return '—';
  return JSON.stringify(value);
}

async function api(path, options = {}) {
  const res = await fetch(path, {
    headers: { 'content-type': 'application/json' },
    ...options,
  });
  const payload = await res.json();
  return { status: res.status, payload };
}

async function loadState(windowId) {
  const { payload } = await api(`/api/state?window=${encodeURIComponent(windowId)}`);
  if (!payload.ok) throw new Error(payload.errors.map((e) => e.message).join('; '));
  state.windowId = windowId;
  state.envelope = payload.data;
  render();
  await refreshPreview();
}

function renderErrors(container, errors) {
  container.innerHTML = '';
  if (!errors || !errors.length) return;
  for (const err of errors) {
    const item = document.createElement('div');
    item.className = 'error-item';
    const head = document.createElement('div');
    const code = document.createElement('span');
    code.className = 'code';
    code.textContent = ERROR_CATEGORY[err.code] || err.code;
    head.appendChild(code);
    head.appendChild(document.createTextNode(err.message));
    item.appendChild(head);
    const detail = document.createElement('div');
    detail.className = 'detail';
    const extras = {};
    for (const k of ['layer', 'key', 'expectedType', 'actualType', 'allowedLayers', 'snapshot', 'constraint', 'actual']) {
      if (err[k] !== undefined) extras[k] = err[k];
    }
    detail.textContent = `code=${err.code}${Object.keys(extras).length ? ` · ${JSON.stringify(extras)}` : ''}`;
    item.appendChild(detail);
    container.appendChild(item);
  }
}

function renderSnapshotTable(tbody, values, provenance, schema) {
  tbody.innerHTML = '';
  for (const key of Object.keys(schema)) {
    const tr = document.createElement('tr');
    const tdKey = document.createElement('td');
    tdKey.textContent = key;
    const tdVal = document.createElement('td');
    tdVal.className = 'mono';
    const tdSrc = document.createElement('td');
    if (Object.prototype.hasOwnProperty.call(values, key)) {
      tdVal.textContent = fmt(values[key]);
      const badge = document.createElement('span');
      badge.className = 'badge gen';
      badge.textContent = provenance[key] || '?';
      tdSrc.appendChild(badge);
    } else {
      tdVal.innerHTML = '<span class="muted">当前模式不适用，已从有效值排除</span>';
      const reason = state.envelope.applicability[key]?.reason;
      if (reason) {
        tdSrc.innerHTML = `<span class="badge na">when ${reason.key}=${reason.equals}，实际 ${fmt(reason.actual)}</span>`;
      }
    }
    tr.append(tdKey, tdVal, tdSrc);
    tbody.appendChild(tr);
  }
}

function renderHistory() {
  const tbody = $('#historyTable').querySelector('tbody');
  tbody.innerHTML = '';
  const history = state.envelope.history || [];
  if (!history.length) {
    tbody.innerHTML = '<tr><td colspan="2" class="muted">暂无历史代次（重启后上一代会归档到这里）</td></tr>';
    return;
  }
  for (const entry of history) {
    const tr = document.createElement('tr');
    tr.className = 'history-item';
    const tdGen = document.createElement('td');
    tdGen.innerHTML = `<span class="badge gen">generation ${entry.generation}</span>`;
    const tdSnap = document.createElement('td');
    const pre = document.createElement('pre');
    pre.className = 'mono';
    pre.style.margin = '0';
    pre.textContent = JSON.stringify(entry.active, null, 2);
    tdSnap.appendChild(pre);
    tr.append(tdGen, tdSnap);
    tbody.appendChild(tr);
  }
}

function renderWindowSelect() {
  const sel = $('#windowSelect');
  const windows = new Set([...(state.envelope.windows || []), state.windowId]);
  sel.innerHTML = '';
  for (const id of windows) {
    const opt = document.createElement('option');
    opt.value = id;
    opt.textContent = id;
    if (id === state.windowId) opt.selected = true;
    sel.appendChild(opt);
  }
}

function renderDraftPanel() {
  const draft = currentDraft();
  const layerSel = $('#draftLayer');
  layerSel.innerHTML = '';
  for (const layer of ['default', 'machine', 'user', 'window']) {
    const opt = document.createElement('option');
    opt.value = layer;
    opt.textContent = LAYER_LABEL[layer];
    if (layer === draft.layer) opt.selected = true;
    layerSel.appendChild(opt);
  }

  const chips = $('#draftChips');
  chips.innerHTML = '';
  const entries = Object.entries(draft.changes);
  if (!entries.length) {
    chips.innerHTML = '<span class="muted">暂无草稿</span>';
  }
  for (const [key, change] of entries) {
    const chip = document.createElement('span');
    chip.className = 'chip';
    const isUnset = change !== null && typeof change === 'object' && change.unset === true;
    chip.innerHTML = `<strong>${key}</strong> @${draft.layer}：${isUnset ? 'unset（删除覆盖）' : fmt(change)}`;
    const btn = document.createElement('button');
    btn.textContent = '×';
    btn.title = '移除该草稿项';
    btn.onclick = () => {
      delete draft.changes[key];
      render();
      refreshPreview();
    };
    chip.appendChild(btn);
    chips.appendChild(chip);
  }
  const hasDraft = entries.length > 0;
  $('#applyBtn').disabled = !hasDraft;
  $('#clearDraftBtn').disabled = !hasDraft;
}

function makeEditor(key, spec, layer, initialValue) {
  const wrap = document.createElement('div');
  wrap.className = 'row';
  let input;
  if (Array.isArray(spec.enum)) {
    input = document.createElement('select');
    for (const v of spec.enum) {
      const opt = document.createElement('option');
      opt.value = v;
      opt.textContent = v;
      input.appendChild(opt);
    }
    if (initialValue !== undefined && spec.enum.includes(initialValue)) input.value = initialValue;
  } else if (spec.type === 'number') {
    input = document.createElement('input');
    input.type = 'number';
    if (typeof spec.min === 'number') input.min = String(spec.min);
    if (typeof spec.max === 'number') input.max = String(spec.max);
    if (initialValue !== undefined) input.value = String(initialValue);
  } else {
    input = document.createElement('input');
    input.type = 'text';
    if (initialValue !== undefined) input.value = String(initialValue ?? '');
  }
  const nullBox = document.createElement('label');
  nullBox.style.fontSize = '12px';
  nullBox.style.color = 'var(--muted)';
  if (spec.nullable === true) {
    nullBox.innerHTML = 'null 值 <input type="checkbox" />';
    const cb = nullBox.querySelector('input');
    const syncDisabled = () => { input.disabled = cb.checked; };
    cb.onchange = syncDisabled;
    syncDisabled();
    wrap._isNull = () => cb.checked;
  } else {
    nullBox.hidden = true;
  }
  const saveBtn = document.createElement('button');
  saveBtn.className = 'small primary';
  saveBtn.textContent = '写入草稿';
  const cancelBtn = document.createElement('button');
  cancelBtn.className = 'small ghost';
  cancelBtn.textContent = '取消';
  saveBtn.onclick = () => {
    const draft = currentDraft();
    if (draft.layer !== layer) {
      $('#previewStatus').textContent = `草稿当前锁定在 ${draft.layer} 层，请先清空草稿再写 ${layer} 层`;
      return;
    }
    let value;
    if (wrap._isNull && wrap._isNull()) {
      value = null;
    } else if (spec.type === 'number') {
      if (input.value.trim() === '') {
        $('#previewStatus').textContent = '请输入数字';
        return;
      }
      value = Number(input.value);
    } else {
      value = input.value;
    }
    draft.changes[key] = value;
    render();
    refreshPreview();
  };
  cancelBtn.onclick = () => render();
  wrap.append(input, nullBox, saveBtn, cancelBtn);
  return wrap;
}

function renderCards() {
  const container = $('#cards');
  container.innerHTML = '';
  const { schema, layers, active, activeProvenance, pendingRestart, provenance, applicability } = state.envelope;
  const draft = currentDraft();

  for (const [key, spec] of Object.entries(schema)) {
    const card = document.createElement('div');
    card.className = 'card';
    const app = applicability[key] || { applicable: true, reason: null };
    if (!app.applicable) card.classList.add('not-applicable');

    const head = document.createElement('div');
    head.className = 'card-head';
    head.innerHTML = `<span class="key">${key}</span>
      <span class="badge ${spec.effect}">${spec.effect === 'live' ? '立即生效' : '需重启'}</span>
      <span class="muted">${spec.type}${spec.nullable ? ' · nullable' : ''}</span>`;
    card.appendChild(head);

    if (!app.applicable && app.reason) {
      const na = document.createElement('div');
      na.style.cssText = 'margin-top:8px';
      na.innerHTML = `<span class="badge na">当前模式不适用</span>
        <span class="muted">when ${app.reason.key}=${app.reason.equals}，当前有效值为 ${fmt(app.reason.actual)}；各层值保留，切回后自动恢复</span>`;
      card.appendChild(na);
    }

    const eff = document.createElement('div');
    eff.className = 'effective';
    eff.innerHTML = `<div class="muted">当前 active：<span class="val">${Object.prototype.hasOwnProperty.call(active, key) ? fmt(active[key]) : '不适用'}</span>${activeProvenance[key] ? `（来源 ${activeProvenance[key]}）` : ''}</div>
      <div class="muted" style="margin-top:4px">pendingRestart：<span class="val pending-diff">${Object.prototype.hasOwnProperty.call(pendingRestart, key) ? fmt(pendingRestart[key]) : '不适用'}</span>${provenance[key] ? `（来源 ${provenance[key]}）` : ''}</div>`;
    card.appendChild(eff);

    const toggle = document.createElement('details');
    const summary = document.createElement('summary');
    summary.textContent = '展开四层覆盖来源与编辑';
    toggle.appendChild(summary);

    const stack = document.createElement('div');
    stack.className = 'stack open';
    for (const layer of ['default', 'machine', 'user', 'window']) {
      const allowed = spec.layers.includes(layer);
      const bag = layers[layer] || {};
      const present = Object.prototype.hasOwnProperty.call(bag, key);
      const row = document.createElement('div');
      row.className = 'layer-row';
      const isWinner = activeProvenance[key] === layer;
      if (isWinner) row.classList.add('winner');
      if (present) row.classList.add('covered');

      const name = document.createElement('div');
      name.innerHTML = `<strong>${LAYER_LABEL[layer]}</strong>${isWinner ? ' <span class="badge live">生效中</span>' : ''}`;
      const val = document.createElement('div');
      val.className = 'lval';
      val.textContent = present ? fmt(bag[key]) : '未覆盖';
      const actions = document.createElement('div');
      actions.className = 'row';

      if (allowed) {
        const editBtn = document.createElement('button');
        editBtn.className = 'small ghost';
        editBtn.textContent = '编辑写入';
        editBtn.onclick = () => {
          const existing = stack.querySelector(`[data-editor="${layer}"]`);
          if (existing) { existing.remove(); return; }
          const editor = makeEditor(key, spec, layer, present ? bag[key] : active[key]);
          editor.dataset.editor = layer;
          row.after(editor);
        };
        actions.appendChild(editBtn);
        if (present) {
          const unsetBtn = document.createElement('button');
          unsetBtn.className = 'small danger';
          unsetBtn.textContent = 'unset';
          unsetBtn.title = '删除该层覆盖，露出下一层（不会写入 null）';
          unsetBtn.onclick = () => {
            const d = currentDraft();
            if (d.layer !== layer) {
              $('#previewStatus').textContent = `草稿当前锁定在 ${d.layer} 层，请先清空草稿再操作 ${layer} 层`;
              return;
            }
            d.changes[key] = { unset: true };
            render();
            refreshPreview();
          };
          actions.appendChild(unsetBtn);
        }
      } else {
        const dis = document.createElement('span');
        dis.className = 'override-note';
        dis.textContent = 'schema 禁止该层';
        actions.appendChild(dis);
      }
      row.append(name, val, actions);
      stack.appendChild(row);
    }
    toggle.appendChild(stack);
    card.appendChild(toggle);

    if (draft.changes[key] !== undefined) {
      const note = document.createElement('div');
      note.className = 'override-note';
      note.style.marginTop = '8px';
      const c = draft.changes[key];
      const isUnset = c !== null && typeof c === 'object' && c.unset === true;
      note.textContent = `草稿待写：${draft.layer} 层 ${isUnset ? 'unset' : fmt(c)}`;
      card.appendChild(note);
    }
    container.appendChild(card);
  }
}

function renderEffectList(ul, items) {
  ul.innerHTML = '';
  if (!items.length) {
    ul.innerHTML = '<li class="muted">无</li>';
    return;
  }
  for (const item of items) {
    const li = document.createElement('li');
    li.innerHTML = `<strong>${item.key}</strong>：${item.removed ? '有效值中排除（不适用）' : `${fmt(item.before)} → ${fmt(item.after)}`}`;
    ul.appendChild(li);
  }
}

async function refreshPreview() {
  const draft = currentDraft();
  $('#draftErrors').innerHTML = '';
  $('#previewStatus').textContent = '';
  if (!Object.keys(draft.changes).length) {
    renderEffectList($('#liveEffects'), []);
    renderEffectList($('#restartEffects'), []);
    $('#applyBtn').disabled = true;
    return;
  }
  const { status, payload } = await api('/api/preview', {
    method: 'POST',
    body: JSON.stringify({ window: state.windowId, layer: draft.layer, changes: draft.changes }),
  });
  renderErrors($('#draftErrors'), payload.errors || []);
  if (status === 200 && payload.ok) {
    renderEffectList($('#liveEffects'), payload.data.liveEffects);
    renderEffectList($('#restartEffects'), payload.data.restartEffects);
    $('#applyBtn').disabled = false;
    $('#previewStatus').innerHTML = '<span class="ok-note">两种组合校验通过，可整批应用</span>';
  } else {
    renderEffectList($('#liveEffects'), payload.data?.liveEffects || []);
    renderEffectList($('#restartEffects'), payload.data?.restartEffects || []);
    $('#applyBtn').disabled = true;
    $('#previewStatus').innerHTML = '<span style="color:var(--danger);font-weight:600">校验未通过，应用将被整体拒绝</span>';
  }
}

function render() {
  if (!state.envelope) return;
  $('#generationBadge').textContent = `generation ${state.envelope.generation}`;
  renderWindowSelect();
  renderSnapshotTable(
    $('#activeTable').querySelector('tbody'),
    state.envelope.active,
    state.envelope.activeProvenance,
    state.envelope.schema,
  );
  renderSnapshotTable(
    $('#pendingTable').querySelector('tbody'),
    state.envelope.pendingRestart,
    state.envelope.provenance,
    state.envelope.schema,
  );
  renderHistory();
  renderDraftPanel();
  renderCards();
}

async function applyDraft() {
  const draft = currentDraft();
  $('#draftErrors').innerHTML = '';
  const { status, payload } = await api('/api/apply', {
    method: 'POST',
    body: JSON.stringify({ window: state.windowId, layer: draft.layer, changes: draft.changes }),
  });
  if (status === 200 && payload.ok) {
    state.drafts.set(state.windowId, { layer: draft.layer, changes: {} });
    state.envelope = payload.data;
    render();
    await refreshPreview();
  } else {
    // 整次失败：服务端 state 原样返回，页面保留草稿并显示分类错误原因。
    state.envelope = payload.data || state.envelope;
    render();
    renderErrors($('#draftErrors'), payload.errors || []);
    $('#previewStatus').innerHTML = '<span style="color:var(--danger);font-weight:600">应用失败：live 与 restart 任一组合无效时整批不落盘</span>';
  }
}

async function restart() {
  $('#draftErrors').innerHTML = '';
  const { status, payload } = await api('/api/restart', {
    method: 'POST',
    body: JSON.stringify({ window: state.windowId }),
  });
  if (status === 200 && payload.ok) {
    state.envelope = payload.data;
    render();
    await refreshPreview();
  } else {
    renderErrors($('#draftErrors'), payload.errors || []);
  }
}

$('#windowSelect').addEventListener('change', (e) => loadState(e.target.value));
$('#openWindowBtn').addEventListener('click', async () => {
  const id = $('#newWindowInput').value.trim();
  if (!id) return;
  $('#newWindowInput').value = '';
  await loadState(id);
});
$('#draftLayer').addEventListener('change', (e) => {
  const draft = currentDraft();
  draft.layer = e.target.value;
  draft.changes = {};
  render();
  refreshPreview();
});
$('#applyBtn').addEventListener('click', applyDraft);
$('#clearDraftBtn').addEventListener('click', () => {
  const draft = currentDraft();
  draft.changes = {};
  render();
  refreshPreview();
});
$('#restartBtn').addEventListener('click', restart);
$('#refreshBtn').addEventListener('click', () => loadState(state.windowId));

loadState('main').catch((err) => {
  document.body.insertAdjacentHTML('afterbegin', `<div class="panel" style="color:var(--danger)">加载失败：${err.message}</div>`);
});
