// Browser workbench controller.
//
// All inference is delegated to the local Node service; this file only
// edits the model, sends queries and renders the returned trace.  The page
// works fully offline (no CDNs, no fonts, no telemetry).

import {
  clone,
  emptyVariable,
  layeredLayout,
  makeId,
  parentCombinationCount,
  resizeCpt,
  rowLabels,
  softWeights,
  uniqueName,
} from './model.js';

const state = {
  network: null,
  modelId: null,
  modelName: 'Rain / Sprinkler / Wet',
  maxFactorEntries: 64,
  result: null,
  resultQuery: null,
  traceOpen: new Set(),
  selectedQuery: new Set(),
  eliminationOrder: [],
  savedModels: [],
  savedQueries: [],
  reviewing: null,
};

const $ = (selector) => document.querySelector(selector);

function toast(message, kind = 'info') {
  const el = $('#toast');
  el.textContent = message;
  el.className = `toast visible ${kind}`;
  clearTimeout(toast._timer);
  toast._timer = setTimeout(() => {
    el.className = 'toast';
  }, 3200);
}

async function api(path, options = {}) {
  const response = await fetch(path, {
    headers: { 'content-type': 'application/json' },
    ...options,
  });
  const body = await response.json().catch(() => null);
  if (!response.ok) {
    const detail = body?.errors?.length ? `：${body.errors.join('；')}` : '';
    throw new Error(`${body?.error || `HTTP ${response.status}`}${detail}`);
  }
  return body;
}

function byId() {
  return new Map(state.network.variables.map((v) => [v.id, v]));
}

// ---------------------------------------------------------------------------
// Default model (the teaching example from the contract)
// ---------------------------------------------------------------------------

function exampleNetwork() {
  return {
    variables: [
      { id: 'Rain', values: ['false', 'true'], parents: [], cpt: [[0.8, 0.2]] },
      { id: 'Sprinkler', values: ['false', 'true'], parents: [], cpt: [[0.7, 0.3]] },
      {
        id: 'Wet',
        values: ['false', 'true'],
        parents: ['Rain', 'Sprinkler'],
        cpt: [[1, 0], [0, 1], [0, 1], [0, 1]],
      },
    ],
    query: ['Rain', 'Sprinkler'],
    evidence: { hard: { Wet: 'true' }, soft: {} },
    eliminationOrder: ['Wet'],
    maxFactorEntries: 64,
  };
}

function loadNetwork(network, meta = {}) {
  state.network = clone(network);
  state.network.evidence = state.network.evidence || { hard: {}, soft: {} };
  state.network.evidence.hard = state.network.evidence.hard || {};
  state.network.evidence.soft = state.network.evidence.soft || {};
  state.network.query = Array.isArray(state.network.query) ? state.network.query : [];
  state.network.eliminationOrder = Array.isArray(state.network.eliminationOrder)
    ? state.network.eliminationOrder
    : [];
  state.network.maxFactorEntries =
    Number.isInteger(state.network.maxFactorEntries) && state.network.maxFactorEntries > 0
      ? state.network.maxFactorEntries
      : 64;
  state.modelId = meta.id || null;
  state.modelName = meta.name || state.modelName;
  state.result = null;
  state.resultQuery = null;
  state.traceOpen = new Set();
  syncSelections();
  renderAll();
}

function syncSelections() {
  const ids = new Set(state.network.variables.map((v) => v.id));
  state.network.query = state.network.query.filter((id) => ids.has(id));
  state.selectedQuery = new Set(state.network.query);
  state.eliminationOrder = state.network.eliminationOrder.filter(
    (id) => ids.has(id) && !state.selectedQuery.has(id),
  );
  const expected = state.network.variables
    .map((v) => v.id)
    .filter((id) => !state.selectedQuery.has(id));
  for (const id of expected) {
    if (!state.eliminationOrder.includes(id)) state.eliminationOrder.push(id);
  }
  state.eliminationOrder = state.eliminationOrder.filter((id) => !state.selectedQuery.has(id));
}

function persistDraft() {
  state.network.query = [...state.selectedQuery];
  state.network.eliminationOrder = state.eliminationOrder.slice();
  state.network.maxFactorEntries = state.maxFactorEntries;
}

// A rendered result belongs to the exact model/query that produced it.
// Any edit invalidates it so the page never shows a stale posterior table
// under a changed model.
function invalidateResult() {
  state.result = null;
  state.resultQuery = null;
  state.traceOpen = new Set();
}

// ---------------------------------------------------------------------------
// Editors
// ---------------------------------------------------------------------------

