/* public/app.js —— 针织说明校对原型前端（原生 JS，无依赖） */
'use strict';

const $ = (id) => document.getElementById(id);

const OP_LABEL = { k: 'k 下针', p: 'p 上针', yo: 'yo 空加针', dec2: 'dec2 两针并一针', sl: 'sl 滑针', turn: 'turn 回转' };
const KIND_LABEL = { castOn: '起针', k: 'k', p: 'p', yo: 'yo', dec2: 'dec2', sl: 'sl 保留' };

const state = {
  fixture: null,
  pattern: null,
  parseError: null,
  size: null,
  result: null,
  resultKind: 'live', // 'live' | 'version'
  activeVersionId: null,
  activeVersionDetail: null,
  versions: [],
  selectedRowIndex: 0,
  stepIndex: 0,
  simToken: 0,
  debounceTimer: null,
};

/* ---------------- API ---------------- */

async function apiJson(url, options = {}) {
  const res = await fetch(url, {
    headers: { 'content-type': 'application/json' },
    ...options,
  });
  let data = null;
  try { data = await res.json(); } catch { /* 非 JSON 响应 */ }
  if (!res.ok) {
    throw new Error(data?.error?.message || `HTTP ${res.status} ${res.statusText}`);
  }
  return data;
}

function toast(message, isError = false) {
  const el = $('toast');
  el.textContent = message;
  el.className = `toast${isError ? ' toast-error' : ''}`;
  clearTimeout(toast._t);
  toast._t = setTimeout(() => el.classList.add('hidden'), 3200);
  el.classList.remove('hidden');
}

/* ---------------- JSON 编辑器与路径定位 ---------------- */

function tryParseEditor() {
  const text = $('patternEditor').value;
  try {
    const obj = JSON.parse(text);
    if (!obj || typeof obj !== 'object' || Array.isArray(obj)) throw new Error('根节点必须是对象');
    if (!obj.castOn || typeof obj.castOn !== 'object') throw new Error('缺少 castOn 对象');
    if (!Array.isArray(obj.rows)) throw new Error('缺少 rows 数组');
    return { obj, error: null };
  } catch (err) {
    return { obj: null, error: err.message };
  }
}

function refreshParseStatus() {
  const { error } = tryParseEditor();
  const el = $('editorParseStatus');
  if (error) {
    state.parseError = error;
    el.textContent = `JSON 无效：${error}`;
    el.className = 'editor-parse-status bad';
  } else {
    state.parseError = null;
    el.textContent = 'JSON 有效';
    el.className = 'editor-parse-status ok';
  }
}

/**
 * 轻量 JSON 位置解析：记录每个路径（JSON.stringify(path 段数组)）对应的值区间。
 * 用于把错误的 operationPath 定位回 textarea 中的具体源码位置。
 */
function buildPathRanges(text) {
  const ranges = new Map();
  let i = 0;
  const n = text.length;
  const ws = () => { while (i < n && /\s/.test(text[i])) i += 1; };

  function parseString() {
    // 入口假定 text[i] === '"'
    const start = i;
    i += 1;
    while (i < n) {
      const c = text[i];
      if (c === '\\') { i += 2; continue; }
      if (c === '"') { i += 1; return text.slice(start, i); }
      i += 1;
    }
    return text.slice(start, i);
  }

  function parseValue(path) {
    ws();
    const start = i;
    const c = text[i];
    if (c === '"') {
      parseString();
      ranges.set(JSON.stringify(path), { start, end: i });
      return;
    }
    if (c === '{') {
      i += 1;
      ws();
      if (text[i] === '}') { i += 1; ranges.set(JSON.stringify(path), { start, end: i }); return; }
      for (;;) {
        ws();
        const keyText = parseString();
        const key = JSON.parse(keyText);
        ws();
        if (text[i] === ':') i += 1;
        parseValue(path.concat(key));
        ws();
        if (text[i] === ',') { i += 1; continue; }
        if (text[i] === '}') { i += 1; break; }
        break;
      }
      ranges.set(JSON.stringify(path), { start, end: i });
      return;
    }
    if (c === '[') {
      i += 1;
      ws();
      if (text[i] === ']') { i += 1; ranges.set(JSON.stringify(path), { start, end: i }); return; }
      let idx = 0;
      for (;;) {
        parseValue(path.concat(idx));
        idx += 1;
        ws();
        if (text[i] === ',') { i += 1; continue; }
        if (text[i] === ']') { i += 1; break; }
        break;
      }
      ranges.set(JSON.stringify(path), { start, end: i });
      return;
    }
    while (i < n && !',}]'.includes(text[i])) i += 1;
    ranges.set(JSON.stringify(path), { start, end: i });
  }

  parseValue([]);
  return ranges;
}