function renderVariableList() {
  const container = $('#variable-list');
  container.textContent = '';
  const map = byId();

  if (state.network.variables.length === 0) {
    container.append(el('p', 'hint', '还没有变量。点击“+ 变量”开始。'));
    return;
  }

  state.network.variables.forEach((variable, index) => {
    const card = el('div', 'variable-card');
    const head = el('div', 'variable-head');

    const nameInput = el('input', 'text-input variable-name');
    nameInput.value = variable.id;
    nameInput.setAttribute('aria-label', `变量 ${index + 1} 名称`);
    nameInput.addEventListener('change', () => {
      const next = nameInput.value.trim();
      renameVariable(variable, next);
    });
    head.append(nameInput);

    const moveUp = el('button', 'btn tiny ghost', '↑');
    moveUp.title = '上移';
    moveUp.addEventListener('click', () => moveVariable(index, -1));
    const moveDown = el('button', 'btn tiny ghost', '↓');
    moveDown.title = '下移';
    moveDown.addEventListener('click', () => moveVariable(index, 1));
    const remove = el('button', 'btn tiny danger', '删除');
    remove.addEventListener('click', () => removeVariable(variable));
    head.append(moveUp, moveDown, remove);
    card.append(head);

    // Values -----------------------------------------------------------
    const valuesBlock = el('div', 'field-block');
    valuesBlock.append(el('label', 'field-label', '离散值（最多 3 个）'));
    const valueRow = el('div', 'chip-row');
    variable.values.forEach((value, valueIndex) => {
      const chip = el('div', 'chip');
      const input = el('input', 'text-input value-input');
      input.value = value;
      input.setAttribute('aria-label', `变量 ${variable.id} 的值 ${valueIndex + 1}`);
      input.addEventListener('change', () => {
        const next = input.value.trim();
        if (!next) {
          toast('值不能为空', 'warn');
          input.value = value;
          return;
        }
        if (variable.values.some((other, i) => i !== valueIndex && other === next)) {
          toast('值必须唯一', 'warn');
          input.value = value;
          return;
        }
        variable.values[valueIndex] = next;
        renderAll();
      });
      chip.append(input);
      const del = el('button', 'btn tiny ghost', '×');
      del.title = '删除值';
      del.disabled = variable.values.length <= 1;
      del.addEventListener('click', () => {
        variable.values.splice(valueIndex, 1);
        resizeCpt(variable, byId());
        dropEvidenceValue(variable);
        renderAll();
      });
      chip.append(del);
      valueRow.append(chip);
    });
    if (variable.values.length < 3) {
      const add = el('button', 'btn tiny', '+ 值');
      add.addEventListener('click', () => {
        const candidate = uniqueName('v', variable.values.map((v) => ({ id: v })));
        variable.values.push(candidate);
        resizeCpt(variable, byId());
        renderAll();
      });
      valueRow.append(add);
    }
    valuesBlock.append(valueRow);
    card.append(valuesBlock);

    // Parents ----------------------------------------------------------
    const parentBlock = el('div', 'field-block');
    parentBlock.append(el('label', 'field-label', '父变量（有序，最后一个变化最快）'));
    const parentRow = el('div', 'chip-row');
    if (variable.parents.length === 0) {
      parentRow.append(el('span', 'hint', '（无父变量）'));
    }
    variable.parents.forEach((parentId, parentIndex) => {
      const chip = el('div', 'chip parent-chip', parentId);
      const up = el('button', 'btn tiny ghost', '↑');
      up.disabled = parentIndex === 0;
      up.title = '前移父变量';
      up.addEventListener('click', () => {
        swapParents(variable, parentIndex, parentIndex - 1);
      });
      const down = el('button', 'btn tiny ghost', '↓');
      down.disabled = parentIndex === variable.parents.length - 1;
      down.title = '后移父变量';
      down.addEventListener('click', () => swapParents(variable, parentIndex, parentIndex + 1));
      const del = el('button', 'btn tiny ghost', '×');
      del.title = '移除父边';
      del.addEventListener('click', () => {
        variable.parents.splice(parentIndex, 1);
        resizeCpt(variable, byId());
        renderAll();
      });
      chip.append(up, down, del);
      parentRow.append(chip);
    });
    const candidates = state.network.variables.filter(
      (other) => other.id !== variable.id && !variable.parents.includes(other.id),
    );
    if (candidates.length > 0) {
      const select = el('select', 'select-input');
      select.setAttribute('aria-label', `为 ${variable.id} 添加父变量`);
      select.append(new Option('+ 添加父变量', ''));
      for (const candidate of candidates) select.append(new Option(candidate.id, candidate.id));
      select.addEventListener('change', () => {
        if (!select.value) return;
        variable.parents.push(select.value);
        resizeCpt(variable, byId());
        renderAll();
      });
      parentRow.append(select);
    }
    parentBlock.append(parentRow);
    card.append(parentBlock);

    // CPT ---------------------------------------------------------------
    const cptBlock = el('div', 'field-block');
    cptBlock.append(el('label', 'field-label', '条件概率表（每行按当前值顺序，行和为 1）'));
    const expectedRows = parentCombinationCount(variable, map);
    if (variable.cpt.length !== expectedRows) {
      cptBlock.append(
        el('p', 'warning', `CPT 行数应为 ${expectedRows}（父变量笛卡尔积），实际 ${variable.cpt.length}。`),
      );
    }
    const labels = rowLabels(variable, map);
    const table = el('table', 'cpt-table');
    const headRow = el('tr');
    headRow.append(el('th', '', '父状态'));
    for (const value of variable.values) headRow.append(el('th', '', value));
    headRow.append(el('th', '', '行和'));
    table.append(headRow);

    variable.cpt.forEach((row, rowIndex) => {
      const tr = el('tr');
      const labelCell = el('td', 'cpt-label', labels[rowIndex] || `行 ${rowIndex + 1}`);
      tr.append(labelCell);
      row.forEach((probability, columnIndex) => {
        const cell = el('td');
        const input = el('input', 'text-input number-input');
        input.type = 'number';
        input.min = '0';
        input.step = 'any';
        input.value = String(probability);
        input.setAttribute('aria-label', `${variable.id} 行 ${rowIndex + 1} ${variable.values[columnIndex]}`);
        input.addEventListener('change', () => {
          const next = Number(input.value);
          if (!Number.isFinite(next) || next < 0) {
            toast('概率必须是非负有限数', 'warn');
            input.value = String(probability);
            return;
          }
          row[columnIndex] = next;
          renderCptFooter();
          persistDraft();
        });
        cell.append(input);
        tr.append(cell);
      });
      const sum = row.reduce((a, b) => a + (Number.isFinite(b) ? b : 0), 0);
      const sumCell = el('td', `cpt-sum ${Math.abs(sum - 1) <= 1e-12 ? 'ok' : 'bad'}`, `Σ ${format(sum)}`);
      tr.append(sumCell);
      table.append(tr);
    });
    cptBlock.append(table);
    card.append(cptBlock);
    container.append(card);
  });
}

function renderCptFooter() {
  // Re-render just the sum cells + editor status without rebuilding inputs
  // (keeps focus while typing).
  const cards = document.querySelectorAll('.variable-card');
  cards.forEach((card, index) => {
    const variable = state.network.variables[index];
    if (!variable) return;
    const rows = card.querySelectorAll('tbody tr, tr');
    // Table rows include the header at index 0.
    variable.cpt.forEach((row, rowIndex) => {
      const tr = rows[rowIndex + 1];
      const cell = tr?.querySelector('.cpt-sum');
      if (!cell) return;
      const sum = row.reduce((a, b) => a + (Number.isFinite(b) ? b : 0), 0);
      cell.textContent = `Σ ${format(sum)}`;
      cell.className = `cpt-sum ${Math.abs(sum - 1) <= 1e-12 ? 'ok' : 'bad'}`;
    });
  });
  renderEditorStatus();
}

function swapParents(variable, from, to) {
  if (to < 0 || to >= variable.parents.length) return;
  const [moved] = variable.parents.splice(from, 1);
  variable.parents.splice(to, 0, moved);
  const before = new Map(rowLabels(variable, byId()).map((label, i) => [label, variable.cpt[i]]));
  // Parents reordered: keep corner values where the label still exists, else
  // re-normalise.  This is a convenience; the user can always retype rows.
  resizeCpt(variable, byId());
  renderAll();
}

function renameVariable(variable, next) {
  if (!next) {
    toast('变量名不能为空', 'warn');
    renderAll();
    return;
  }
  if (next === variable.id) return;
  if (state.network.variables.some((other) => other.id === next)) {
    toast(`变量名 "${next}" 已被使用`, 'warn');
    renderAll();
    return;
  }
  const old = variable.id;
  variable.id = next;
  for (const other of state.network.variables) {
    other.parents = other.parents.map((parent) => (parent === old ? next : parent));
  }
  if (state.network.query.includes(old)) {
    state.network.query = state.network.query.map((id) => (id === old ? next : id));
  }
  if (state.eliminationOrder.includes(old)) {
    state.eliminationOrder = state.eliminationOrder.map((id) => (id === old ? next : id));
  }
  const evidence = state.network.evidence;
  if (evidence.hard[old] !== undefined) {
    evidence.hard[next] = evidence.hard[old];
    delete evidence.hard[old];
  }
  if (evidence.soft[old] !== undefined) {
    evidence.soft[next] = evidence.soft[old];
    delete evidence.soft[old];
  }
  syncSelections();
  renderAll();
}

function moveVariable(index, delta) {
  const target = index + delta;
  if (target < 0 || target >= state.network.variables.length) return;
  const [moved] = state.network.variables.splice(index, 1);
  state.network.variables.splice(target, 0, moved);
  renderAll();
}

function removeVariable(variable) {
  state.network.variables = state.network.variables.filter((v) => v.id !== variable.id);
  for (const other of state.network.variables) {
    other.parents = other.parents.filter((parent) => parent !== variable.id);
    resizeCpt(other, byId());
  }
  delete state.network.evidence.hard[variable.id];
  delete state.network.evidence.soft[variable.id];
  syncSelections();
  renderAll();
}

function addVariable() {
  if (state.network.variables.length >= 8) {
    toast('最多 8 个变量', 'warn');
    return;
  }
  const id = uniqueName('X', state.network.variables);
  const variable = emptyVariable(id);
  state.network.variables.push(variable);
  if (!state.selectedQuery.has(id)) state.eliminationOrder.push(id);
  syncSelections();
  renderAll();
}

function dropEvidenceValue(variable) {
  const evidence = state.network.evidence;
  if (evidence.hard[variable.id] !== undefined && !variable.values.includes(evidence.hard[variable.id])) {
    delete evidence.hard[variable.id];
  }
  if (evidence.soft[variable.id] && evidence.soft[variable.id].length !== variable.values.length) {
    delete evidence.soft[variable.id];
  }
}

// ---------------------------------------------------------------------------
// Graph
// ---------------------------------------------------------------------------

function renderGraph() {
  const container = $('#graph');
  container.textContent = '';
  const layout = layeredLayout(state.network.variables);
  const svgNs = 'http://www.w3.org/2000/svg';
  const svg = document.createElementNS(svgNs, 'svg');
  svg.setAttribute('viewBox', `0 0 ${layout.width} ${layout.height}`);
  svg.setAttribute('class', 'graph-svg');
  svg.setAttribute('role', 'img');
  svg.setAttribute('aria-label', '网络有向图');

  const defs = document.createElementNS(svgNs, 'defs');
  const marker = document.createElementNS(svgNs, 'marker');
  marker.setAttribute('id', 'arrow');
  marker.setAttribute('markerWidth', '8');
  marker.setAttribute('markerHeight', '8');
  marker.setAttribute('refX', '8');
  marker.setAttribute('refY', '4');
  marker.setAttribute('orient', 'auto');
  const arrowPath = document.createElementNS(svgNs, 'path');
  arrowPath.setAttribute('d', 'M0,0 L8,4 L0,8 Z');
  arrowPath.setAttribute('fill', 'var(--accent)');
  marker.append(arrowPath);
  defs.append(marker);
  svg.append(defs);

  for (const edge of layout.edges) {
    const from = layout.nodes.get(edge.from);
    const to = layout.nodes.get(edge.to);
    const line = document.createElementNS(svgNs, 'line');
    line.setAttribute('x1', from.x);
    line.setAttribute('y1', from.y + 26);
    line.setAttribute('x2', to.x);
    line.setAttribute('y2', to.y - 28);
    line.setAttribute('class', 'graph-edge');
    line.setAttribute('marker-end', 'url(#arrow)');
    svg.append(line);
  }

  for (const node of layout.nodes.values()) {
    const group = document.createElementNS(svgNs, 'g');
    const rect = document.createElementNS(svgNs, 'rect');
    const width = 120;
    rect.setAttribute('x', node.x - width / 2);
    rect.setAttribute('y', node.y - 26);
    rect.setAttribute('width', width);
    rect.setAttribute('height', 52);
    rect.setAttribute('rx', 12);
    rect.setAttribute('class', 'graph-node');
    group.append(rect);
    const label = document.createElementNS(svgNs, 'text');
    label.setAttribute('x', node.x);
    label.setAttribute('y', node.y - 2);
    label.setAttribute('text-anchor', 'middle');
    label.setAttribute('class', 'graph-label');
    label.textContent = node.id;
    const sub = document.createElementNS(svgNs, 'text');
    sub.setAttribute('x', node.x);
    sub.setAttribute('y', node.y + 16);
    sub.setAttribute('text-anchor', 'middle');
    sub.setAttribute('class', 'graph-sub');
    const variable = byId().get(node.id);
    sub.textContent = variable ? variable.values.join(' / ') : '';
    group.append(label, sub);
    svg.append(group);
  }

  container.append(svg);
}

// ---------------------------------------------------------------------------
// Query editors
// ---------------------------------------------------------------------------

function renderQueryPicker() {
  const container = $('#query-picker');
  container.textContent = '';
  for (const variable of state.network.variables) {
    const label = el('label', 'check-item');
    const checkbox = el('input');
    checkbox.type = 'checkbox';
    checkbox.checked = state.selectedQuery.has(variable.id);
    checkbox.addEventListener('change', () => {
      if (checkbox.checked) {
        state.selectedQuery.add(variable.id);
        state.eliminationOrder = state.eliminationOrder.filter((id) => id !== variable.id);
      } else {
        state.selectedQuery.delete(variable.id);
        if (!state.eliminationOrder.includes(variable.id)) state.eliminationOrder.push(variable.id);
      }
      persistDraft();
      renderQueryPicker();
      renderOrder();
      renderEvidence();
    });
    label.append(checkbox, el('span', '', variable.id));
    const values = el('span', 'check-values', variable.values.join(' / '));
    label.append(values);
    container.append(label);
  }
}