function locateInEditor(path) {
  if (!Array.isArray(path) || path.length === 0) return;
  const ta = $('patternEditor');
  const text = ta.value;
  const ranges = buildPathRanges(text);
  let range = ranges.get(JSON.stringify(path));
  if (!range) {
    // 回退到最长的可解析前缀
    for (let len = path.length - 1; len > 0; len -= 1) {
      range = ranges.get(JSON.stringify(path.slice(0, len)));
      if (range) break;
    }
  }
  if (!range) { toast('无法在当前 JSON 中定位该路径（内容可能已改动）', true); return; }
  ta.focus();
  ta.setSelectionRange(range.start, range.end);
  const line = text.slice(0, range.start).split('\n').length - 1;
  ta.scrollTop = Math.max(0, line * 21 - 80);
  ta.scrollIntoView({ block: 'nearest', behavior: 'smooth' });
  toast(`已定位：${pathFormat(path)}`);
}

function pathFormat(path) {
  let out = '';
  path.forEach((seg, i) => {
    if (typeof seg === 'number') out += `[${seg}]`;
    else out += i === 0 ? String(seg) : `.${seg}`;
  });
  return out;
}

/* ---------------- 试算数据流 ---------------- */

async function runLiveSimulate() {
  const parsed = tryParseEditor();
  refreshParseStatus();
  if (!parsed.obj) return;
  state.pattern = parsed.obj;
  if (!state.size) {
    state.size = Object.keys(parsed.obj.castOn)[0];
  }
  const token = ++state.simToken;
  try {
    const data = await apiJson('/api/simulate', {
      method: 'POST',
      body: JSON.stringify({ pattern: parsed.obj, size: state.size }),
    });
    if (token !== state.simToken) return; // 过期响应
    state.result = data.result;
    state.resultKind = 'live';
    state.activeVersionId = null;
    state.activeVersionDetail = null;
    clampSelection();
    renderAll();
  } catch (err) {
    toast(`试算失败：${err.message}`, true);
  }
}

function scheduleLiveSimulate() {
  clearTimeout(state.debounceTimer);
  state.debounceTimer = setTimeout(runLiveSimulate, 450);
}

async function selectSize(size) {
  state.size = size;
  state.selectedRowIndex = 0;
  state.stepIndex = 0;
  renderSizeTabs();
  if (state.resultKind === 'version' && state.activeVersionDetail?.simulations?.[size]?.result) {
    state.result = state.activeVersionDetail.simulations[size].result;
    renderAll();
    return;
  }
  await runLiveSimulate();
}

function clampSelection() {
  const rows = state.result?.rows ?? [];
  if (state.selectedRowIndex > rows.length - 1) state.selectedRowIndex = 0;
  const row = rows[state.selectedRowIndex];
  const maxStep = Math.max(0, (row?.operations?.length ?? 1) - 1);
  if (state.stepIndex > maxStep) state.stepIndex = maxStep;
}

/* ---------------- 渲染：尺码与总览 ---------------- */

function renderApiStatus(ok, text) {
  const el = $('apiStatus');
  el.textContent = text;
  el.className = `status-pill ${ok ? 'status-ok' : 'status-bad'}`;
}

function renderBoundChip() {
  const el = $('boundChip');
  if (state.resultKind === 'version' && state.activeVersionId) {
    const v = state.versions.find((x) => x.id === state.activeVersionId);
    el.textContent = `已绑定版本 ${v?.label || state.activeVersionId.slice(-6)} · ${state.size}`;
    el.className = 'status-pill status-bound';
    el.title = state.activeVersionId;
  } else {
    el.textContent = state.result ? `即时试算 · ${state.size}（未保存版本）` : '未试算';
    el.className = 'status-pill status-unknown';
  }
}

function renderSizeTabs() {
  const wrap = $('sizeTabs');
  wrap.innerHTML = '';
  const sizes = state.pattern ? Object.keys(state.pattern.castOn || {}) : [];
  for (const size of sizes) {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = `size-tab${size === state.size ? ' active' : ''}`;
    btn.textContent = size;
    btn.setAttribute('role', 'tab');
    btn.addEventListener('click', () => selectSize(size));
    wrap.appendChild(btn);
  }
}