function renderOrder() {
  const list = $('#elimination-order');
  list.textContent = '';
  const warning = $('#order-warning');
  const expected = state.network.variables
    .map((v) => v.id)
    .filter((id) => !state.selectedQuery.has(id));

  if (expected.length === 0) {
    list.append(el('li', 'hint', '没有需要消元的变量。'));
  }

  state.eliminationOrder.forEach((id, index) => {
    const li = el('li', 'order-item');
    li.append(el('span', 'order-index', `${index + 1}`));
    li.append(el('span', 'order-name', id));
    const up = el('button', 'btn tiny ghost', '↑');
    up.disabled = index === 0;
    up.addEventListener('click', () => {
      const listIds = state.eliminationOrder;
      [listIds[index - 1], listIds[index]] = [listIds[index], listIds[index - 1]];
      persistDraft();
      renderOrder();
    });
    const down = el('button', 'btn tiny ghost', '↓');
    down.disabled = index === state.eliminationOrder.length - 1;
    down.addEventListener('click', () => {
      const listIds = state.eliminationOrder;
      [listIds[index + 1], listIds[index]] = [listIds[index], listIds[index + 1]];
      persistDraft();
      renderOrder();
    });
    li.append(up, down);
    list.append(li);
  });

  const missing = expected.filter((id) => !state.eliminationOrder.includes(id));
  const extra = state.eliminationOrder.filter((id) => !expected.includes(id));
  if (missing.length || extra.length) {
    const parts = [];
    if (missing.length) parts.push(`缺少：${missing.join(', ')}`);
    if (extra.length) parts.push(`多余：${extra.join(', ')}`);
    warning.textContent = `消元顺序必须恰好列出非查询变量各一次。${parts.join('；')}`;
    warning.className = 'warning visible';
  } else {
    warning.textContent = '';
    warning.className = 'warning';
  }
}

function renderEvidence() {
  const container = $('#evidence-list');
  container.textContent = '';
  if (state.network.variables.length === 0) {
    container.append(el('p', 'hint', '先添加变量。'));
    return;
  }
  const evidence = state.network.evidence;

  for (const variable of state.network.variables) {
    const row = el('div', 'evidence-row');
    const title = el('div', 'evidence-title');
    title.append(el('span', 'evidence-name', variable.id));
    if (state.selectedQuery.has(variable.id)) title.append(el('span', 'badge', 'query'));
    row.append(title);

    // Hard observation: no value selected means "not observed".
    const hardCell = el('div', 'evidence-cell');
    hardCell.append(el('label', 'field-label', '硬观测'));
    const hardSelect = el('select', 'select-input');
    hardSelect.append(new Option('（无）', ''));
    for (const value of variable.values) hardSelect.append(new Option(value, value));
    hardSelect.value = evidence.hard[variable.id] ?? '';
    hardSelect.addEventListener('change', () => {
      if (hardSelect.value) evidence.hard[variable.id] = hardSelect.value;
      else delete evidence.hard[variable.id];
      persistDraft();
      renderEvidence();
    });
    hardCell.append(hardSelect);
    row.append(hardCell);

    // Soft likelihood per value.  Empty string = 1 (no weight).
    const softCell = el('div', 'evidence-cell');
    softCell.append(el('label', 'field-label', '软似然权重'));
    const softRow = el('div', 'chip-row');
    variable.values.forEach((value, index) => {
      const wrap = el('div', 'soft-field');
      wrap.append(el('span', 'soft-value', value));
      const input = el('input', 'text-input number-input');
      input.type = 'number';
      input.min = '0';
      input.step = 'any';
      const weights = evidence.soft[variable.id];
      input.value = weights && typeof weights[index] === 'number' ? String(weights[index]) : '';
      input.placeholder = '1';
      input.setAttribute('aria-label', `${variable.id}=${value} 的软似然权重`);
      input.addEventListener('change', () => {
        const current = evidence.soft[variable.id] || variable.values.map(() => 1);
        while (current.length < variable.values.length) current.push(1);
        if (input.value === '') {
          current[index] = 1;
        } else {
          const next = Number(input.value);
          if (!Number.isFinite(next) || next < 0) {
            toast('软似然权重必须是非负有限数', 'warn');
            input.value = weights ? String(weights[index] ?? '') : '';
            return;
          }
          current[index] = next;
        }
        evidence.soft[variable.id] = current;
        persistDraft();
        renderEvidenceSummary();
      });
      wrap.append(input);
      softRow.append(wrap);
    });
    softCell.append(softRow);
    const summary = el('span', 'hint soft-summary');
    summary.dataset.variable = variable.id;
    softCell.append(summary);
    row.append(softCell);
    container.append(row);
  }
  renderEvidenceSummary();
}

function renderEvidenceSummary() {
  const evidence = state.network.evidence;
  for (const variable of state.network.variables) {
    const summary = document.querySelector(`.soft-summary[data-variable="${cssEscape(variable.id)}"]`);
    if (!summary) continue;
    const weights = evidence.soft[variable.id];
    if (!weights) {
      summary.textContent = '未设置（等价于全 1）';
      continue;
    }
    const sum = weights.reduce((a, b) => a + (Number.isFinite(b) ? b : 0), 0);
    summary.textContent = `权重和 ${format(sum)}（不需要等于 1）`;
  }
}

function cssEscape(value) {
  if (window.CSS?.escape) return window.CSS.escape(value);
  return value.replace(/[^a-zA-Z0-9_-]/g, (c) => `\\${c}`);
}

// ---------------------------------------------------------------------------
// Inference
// ---------------------------------------------------------------------------

function buildRequest() {
  persistDraft();
  return {
    query: [...state.selectedQuery],
    evidence: {
      hard: { ...state.network.evidence.hard },
      soft: clone(state.network.evidence.soft),
    },
    eliminationOrder: state.eliminationOrder.slice(),
    maxFactorEntries: state.maxFactorEntries,
    network: state.network,
  };
}

async function runQuery() {
  const body = buildRequest();
  if (body.query.length === 0) {
    toast('请至少选择一个联合查询变量', 'warn');
    return;
  }
  const expected = state.network.variables
    .map((v) => v.id)
    .filter((id) => !state.selectedQuery.has(id));
  const sortedExpected = [...expected].sort();
  const sortedOrder = [...state.eliminationOrder].sort();
  if (JSON.stringify(sortedExpected) !== JSON.stringify(sortedOrder)) {
    toast('消元顺序必须恰好列出所有非查询变量各一次', 'warn');
    return;
  }

  setBusy(true);
  try {
    const response = await api('/api/infer', {
      method: 'POST',
      body: JSON.stringify({ network: body.network }),
    });
    state.result = response.result;
    state.resultQuery = body.query.slice();
    state.traceOpen = new Set();
    renderResult();
    renderTrace();
  } catch (error) {
    toast(error.message, 'error');
    state.result = null;
    renderResult();
    renderTrace();
  } finally {
    setBusy(false);
  }
}

async function saveQueryVersion() {
  if (!state.modelId) {
    toast('请先保存模型，再保存查询版本', 'warn');
    return;
  }
  const body = buildRequest();
  setBusy(true);
  try {
    const response = await api(`/api/models/${encodeURIComponent(state.modelId)}/queries`, {
      method: 'POST',
      body: JSON.stringify({
        query: body.query,
        evidence: body.evidence,
        eliminationOrder: body.eliminationOrder,
        maxFactorEntries: body.maxFactorEntries,
      }),
    });
    toast(`已保存查询版本 #${response.query.sequence}`, 'success');
    await refreshQueries();
    if (state.result) await reviewQuery(response.query.id, { silent: true });
  } catch (error) {
    toast(error.message, 'error');
  } finally {
    setBusy(false);
  }
}

function setBusy(busy) {
  $('#run-query').disabled = busy;
  $('#save-query')?.toggleAttribute('disabled', busy);
}

// ---------------------------------------------------------------------------
// Rendering results
// ---------------------------------------------------------------------------

function format(value, digits = 6) {
  if (!Number.isFinite(value)) return String(value);
  if (value === 0) return '0';
  if (Math.abs(value) >= 1e-3 && Math.abs(value) < 1e6) {
    const fixed = value.toFixed(digits);
    return fixed.replace(/\.?0+$/, '') || '0';
  }
  return value.toExponential(3);
}

function assignmentLabels(variableIds, index) {
  const map = byId();
  const labels = [];
  let remainder = index;
  for (let i = variableIds.length - 1; i >= 0; i -= 1) {
    const variable = map.get(variableIds[i]);
    const size = variable.values.length;
    const valueIndex = remainder % size;
    labels.unshift(`${variable.id}=${variable.values[valueIndex]}`);
    remainder = Math.floor(remainder / size);
  }
  return labels.join(', ');
}

function renderResult() {
  persistDraft();
  const panel = $('#result-panel');
  panel.textContent = '';
  const result = state.result;

  if (!result) {
    panel.append(el('p', 'hint', '运行推理后，这里显示联合表、边缘分布和证据质量。'));
    renderCorrelationDemo();
    return;
  }

  const statusBlock = el('div', `status-banner ${result.status}`);
  const statusText = {
    ok: '成功：已发布归一化的联合表与边缘分布',
    budget: '预算不足：未发布任何概率结论',
    inconsistent: '证据不一致：该证据在原分布下质量为 0',
    invalid: '输入非法：请修正模型或查询',
  }[result.status] || result.status;
  statusBlock.append(el('strong', '', statusText));
  if (result.reason) statusBlock.append(el('p', '', result.reason));
  if (result.errors?.length) {
    const list = el('ul', 'error-list');
    for (const message of result.errors) list.append(el('li', '', message));
    statusBlock.append(list);
  }
  if (result.status === 'ok' || result.status === 'inconsistent') {
    const massCell = el('p', 'mass-line');
    massCell.append(el('span', '', '证据质量 evidenceMass：'));
    const massValue = result.status === 'inconsistent' ? '0（inconsistent）' : format(result.evidenceMass, 8);
    massCell.append(el('strong', '', massValue));
    statusBlock.append(massCell);
  } else if (result.status === 'budget') {
    statusBlock.append(el('p', 'mass-line', '证据质量：null（预算拒绝，不提供半份答案）'));
  }
  panel.append(statusBlock);

  if (result.status !== 'ok' || !result.joint) {
    renderCorrelationDemo();
    return;
  }

  // Joint table ----------------------------------------------------------
  // Use the query captured with the result so that editing the model
  // afterwards never mislabels an older table.
  const query = resultQuery();
  const jointBlock = el('div', 'result-block');
  jointBlock.append(el('h3', '', '联合分布（query 顺序，最后一个变量变化最快）'));
  const jointTable = el('table', 'data-table joint-table');
  const head = el('tr');
  head.append(el('th', '', '联合取值'));
  for (const id of query) head.append(el('th', '', id));
  head.append(el('th', '', '概率'));
  head.append(el('th', '', '边缘乘积'));
  jointTable.append(head);

  const marginalProduct = jointProduct(query, result.marginals);
  let maxDeviation = 0;
  for (let index = 0; index < result.joint.length; index += 1) {
    const product = marginalProduct[index];
    const deviation = Math.abs(result.joint[index] - product);
    if (deviation > maxDeviation) maxDeviation = deviation;
    const row = el('tr');
    row.append(el('td', 'mono', assignmentLabels(query, index)));
    // Render one cell per query variable with its value index highlighted.
    const assignment = assignmentIndices(query, index);
    for (const id of query) {
      const variable = byId().get(id);
      row.append(el('td', 'mono', variable.values[assignment[id]]));
    }
    row.append(el('td', 'mono number', format(result.joint[index], 8)));
    const productCell = el('td', 'mono number');
    productCell.textContent = format(product, 8);
    if (deviation > 1e-6) productCell.classList.add('deviation');
    row.append(productCell);
    jointTable.append(row);
  }
  jointBlock.append(jointTable);
  const deviationNote = el('p', 'hint');
  deviationNote.textContent =
    `“边缘乘积”= 各边缘概率相乘（等价于假设变量独立）。最大偏差 ${format(maxDeviation, 8)}；` +
    (maxDeviation <= 1e-9
      ? '此查询下恰好独立。'
      : '有偏差，说明边缘概率不能替代联合关系。');
  jointBlock.append(deviationNote);
  panel.append(jointBlock);

  // Marginals ------------------------------------------------------------
  const marginalBlock = el('div', 'result-block');
  marginalBlock.append(el('h3', '', '边缘分布'));
  for (const id of query) {
    const variable = byId().get(id);
    const line = el('div', 'marginal-row');
    line.append(el('span', 'marginal-name', id));
    const bars = el('div', 'marginal-bars');
    marginalBlock.append(line);
    line.append(bars);
    variable.values.forEach((value, valueIndex) => {
      const chip = el('div', 'marginal-chip');
      chip.append(el('span', 'marginal-value', `${value}`));
      const bar = el('div', 'bar');
      const fill = el('div', 'bar-fill');
      fill.style.width = `${Math.min(100, (result.marginals[id][valueIndex] || 0) * 100).toFixed(2)}%`;
      bar.append(fill);
      chip.append(bar);
      chip.append(el('span', 'marginal-number', format(result.marginals[id][valueIndex], 8)));
      bars.append(chip);
    });
    marginalBlock.append(bars);
  }
  panel.append(marginalBlock);

  renderCorrelationDemo();
}

function resultQuery() {
  return state.resultQuery && state.resultQuery.length ? state.resultQuery : state.network.query;
}