function renderResultBadge() {
  const el = $('resultBadge');
  if (!state.result) { el.textContent = '等待试算'; el.className = 'result-badge muted'; return; }
  const n = state.result.errors.length;
  if (n === 0) {
    el.textContent = `✓ ${state.size} 全部行校验通过 · ${state.result.rows.length} 行`;
    el.className = 'result-badge ok';
  } else {
    el.textContent = `✗ ${state.size} ${n} 个错误（点击左侧条目定位）`;
    el.className = 'result-badge err';
  }
}

/* ---------------- 渲染：行列表与错误列表 ---------------- */

function renderRowList() {
  const ul = $('rowList');
  ul.innerHTML = '';
  const rows = state.result?.rows ?? [];
  if (rows.length === 0) {
    ul.innerHTML = '<li class="empty-note">当前说明没有行。</li>';
    return;
  }
  rows.forEach((row, i) => {
    const li = document.createElement('li');
    li.className = `row-item${i === state.selectedRowIndex ? ' active' : ''}${row.status === 'error' ? ' has-error' : ''}`;
    li.tabIndex = 0;
    li.innerHTML = `
      <span class="r-id"></span>
      <span class="r-dir" title="本行遍历方向"></span>
      <span class="r-flag"></span>
      <span class="r-counts"></span>`;
    li.querySelector('.r-id').textContent = row.id;
    li.querySelector('.r-dir').textContent = `${row.directionArrow} ${row.directionLabel}`;
    const flag = li.querySelector('.r-flag');
    if (row.status === 'error') { flag.textContent = '错误'; flag.className = 'r-flag err'; }
    else if (row.turn) { flag.textContent = 'turn 短行'; flag.className = 'r-flag turn'; }
    else { flag.textContent = '完整行'; flag.className = 'r-flag ok'; }
    li.querySelector('.r-counts').textContent =
      `输入 ${row.inputCount} · 输出 ${row.outputCount} · 未织 ${row.unworkedCount} · 冻结 ${row.frozenCount}`;
    li.addEventListener('click', () => selectRow(i));
    li.addEventListener('keydown', (e) => { if (e.key === 'Enter') selectRow(i); });
    ul.appendChild(li);
  });
}

function renderErrorList() {
  const ul = $('errorList');
  ul.innerHTML = '';
  const errors = state.result?.errors ?? [];
  if (errors.length === 0) {
    ul.innerHTML = '<li class="empty-note">没有错误。普通行未耗尽冻结序列、过消费、坏 repeat、尺码缺失等都会列在这里。</li>';
    return;
  }
  errors.forEach((err) => {
    const li = document.createElement('li');
    li.className = 'error-item';
    li.innerHTML = `
      <div class="e-top">
        <span class="e-code"></span>
        <span class="e-row"></span>
      </div>
      <div class="e-msg"></div>
      <span class="e-path"></span>
      <div class="e-locate">点击定位到 JSON 操作 →</div>`;
    li.querySelector('.e-code').textContent = err.code;
    li.querySelector('.e-row').textContent = `rowId=${err.rowId ?? '—'}`;
    li.querySelector('.e-msg').textContent = err.message;
    li.querySelector('.e-path').textContent = err.operationPath;
    li.addEventListener('click', () => focusError(err));
    ul.appendChild(li);
  });
}

function selectRow(index, stepIndex = 0) {
  state.selectedRowIndex = index;
  state.stepIndex = stepIndex;
  renderRowList();
  renderStepArea();
}

function focusError(err) {
  const rowIndex = Number.isInteger(err.rowIndex) ? err.rowIndex : 0;
  const row = state.result?.rows?.[rowIndex];
  let idx = 0;
  if (row) {
    idx = row.operations.findIndex((op) => !op.ok && op.operationPath === err.operationPath);
    if (idx === -1) idx = row.operations.findIndex((op) => op.operationPath === err.operationPath);
    if (idx === -1) idx = Math.max(0, row.operations.length - 1);
  }
  state.selectedRowIndex = rowIndex;
  state.stepIndex = idx;
  renderAll();
  if (Array.isArray(err.path)) locateInEditor(err.path);
}

/* ---------------- 渲染：步骤条 / 步骤详情 / 针床 ---------------- */

function currentRow() {
  return state.result?.rows?.[state.selectedRowIndex] ?? null;
}

function currentStep() {
  const row = currentRow();
  if (!row) return null;
  return row.operations[state.stepIndex] ?? null;
}

function renderStepBar() {
  const row = currentRow();
  const indicator = $('stepIndicator');
  const first = $('btnFirst');
  const prev = $('btnPrev');
  const next = $('btnNext');
  const last = $('btnLast');
  if (!row) {
    indicator.textContent = '未选择行';
    [first, prev, next, last].forEach((b) => { b.disabled = true; });
    return;
  }
  const total = row.operations.length;
  const step = currentStep();
  indicator.textContent = total === 0
    ? `行 ${row.id} · 无展开操作`
    : `行 ${row.id} · 步骤 ${state.stepIndex + 1}/${total} · ${step ? step.type : ''}${step && !step.ok ? '（失败）' : ''}`;
  first.disabled = state.stepIndex <= 0;
  prev.disabled = state.stepIndex <= 0;
  next.disabled = state.stepIndex >= total - 1;
  last.disabled = state.stepIndex >= total - 1;
}

function renderStepChips() {
  const wrap = $('stepChips');
  wrap.innerHTML = '';
  const row = currentRow();
  if (!row) return;
  row.operations.forEach((op, i) => {
    const chip = document.createElement('button');
    chip.type = 'button';
    chip.className = `step-chip${i === state.stepIndex ? ' active' : ''}${op.ok ? '' : ' failed'}`;
    const iter = op.iterations?.length ? ` #${op.iterations[op.iterations.length - 1].iteration}` : '';
    chip.innerHTML = `<span class="sc-type">${i + 1}. ${op.type}</span><span class="sc-iter">${iter}</span>`;
    chip.title = op.operationPath;
    chip.addEventListener('click', () => { state.stepIndex = i; renderStepArea(); });
    wrap.appendChild(chip);
  });
}

function idChip(id, cls = '') {
  const span = document.createElement('span');
  span.className = `id-chip ${cls}`;
  span.textContent = shortId(id);
  span.title = id;
  return span;
}

function shortId(id) {
  const m = /^cast-(\d+)$/.exec(id);
  if (m) return `C${m[1]}`;
  const s = /^st-(\d+)$/.exec(id);
  if (s) return `#${s[1]}`;
  return id;
}