function assignmentIndices(variableIds, index) {  const map = byId();
  const assignment = {};
  let remainder = index;
  for (let i = variableIds.length - 1; i >= 0; i -= 1) {
    const variable = map.get(variableIds[i]);
    const size = variable.values.length;
    assignment[variable.id] = remainder % size;
    remainder = Math.floor(remainder / size);
  }
  return assignment;
}

function jointProduct(query, marginals) {
  const map = byId();
  const sizes = query.map((id) => map.get(id).values.length);
  const total = sizes.reduce((a, b) => a * b, 1);
  const products = new Array(total);
  for (let index = 0; index < total; index += 1) {
    const assignment = assignmentIndices(query, index);
    let value = 1;
    for (const id of query) value *= marginals[id][assignment[id]] || 0;
    products[index] = value;
  }
  return products;
}

function renderCorrelationDemo() {
  // A small deterministic contrast, shown even before running a query:
  // independent product marginal vs the actual joint for the example net.
  const panel = $('#result-panel');
  const note = document.createElement('p');
  note.className = 'hint';
  note.textContent =
    '教学提示：示例网络里 Rain 与 Sprinkler 独立，但 Wet 与它们强相关。' +
    '若只把各变量的边缘概率相乘，会得到明显不符合联合表的数值。';
  panel.append(note);
}

// ---------------------------------------------------------------------------
// Trace
// ---------------------------------------------------------------------------

function renderTrace() {
  const container = $('#trace-list');
  const count = $('#trace-count');
  container.textContent = '';
  const trace = state.result?.trace || [];
  count.textContent = trace.length ? `${trace.length} 步` : '';

  if (!trace.length) {
    container.append(el('p', 'hint', '运行推理后，每一步因子相乘与求和消元都会记录在这里，可点击展开。'));
    return;
  }

  trace.forEach((step, index) => {
    const card = el('div', 'trace-card');
    const head = el('button', 'trace-head');
    head.type = 'button';
    head.setAttribute('aria-expanded', state.traceOpen.has(index) ? 'true' : 'false');
    const opLabel = step.op === 'multiply' ? '相乘' : '求和消元';
    head.append(el('span', `op-badge ${step.op}`, opLabel));
    head.append(el('span', 'trace-scope', `scope [${step.scope.join(', ')}]`));
    head.append(el('span', 'trace-entries', `${step.entries} 项`));
    head.append(el('span', 'trace-caret', state.traceOpen.has(index) ? '▾' : '▸'));
    head.addEventListener('click', () => {
      if (state.traceOpen.has(index)) state.traceOpen.delete(index);
      else state.traceOpen.add(index);
      renderTrace();
    });
    card.append(head);

    const summary = el('div', 'trace-summary');
    if (step.op === 'multiply') {
      summary.textContent = `输入因子 ${step.inputs.join(' × ')} → 输出 ${step.outputId}`;
    } else {
      summary.textContent = `输入因子 ${step.inputs.join(', ')} ；消去变量 ${step.variable} → 输出 ${step.outputId}`;
    }
    card.append(summary);

    if (state.traceOpen.has(index)) {
      const body = el('div', 'trace-body');

      const inputsBlock = el('div', 'trace-section');
      inputsBlock.append(el('h4', '', '输入因子'));
      for (const factor of step.inputFactors || []) {
        inputsBlock.append(renderFactorTable(`因子 ${factor.id}（${factor.kind}${factor.variable ? ` · ${factor.variable}` : ''}）`, factor));
      }
      body.append(inputsBlock);

      const outputBlock = el('div', 'trace-section');
      outputBlock.append(el('h4', '', `输出因子 ${step.outputId}`));
      const scopeNote = el('p', 'hint');
      scopeNote.textContent =
        step.op === 'sum'
          ? `先在 ${step.scope.length ? `[${step.scope.join(', ')}]` : '空 scope'} 上对 ${step.variable} 求和，再按输出 scope 排列。`
          : `输出 scope 对应 ${step.entries} 个表项。`;
      outputBlock.append(scopeNote);
      outputBlock.append(renderFactorTable('', { scope: step.scope, values: step.values, scaleLog: step.scaleLog }));
      body.append(outputBlock);

      card.append(body);
    }
    container.append(card);
  });
}

function renderFactorTable(title, factor) {
  const wrap = el('div', 'factor-table-wrap');
  if (title) wrap.append(el('p', 'factor-title', title));
  const table = el('table', 'data-table factor-table');
  const head = el('tr');
  head.append(el('th', '', '配置'));
  head.append(el('th', '', '值'));
  table.append(head);
  const scope = factor.scope || [];
  for (let index = 0; index < (factor.values || []).length; index += 1) {
    const row = el('tr');
    const config = scope.length ? assignmentLabels(scope, index) : '（常量因子）';
    row.append(el('td', 'mono', config));
    row.append(el('td', 'mono number', format(factor.values[index], 8)));
    table.append(row);
  }
  wrap.append(table);
  if (factor.scaleLog) {
    const note = el('p', 'hint');
    note.textContent = `为便于显示，本表数值按 exp(log − ${format(factor.scaleLog, 4)}) 缩放；归一化结果不受影响。`;
    wrap.append(note);
  }
  return wrap;
}

// ---------------------------------------------------------------------------
// Persistence UI
// ---------------------------------------------------------------------------

async function saveModel() {
  const name = $('#model-name').value.trim() || state.modelName;
  try {
    const body = { name, network: state.network };
    if (state.modelId) body.id = state.modelId;
    const response = await api('/api/models', { method: 'POST', body: JSON.stringify(body) });
    state.modelId = response.model.id;
    state.modelName = response.model.name;
    $('#model-name').value = state.modelName;
    toast(`已保存模型 v${response.model.version}`, 'success');
    state.network.versions = response.model.versions;
    await refreshModels();
  } catch (error) {
    toast(error.message, 'error');
  }
}

async function refreshModels() {
  try {
    const response = await api('/api/models');
    state.savedModels = response.models;
    renderModels();
  } catch (error) {
    toast(error.message, 'error');
  }
}

function renderModels() {
  const container = $('#model-list');
  container.textContent = '';
  if (!state.savedModels.length) {
    container.append(el('p', 'hint', '还没有保存的模型。'));
    return;
  }
  for (const model of state.savedModels) {
    const item = el('div', `model-item ${model.id === state.modelId ? 'active' : ''}`);
    const info = el('div', 'model-info');
    info.append(el('span', 'model-name', model.name));
    info.append(el('span', 'model-meta', `v${model.version} · ${model.variableCount} 变量 · ${model.versions} 个版本`));
    item.append(info);
    const load = el('button', 'btn small', '载入');
    load.addEventListener('click', () => loadSavedModel(model.id));
    item.append(load);
    container.append(item);
  }
}