function renderStepDetail() {
  const box = $('stepDetail');
  box.innerHTML = '';
  const row = currentRow();
  if (!row) { box.innerHTML = '<div class="empty-note">试算后这里显示每一步的消耗 / 产出与来源路径。</div>'; return; }
  const step = currentStep();

  const head = document.createElement('div');
  head.className = 'sd-head';
  const badge = document.createElement('span');
  badge.className = `op-badge${step?.type === 'turn' ? ' op-turn' : ''}${step && !step.ok ? ' op-fail' : ''}`;
  badge.textContent = step ? `${step.type} · ${OP_LABEL[step.type] || ''}` : (row.error ? row.error.code : row.id);
  head.appendChild(badge);

  const pathText = document.createElement('span');
  pathText.className = 'op-path';
  pathText.textContent = step?.operationPath || row.operationPath;
  head.appendChild(pathText);

  if (step?.iterations?.length) {
    const chain = document.createElement('span');
    chain.className = 'iter-chain';
    step.iterations.forEach((it) => {
      const tag = document.createElement('span');
      tag.className = 'iter-tag';
      tag.textContent = `repeat ×${it.count} 第 ${it.iteration} 次 @${it.operationPath}`;
      tag.title = it.operationPath;
      chain.appendChild(tag);
    });
    head.appendChild(chain);
  }

  const locateBtn = document.createElement('button');
  locateBtn.type = 'button';
  locateBtn.className = 'btn btn-ghost btn-small op-locate-btn';
  locateBtn.textContent = '在 JSON 中定位';
  locateBtn.addEventListener('click', () => locateInEditor(step?.path || row.error?.path || row.rowPath));
  head.appendChild(locateBtn);
  box.appendChild(head);

  const body = document.createElement('div');
  body.className = 'sd-body';

  const consumeLine = document.createElement('div');
  consumeLine.className = 'sd-line';
  consumeLine.appendChild(Object.assign(document.createElement('span'), { className: 'sd-label', textContent: '消费针' }));
  if (step) {
    if (step.consumes.length === 0) {
      consumeLine.appendChild(Object.assign(document.createElement('span'), { className: 'id-chip', textContent: '—（不消费）' }));
    } else {
      step.consumes.forEach((id) => consumeLine.appendChild(idChip(id, 'src')));
    }
  } else {
    consumeLine.appendChild(Object.assign(document.createElement('span'), { className: 'id-chip', textContent: '无步骤' }));
  }
  body.appendChild(consumeLine);

  const produceLine = document.createElement('div');
  produceLine.className = 'sd-line';
  produceLine.appendChild(Object.assign(document.createElement('span'), { className: 'sd-label', textContent: '产出针' }));
  if (step?.produces?.length) {
    step.produces.forEach((p) => {
      if (p.kind === 'sl') produceLine.appendChild(idChip(p.id, 'sl'));
      else produceLine.appendChild(idChip(p.id, 'out'));
      const note = document.createElement('span');
      note.className = 'sd-label';
      note.style.minWidth = 'auto';
      note.textContent = `[${KIND_LABEL[p.kind] || p.kind}${p.sources?.length ? ` 来源 ${p.sources.map(shortId).join('+')}` : ''}]`;
      produceLine.appendChild(note);
    });
  } else if (step?.type === 'turn') {
    produceLine.appendChild(Object.assign(document.createElement('span'), { className: 'id-chip sl', textContent: '无新针 · 反转方向' }));
  } else {
    produceLine.appendChild(Object.assign(document.createElement('span'), { className: 'id-chip', textContent: '—' }));
  }
  body.appendChild(produceLine);
  box.appendChild(body);

  if (step?.error || row.error) {
    const err = step?.error || row.error;
    const errBox = document.createElement('div');
    errBox.className = 'sd-error';
    errBox.innerHTML = `<code>${err.code}</code>：${err.message}`;
    box.appendChild(errBox);
  }

  if (step?.type === 'turn') {
    const turnNote = document.createElement('div');
    turnNote.className = 'sd-error';
    turnNote.style.color = 'var(--gold)';
    turnNote.style.borderTopColor = 'var(--line)';
    turnNote.textContent = `turn 结束本行：未织针保留在另一侧；下一行方向 ${row.directionAfter === 1 ? '→ 左→右' : '← 右→左'}，从刚形成的针段继续。`;
    box.appendChild(turnNote);
  }
}

function renderNeedle() {
  const view = $('needleView');
  const flow = $('needleFlow');
  view.innerHTML = '';
  flow.innerHTML = '';
  const row = currentRow();
  if (!row) { view.innerHTML = '<div class="needle-empty">选择一行后查看针床。</div>'; return; }
  const step = currentStep();
  const snap = step?.needle || row.needleStart;
  if (!snap) { view.innerHTML = '<div class="needle-empty">该行没有可展示的针床快照。</div>'; return; }

  // 方向横幅
  const banner = document.createElement('div');
  banner.className = 'direction-banner';
  const dirText = row.direction === 1 ? '本行方向 → 左 → 右' : '本行方向 ← 右 → 左';
  let rightText = `冻结可消费 ${row.frozenCount} 针`;
  if (step?.type === 'turn') {
    rightText = `turn 后下一行 ${row.directionAfter === 1 ? '→ 左→右' : '← 右→左'}`;
  } else if (row.status === 'error' && row.error?.code === 'UNDERCONSUMED') {
    rightText = `尚有 ${row.error.remainingCount ?? ''} 针未消费`;
  }
  banner.innerHTML = `<span>${dirText}</span><span>${rightText}</span>`;
  view.appendChild(banner);

  const frozenSet = new Set(snap.frozenOrder || []);
  const reservedSet = new Set(row.reserved || []);
  const producedKind = new Map((step?.produces || []).map((p) => [p.id, p.kind]));
  const producedSet = new Set((step?.produces || []).map((p) => p.id));

  // turn 边界在物理针列中的插入位置（见 core 投影公式）
  let markerAt = null;
  if (step?.type === 'turn') {
    if (row.direction === 1) markerAt = snap.anchorIndex + snap.worked.length;
    else markerAt = (snap.frozenOrder.length - snap.frozenPointer); // U.length
  }

  if (snap.line.length === 0) {
    view.appendChild(Object.assign(document.createElement('div'), { className: 'needle-empty', textContent: '针床上当前没有活针（计数异常，请检查 dec2/yo 平衡）。' }));
  }

  snap.line.forEach((meta, idx) => {
    if (markerAt !== null && idx === markerAt) {
      const marker = document.createElement('div');
      marker.className = 'turn-marker';
      marker.innerHTML = '<span>turn 边界</span>';
      view.appendChild(marker);
    }
    const chip = document.createElement('div');
    const kindOverride = producedKind.get(meta.id);
    const kindClass = kindOverride === 'sl' ? 'kind-sl' : `kind-${meta.kind}`;
    chip.className = `needle-chip ${kindClass}`
      + (frozenSet.has(meta.id) ? ' in-frozen' : '')
      + (reservedSet.has(meta.id) && !producedSet.has(meta.id) ? ' reserved' : '')
      + (producedSet.has(meta.id) ? ' is-produced' : '');
    const sources = (meta.sources || []).map(shortId).join('+');
    chip.title = `${meta.id} · ${KIND_LABEL[meta.kind] || meta.kind}${sources ? ` · 来源 ${sources}` : ''}`;
    const idSpan = document.createElement('span');
    idSpan.className = 'nc-id';
    idSpan.textContent = shortId(meta.id);
    const kindSpan = document.createElement('span');
    kindSpan.className = 'nc-kind';
    kindSpan.textContent = KIND_LABEL[kindOverride || meta.kind] || meta.kind;
    chip.append(idSpan, kindSpan);
    view.appendChild(chip);
  });
  if (markerAt !== null && markerAt >= snap.line.length) {
    const marker = document.createElement('div');
    marker.className = 'turn-marker';
    marker.innerHTML = '<span>turn 边界</span>';
    view.appendChild(marker);
  }

  // 本步消耗 → 产出的流向说明
  if (step) {
    if (step.type === 'turn') {
      flow.innerHTML = '<span class="flow-arrow">↻</span><span>回转：边界留在已处理段与未处理段之间，未织针保留在另一侧。</span>';
    } else if (!step.ok) {
      flow.innerHTML = `<span class="flow-arrow">✗</span><span>本操作非法，状态停在上一成功步骤：${step.error?.message || ''}</span>`;
    } else {
      const add = (node) => flow.appendChild(node);
      add(Object.assign(document.createElement('span'), { textContent: '本步：' }));
      if (step.consumes.length === 0) {
        add(idChip('∅', ''));
        add(Object.assign(document.createElement('span'), { textContent: '不消费' }));
      } else {
        step.consumes.forEach((id) => add(idChip(id, 'src')));
      }
      add(Object.assign(document.createElement('span'), { className: 'flow-arrow', textContent: '→' }));
      if (step.produces.length === 0) {
        add(Object.assign(document.createElement('span'), { textContent: '无产出' }));
      } else {
        step.produces.forEach((p) => {
          add(idChip(p.id, p.kind === 'sl' ? 'sl' : 'out'));
          add(Object.assign(document.createElement('span'), {
            textContent: `(${OP_LABEL[step.type] || step.type}${p.sources?.length ? `，来源 ${p.sources.map(shortId).join('+')}` : ''})`,
          }));
        });
      }
    }
  } else if (row.error) {
    flow.innerHTML = `<span class="flow-arrow">✗</span><span>${row.error.message}</span>`;
  } else {
    flow.textContent = '使用步骤条或步骤标签逐步查看消耗与新针。';
  }
}

function renderRowSummary() {
  const box = $('rowSummary');
  box.innerHTML = '';
  const row = currentRow();
  if (!row) return;
  const cards = [
    { value: row.directionArrow, label: '本行方向', cls: 'good' },
    { value: row.inputCount, label: '行开始活针 inputCount' },
    { value: row.outputCount, label: '行结束活针 outputCount', cls: row.outputCount < 0 ? 'warn' : '' },
    { value: row.unworkedCount, label: '未消费针 unworkedCount', cls: row.unworkedCount > 0 && row.status === 'error' ? 'warn' : '' },
    { value: row.status === 'error' ? '错误' : 'OK', label: '行状态', cls: row.status === 'error' ? 'warn' : 'good' },
  ];
  cards.forEach((c) => {
    const div = document.createElement('div');
    div.className = `stat-card ${c.cls || ''}`;
    div.innerHTML = `<div class="s-value"></div><div class="s-label"></div>`;
    div.querySelector('.s-value').textContent = c.value;
    div.querySelector('.s-label').textContent = c.label;
    box.appendChild(div);
  });
}