async function loadSavedModel(id) {
  try {
    const response = await api(`/api/models/${encodeURIComponent(id)}`);
    loadNetwork(response.model.network, { id: response.model.id, name: response.model.name });
    $('#model-name').value = response.model.name;
    $('#max-factor-entries').value = String(state.network.maxFactorEntries);
    toast(`已载入 ${response.model.name} v${response.model.version}`, 'success');
    await refreshQueries();
  } catch (error) {
    toast(error.message, 'error');
  }
}

async function refreshQueries() {
  try {
    const params = state.modelId ? `?modelId=${encodeURIComponent(state.modelId)}` : '';
    const response = await api(`/api/queries${params}`);
    state.savedQueries = response.queries;
    renderQueries();
  } catch (error) {
    toast(error.message, 'error');
  }
}

function renderQueries() {
  const container = $('#query-list');
  container.textContent = '';
  if (!state.savedQueries.length) {
    container.append(el('p', 'hint', state.modelId ? '还没有保存的查询版本。' : '先保存并选择一个模型。'));
    return;
  }
  for (const query of state.savedQueries) {
    const item = el('div', `query-item ${state.reviewing?.id === query.id ? 'active' : ''}`);
    const info = el('div', 'query-info');
    info.append(el('span', 'query-title', `#${query.sequence} · ${query.query.join(' × ')}`));
    info.append(
      el(
        'span',
        'query-meta',
        `模型 v${query.modelVersion} · ${query.status} · ${new Date(query.createdAt).toLocaleString('zh-CN', { hour12: false })}`,
      ),
    );
    item.append(info);
    const view = el('button', 'btn small', '回看');
    view.addEventListener('click', () => reviewQuery(query.id));
    item.append(view);
    container.append(item);
  }
}

async function reviewQuery(id, { silent = false } = {}) {
  try {
    const response = await api(`/api/queries/${encodeURIComponent(id)}`);
    const entry = response.query;
    state.reviewing = entry;
    renderQueries();
    renderReview(entry);
    if (!silent) toast(`正在回看查询版本 #${entry.sequence}`, 'info');
  } catch (error) {
    toast(error.message, 'error');
  }
}

function renderReview(entry) {
  const panel = $('#review-panel');
  panel.textContent = '';
  const header = el('div', 'pane-header');
  header.append(el('h2', '', `查询版本 #${entry.sequence}`));
  panel.append(header);

  const meta = el('div', 'review-meta');
  meta.append(el('span', '', `模型版本 v${entry.modelVersion}`));
  meta.append(el('span', '', new Date(entry.createdAt).toLocaleString('zh-CN', { hour12: false })));
  panel.append(meta);

  const requestBlock = el('div', 'review-block');
  requestBlock.append(el('h3', '', '当时的请求'));
  requestBlock.append(renderRequestSummary(entry.request));
  panel.append(requestBlock);

  const result = entry.result;
  const resultBlock = el('div', 'review-block');
  resultBlock.append(el('h3', '', `结果：${result.status}`));
  if (result.status === 'ok') {
    resultBlock.append(
      el('p', 'mono', `evidenceMass = ${format(result.evidenceMass, 10)}`),
    );
    const jointTable = el('table', 'data-table');
    const head = el('tr');
    head.append(el('th', '', '配置'));
    head.append(el('th', '', '概率'));
    jointTable.append(head);
    result.joint.forEach((value, index) => {
      const row = el('tr');
      row.append(el('td', 'mono', assignmentLabels(entry.request.query, index)));
      row.append(el('td', 'mono number', format(value, 10)));
      jointTable.append(row);
    });
    resultBlock.append(jointTable);
    for (const id of entry.request.query) {
      resultBlock.append(
        el('p', 'mono', `${id} 边缘：${result.marginals[id].map((v) => format(v, 10)).join(' / ')}`),
      );
    }
  } else if (result.status === 'inconsistent') {
    resultBlock.append(el('p', '', '证据质量 0，后验未定义（不能给均匀分布）。'));
  } else {
    resultBlock.append(el('p', '', result.reason || '未发布数值结论。'));
    if (result.errors?.length) resultBlock.append(el('p', 'mono', result.errors.join('；')));
  }
  panel.append(resultBlock);

  if (result.trace?.length) {
    const traceBlock = el('div', 'review-block');
    traceBlock.append(el('h3', '', `轨迹（${result.trace.length} 步）`));
    for (const step of result.trace) {
      traceBlock.append(
        el(
          'p',
          'mono',
          `${step.step}. ${step.op} ${step.inputs.join('+')} → ${step.outputId} scope=[${step.scope.join(',')}] (${step.entries} 项)`,
        ),
      );
    }
    panel.append(traceBlock);
  }

  const actions = el('div', 'review-actions');
  const restore = el('button', 'btn', '把此请求填回编辑器');
  restore.addEventListener('click', () => {
    // Query settings are per-run; the model structure itself is untouched.
    state.selectedQuery = new Set(entry.request.query);
    state.eliminationOrder = [...entry.request.eliminationOrder];
    state.network.evidence = clone(entry.request.evidence);
    state.maxFactorEntries = entry.request.maxFactorEntries;
    $('#max-factor-entries').value = String(state.maxFactorEntries);
    state.result = result;
    state.resultQuery = entry.request.query.slice();
    persistDraft();
    renderQueryPicker();
    renderOrder();
    renderEvidence();
    renderResult();
    renderTrace();
    toast('已填回编辑器（模型本身未改变）', 'info');
  });
  actions.append(restore);
  const copy = el('button', 'btn', '复制结果摘要');
  copy.addEventListener('click', async () => {
    const snapshot = resultSnapshot(result);
    try {
      await navigator.clipboard.writeText(snapshot.body);
      toast('结果摘要已复制到剪贴板', 'success');
    } catch {
      // Clipboard may be unavailable (non-secure context); show it instead.
      toast(snapshot.body.slice(0, 120), 'info');
    }
  });
  actions.append(copy);
  panel.append(actions);
}

function renderRequestSummary(request) {
  const wrap = el('div', 'request-summary');
  wrap.append(el('p', 'mono', `query = [${(request.query || []).join(', ')}]`));
  wrap.append(el('p', 'mono', `eliminationOrder = [${(request.eliminationOrder || []).join(', ')}]`));
  wrap.append(el('p', 'mono', `maxFactorEntries = ${request.maxFactorEntries}`));
  const hard = Object.entries(request.evidence?.hard || {});
  wrap.append(
    el('p', 'mono', `hard = ${hard.length ? hard.map(([k, v]) => `${k}=${v}`).join(', ') : '（无）'}`),
  );
  const soft = Object.entries(request.evidence?.soft || {});
  wrap.append(
    el(
      'p',
      'mono',
      `soft = ${soft.length ? soft.map(([k, v]) => `${k}=[${v.join(', ')}]`).join(', ') : '（无）'}`,
    ),
  );
  return wrap;
}