function renderStepArea() {
  renderStepBar();
  renderStepChips();
  renderStepDetail();
  renderNeedle();
  renderRowSummary();
}

function renderAll() {
  renderBoundChip();
  renderSizeTabs();
  renderResultBadge();
  renderRowList();
  renderErrorList();
  renderStepArea();
}

/* ---------------- 版本历史 ---------------- */

async function loadVersions() {
  try {
    const data = await apiJson('/api/versions');
    state.versions = data.versions || [];
    renderVersionList();
  } catch (err) {
    $('versionList').innerHTML = `<li class="empty-note">版本历史读取失败：${err.message}</li>`;
  }
}

function renderVersionList() {
  const ul = $('versionList');
  ul.innerHTML = '';
  if (state.versions.length === 0) {
    ul.innerHTML = '<li class="empty-note">还没有保存过版本。编辑说明后点“保存为版本”，服务会保存全文与各尺码试算结果。</li>';
    return;
  }
  state.versions.forEach((v) => {
    const li = document.createElement('li');
    li.className = `version-item${state.activeVersionId === v.id ? ' active' : ''}`;
    const badges = (v.sizes || []).map((s) => {
      const n = v.errorCounts?.[s] ?? 0;
      return `<span class="v-badge ${n === 0 ? 'ok' : 'err'}">${s}: ${n === 0 ? '通过' : `${n} 错`}</span>`;
    }).join('');
    li.innerHTML = `
      <div class="v-row1">
        <span class="v-label"></span>
        <span class="v-id" title="${v.id}"></span>
      </div>
      <div class="v-meta"><span class="v-time"></span>${badges}</div>
      <div class="v-actions">
        <button type="button" class="btn btn-primary btn-small act-review">回看绑定结果</button>
        <button type="button" class="btn btn-ghost btn-small act-load">载入编辑器继续改</button>
      </div>`;
    li.querySelector('.v-label').textContent = v.label;
    li.querySelector('.v-id').textContent = v.id.slice(-10);
    li.querySelector('.v-time').textContent = new Date(v.createdAt).toLocaleString('zh-CN', { hour12: false });
    li.querySelector('.act-review').addEventListener('click', (e) => { e.stopPropagation(); reviewVersion(v.id); });
    li.querySelector('.act-load').addEventListener('click', (e) => { e.stopPropagation(); loadVersionToEditor(v.id, false); });
    li.addEventListener('click', () => reviewVersion(v.id));
    ul.appendChild(li);
  });
}

async function reviewVersion(id) {
  try {
    const data = await apiJson(`/api/versions/${encodeURIComponent(id)}`);
    const version = data.version;
    state.activeVersionId = id;
    state.activeVersionDetail = version;
    state.resultKind = 'version';
    $('patternEditor').value = JSON.stringify(version.pattern, null, 2);
    refreshParseStatus();
    state.pattern = version.pattern;
    if (!version.sizes?.includes(state.size)) state.size = version.sizes?.[0] || Object.keys(version.pattern.castOn)[0];
    state.selectedRowIndex = 0;
    state.stepIndex = 0;
    const stored = version.simulations?.[state.size]?.result;
    if (stored) state.result = stored;
    else await selectSize(state.size);
    renderAll();
    renderVersionList();
    toast(`已回看版本 ${version.label}：结果与该版本说明绑定`);
  } catch (err) {
    toast(`回看失败：${err.message}`, true);
  }
}

async function loadVersionToEditor(id, bind) {
  try {
    const data = await apiJson(`/api/versions/${encodeURIComponent(id)}`);
    $('patternEditor').value = JSON.stringify(data.version.pattern, null, 2);
    refreshParseStatus();
    state.activeVersionId = null;
    state.activeVersionDetail = null;
    state.resultKind = 'live';
    await runLiveSimulate();
    renderVersionList();
    toast('已把历史版本载入编辑器（未绑定，修改后请重新保存）');
  } catch (err) {
    toast(`载入失败：${err.message}`, true);
  }
}

async function saveVersion() {
  const parsed = tryParseEditor();
  refreshParseStatus();
  if (!parsed.obj) { toast('JSON 无效，无法保存版本', true); return; }
  const label = $('versionLabel').value.trim();
  const btn = $('btnSaveVersion');
  btn.disabled = true;
  try {
    const data = await apiJson('/api/versions', {
      method: 'POST',
      body: JSON.stringify({ pattern: parsed.obj, label }),
    });
    const version = data.detail;
    state.activeVersionId = version.id;
    state.activeVersionDetail = version;
    state.resultKind = 'version';
    state.pattern = parsed.obj;
    if (!version.sizes.includes(state.size)) state.size = version.sizes[0];
    state.selectedRowIndex = 0;
    state.stepIndex = 0;
    state.result = version.simulations[state.size].result;
    $('versionLabel').value = '';
    await loadVersions();
    renderAll();
    toast(`版本已保存：${version.label}（含 ${version.sizes.join('/')} 试算结果）`);
  } catch (err) {
    toast(`保存失败：${err.message}`, true);
  } finally {
    btn.disabled = false;
  }
}

/* ---------------- 初始化与事件绑定 ---------------- */

async function init() {
  // 服务健康检查
  try {
    const health = await apiJson('/api/health');
    renderApiStatus(true, `服务已连接 · ${health.service}`);
  } catch {
    renderApiStatus(false, '服务未连接：请运行 node server.mjs');
  }

  // 载入公开示例
  try {
    const fixture = await apiJson('/api/fixture');
    state.fixture = fixture;
    $('patternEditor').value = JSON.stringify(fixture.pattern, null, 2);
    refreshParseStatus();
    state.pattern = fixture.pattern;
    state.size = (fixture.sizes || Object.keys(fixture.pattern.castOn))[0];
    await runLiveSimulate();
  } catch (err) {
    $('patternEditor').value = '';
    refreshParseStatus();
    toast(`示例载入失败：${err.message}`, true);
  }

  $('btnSimulate').addEventListener('click', runLiveSimulate);
  $('btnSaveVersion').addEventListener('click', saveVersion);
  $('btnRefreshHistory').addEventListener('click', loadVersions);
  $('btnFormat').addEventListener('click', () => {
    const parsed = tryParseEditor();
    if (!parsed.obj) { toast('JSON 无效，无法格式化', true); return; }
    $('patternEditor').value = JSON.stringify(parsed.obj, null, 2);
    refreshParseStatus();
    scheduleLiveSimulate();
  });
  $('btnFixture').addEventListener('click', async () => {
    try {
      const fixture = await apiJson('/api/fixture');
      $('patternEditor').value = JSON.stringify(fixture.pattern, null, 2);
      refreshParseStatus();
      state.activeVersionId = null;
      state.resultKind = 'live';
      state.size = (fixture.sizes || Object.keys(fixture.pattern.castOn))[0];
      state.selectedRowIndex = 0;
      state.stepIndex = 0;
      await runLiveSimulate();
      toast('已重新载入 fixtures/knitting.json 示例');
    } catch (err) { toast(err.message, true); }
  });

  const ta = $('patternEditor');
  ta.addEventListener('input', () => {
    refreshParseStatus();
    // 任何编辑都使历史版本绑定失效，右侧转为当前文本的即时试算。
    if (state.resultKind === 'version') {
      state.resultKind = 'live';
      state.activeVersionId = null;
      state.activeVersionDetail = null;
      renderBoundChip();
      renderVersionList();
    }
    scheduleLiveSimulate();
  });
  ta.addEventListener('keydown', (e) => {
    if ((e.ctrlKey || e.metaKey) && e.key === 'Enter') { e.preventDefault(); runLiveSimulate(); }
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 's') { e.preventDefault(); saveVersion(); }
  });

  $('btnFirst').addEventListener('click', () => { state.stepIndex = 0; renderStepArea(); });
  $('btnPrev').addEventListener('click', () => { state.stepIndex = Math.max(0, state.stepIndex - 1); renderStepArea(); });
  $('btnNext').addEventListener('click', () => {
    const total = currentRow()?.operations.length ?? 0;
    state.stepIndex = Math.min(total - 1, state.stepIndex + 1);
    renderStepArea();
  });
  $('btnLast').addEventListener('click', () => {
    const total = currentRow()?.operations.length ?? 0;
    state.stepIndex = Math.max(0, total - 1);
    renderStepArea();
  });

  await loadVersions();
  renderAll();
}

document.addEventListener('DOMContentLoaded', init);