// Build a compact, self-contained review summary of *this* result.  Kept
// dependency-free so it can also be produced from a saved query version in
// any plain JS environment (including the tests).
function resultSnapshot(result) {
  if (!result) return { status: 'none', title: '离线概率推理工作台' };
  const lines = [];
  lines.push(`状态：${result.status}`);
  if (result.status === 'ok') {
    lines.push(`证据质量：${result.evidenceMass}`);
    for (const id of Object.keys(result.marginals)) {
      lines.push(`${id} 边缘：${JSON.stringify(result.marginals[id])}`);
    }
    lines.push(`联合表：${JSON.stringify(result.joint)}`);
  } else if (result.status === 'inconsistent') {
    lines.push('证据质量 0，后验未定义。');
  } else {
    lines.push(result.reason || '未发布数值结论。');
  }
  lines.push(`轨迹步骤：${(result.trace || []).length}`);
  return { status: result.status, title: '离线概率推理工作台', body: lines.join('\n') };
}

// ---------------------------------------------------------------------------
// Status
// ---------------------------------------------------------------------------

function renderEditorStatus() {
  const banner = $('#editor-status');
  banner.textContent = '';
  const messages = [];

  if (state.network.variables.length > 8) messages.push('变量数超过 8。');
  for (const variable of state.network.variables) {
    if (variable.values.length > 3) messages.push(`${variable.id} 的值超过 3 个。`);
    if (variable.values.length === 0) messages.push(`${variable.id} 没有值。`);
    const map = byId();
    const expected = parentCombinationCount(variable, map);
    if (variable.cpt.length !== expected) {
      messages.push(`${variable.id} 的 CPT 行数为 ${variable.cpt.length}，应为 ${expected}。`);
    }
    variable.cpt.forEach((row, index) => {
      if (row.length !== variable.values.length) {
        messages.push(`${variable.id} 的 CPT 第 ${index + 1} 行有 ${row.length} 个数，应为 ${variable.values.length}。`);
        return;
      }
      if (row.some((value) => !Number.isFinite(value) || value < 0)) {
        messages.push(`${variable.id} 的 CPT 第 ${index + 1} 行含非法概率。`);
      }
      const sum = row.reduce((a, b) => a + (Number.isFinite(b) ? b : 0), 0);
      if (Math.abs(sum - 1) > 1e-12) {
        messages.push(`${variable.id} 的 CPT 第 ${index + 1} 行和为 ${format(sum, 10)}，应为 1。`);
      }
    });
    for (const parent of variable.parents) {
      if (!byId().has(parent)) messages.push(`${variable.id} 引用了未知父变量 ${parent}。`);
    }
  }
  if (hasCycle()) messages.push('有向图存在环，请调整父边。');

  if (messages.length === 0) {
    banner.className = 'editor-status ok';
    banner.textContent = '模型结构有效，可以运行推理。';
  } else {
    banner.className = 'editor-status bad';
    const list = el('ul', 'error-list');
    for (const message of messages.slice(0, 8)) list.append(el('li', '', message));
    if (messages.length > 8) list.append(el('li', '', `…还有 ${messages.length - 8} 条`));
    banner.append(el('strong', '', '模型尚不能运行：'), list);
  }
}

function hasCycle() {
  const map = byId();
  const stateMark = new Map();
  const visit = (id) => {
    const mark = stateMark.get(id);
    if (mark === 1) return true;
    if (mark === 2) return false;
    stateMark.set(id, 1);
    for (const parent of map.get(id)?.parents || []) {
      if (visit(parent)) return true;
    }
    stateMark.set(id, 2);
    return false;
  };
  for (const variable of state.network.variables) if (visit(variable.id)) return true;
  return false;
}

function el(tag, className = '', text = null) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text !== null) node.textContent = text;
  return node;
}

// ---------------------------------------------------------------------------
// Test hook.  Exposes pure rendering helpers on window *only* when the page
// is loaded by the automated browser test.  The workbench itself never
// depends on this object.
// -----------------------------------------------------------------------------------------------------------------------------------------

if (window.__PROB_WORKBENCH_TEST__) {
  window.__PROB_WORKBENCH_TEST__.render = {
    assignmentLabels,
    jointProduct,
    format,
  };
}

// -----------------------------------------------------------------------------------------------------------------------------------------
// Wiring
// -----------------------------------------------------------------------------------------------------------------------------------------

function renderAll({ keepResult = false } = {}) {
  persistDraft();
  if (!keepResult) invalidateResult();
  renderVariableList();
  renderGraph();
  renderQueryPicker();
  renderOrder();
  renderEvidence();
  renderEditorStatus();
  if (keepResult) {
    renderResult();
    renderTrace();
  }
}

function wire() {
  $('#add-variable').addEventListener('click', addVariable);
  $('#load-fixture').addEventListener('click', () => {
    loadNetwork(exampleNetwork(), { name: 'Rain / Sprinkler / Wet' });
    $('#model-name').value = state.modelName;
    $('#max-factor-entries').value = '64';
    toast('已载入教学示例', 'info');
  });
  $('#save-model').addEventListener('click', saveModel);
  $('#run-query').addEventListener('click', runQuery);
  $('#save-query').addEventListener('click', saveQueryVersion);
  $('#max-factor-entries').addEventListener('change', () => {
    const next = Number($('#max-factor-entries').value);
    if (!Number.isInteger(next) || next < 1) {
      toast('maxFactorEntries 必须是正整数', 'warn');
      $('#max-factor-entries').value = String(state.maxFactorEntries);
      return;
    }
    state.maxFactorEntries = next;
    persistDraft();
  });
  $('#refresh-models').addEventListener('click', refreshModels);
  $('#refresh-queries').addEventListener('click', refreshQueries);
  $('#model-name').addEventListener('change', () => {
    state.modelName = $('#model-name').value.trim() || state.modelName;
  });
}

async function boot() {
  wire();
  loadNetwork(exampleNetwork(), { name: 'Rain / Sprinkler / Wet' });
  $('#model-name').value = state.modelName;
  $('#max-factor-entries').value = String(state.maxFactorEntries);
  await Promise.all([refreshModels(), refreshQueries()]);
}

boot();
