// 浏览器原生 JS，无框架、无构建。所有计算都通过服务端 /api/preview 走 src/core.mjs，
// 浏览器本身不实现分配算法，避免两套逻辑漂移。

const $ = (sel) => document.querySelector(sel);
const MAX_RESOURCES = 4;
const MAX_TENANTS = 8;

let model = {
  capacities: { cpu: 10, memory: 10 },
  tenants: [
    { id: 'A', demand: { cpu: 1, memory: 4 }, weight: 1, minUnits: 0, maxUnits: 10 },
    { id: 'B', demand: { cpu: 4, memory: 1 }, weight: 1, minUnits: 0, maxUnits: 10 },
  ],
};
let preview = null; // { input, result }
let previewStale = false;
let serverState = { version: 0, applied: null, plans: [], history: [] };

const esc = (v) =>
  String(v).replace(/[&<>"']/g, (ch) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[ch]));

function fmt(v, digits = 4) {
  if (v === null || v === undefined) return '—';
  const n = Number(v);
  if (!Number.isFinite(n)) return String(v);
  if (Math.abs(n) < 1e-12) return '0';
  const rounded = Number(n.toFixed(digits));
  return String(rounded);
}

function clone(v) {
  return JSON.parse(JSON.stringify(v));
}

async function api(path, options = {}) {
  const res = await fetch(path, {
    headers: { 'content-type': 'application/json' },
    ...options,
  });
  let body = null;
  try {
    body = await res.json();
  } catch {
    body = {};
  }
  return { ok: res.ok, status: res.status, body };
}

// ---------- 编辑器 ----------

function renderEditor() {
  const resources = Object.keys(model.capacities);
  const capRows = resources
    .map(
      (r) => `
      <span class="row" style="gap:6px; margin-right:14px">
        <input data-cap-name="${esc(r)}" value="${esc(r)}" style="width:90px" aria-label="资源名" />
        容量
        <input data-cap-val="${esc(r)}" type="number" step="any" value="${esc(model.capacities[r])}" style="width:110px" />
        <button data-del-resource="${esc(r)}" class="danger" ${resources.length <= 1 ? 'disabled' : ''}>删</button>
      </span>`
    )
    .join('');

  const head = `
    <tr>
      <th>租户 id</th><th>权重 w</th><th>保底 minUnits</th><th>上限 maxUnits</th>
      ${resources.map((r) => `<th>需求 d · ${esc(r)}</th>`).join('')}
      <th></th>
    </tr>`;
  const rows = model.tenants
    .map(
      (t, idx) => `
    <tr>
      <td><input data-id="${idx}" value="${esc(t.id)}" /></td>
      <td><input data-weight="${idx}" type="number" step="any" value="${esc(t.weight)}" /></td>
      <td><input data-min="${idx}" type="number" step="any" value="${esc(t.minUnits)}" /></td>
      <td><input data-max="${idx}" type="number" step="any" value="${esc(t.maxUnits)}" /></td>
      ${resources
        .map(
          (r) =>
            `<td class="num"><input data-demand="${idx}" data-resource="${esc(r)}" type="number" step="any" value="${esc(t.demand[r] ?? 0)}" /></td>`
        )
        .join('')}
      <td><button data-del-tenant="${idx}" class="danger" ${model.tenants.length <= 1 ? 'disabled' : ''}>删</button></td>
    </tr>`
    )
    .join('');

  $('#editorTable').innerHTML = `
    <tr><th colspan="${resources.length + 5}">
      <div class="row" style="gap:8px">${capRows}</div>
    </th></tr>
    ${head}${rows}`;

  $('#addResource').disabled = resources.length >= MAX_RESOURCES;
  $('#addTenant').disabled = model.tenants.length >= MAX_TENANTS;
  bindEditorEvents();
}

function bindEditorEvents() {
  document.querySelectorAll('[data-cap-name]').forEach((el) => {
    el.onchange = () => {
      const oldName = el.dataset.capName;
      const newName = el.value.trim();
      if (!newName || newName === oldName || model.capacities[newName] !== undefined) {
        el.value = oldName;
        return;
      }
      const resources = Object.keys(model.capacities);
      const next = { capacities: {}, tenants: [] };
      for (const r of resources) next.capacities[r === oldName ? newName : r] = model.capacities[r];
      next.tenants = model.tenants.map((t) => {
        const demand = {};
        for (const r of resources) demand[r === oldName ? newName : r] = t.demand[r];
        return { ...t, demand };
      });
      model = next;
      markStale();
      renderEditor();
    };
  });
  document.querySelectorAll('[data-cap-val]').forEach((el) => {
    el.onchange = () => {
      model.capacities[el.dataset.capVal] = Number(el.value);
      markStale();
    };
  });
  document.querySelectorAll('[data-del-resource]').forEach((el) => {
    el.onclick = () => {
      const r = el.dataset.delResource;
      if (Object.keys(model.capacities).length <= 1) return;
      delete model.capacities[r];
      model.tenants.forEach((t) => delete t.demand[r]);
      markStale();
      renderEditor();
    };
  });
  document.querySelectorAll('[data-id]').forEach((el) => {
    el.onchange = () => {
      model.tenants[Number(el.dataset.id)].id = el.value.trim() || model.tenants[Number(el.dataset.id)].id;
      markStale();
      renderEditor();
    };
  });
  ['weight', 'min', 'max'].forEach((kind) => {
    const key = { weight: 'weight', min: 'minUnits', max: 'maxUnits' }[kind];
    document.querySelectorAll(`[data-${kind}]`).forEach((el) => {
      el.onchange = () => {
        model.tenants[Number(el.dataset[kind])][key] = Number(el.value);
        markStale();
      };
    });
  });
  document.querySelectorAll('[data-demand]').forEach((el) => {
    el.onchange = () => {
      const i = Number(el.dataset.demand);
      model.tenants[i].demand[el.dataset.resource] = Number(el.value);
      markStale();
    };
  });
  document.querySelectorAll('[data-del-tenant]').forEach((el) => {
    el.onclick = () => {
      if (model.tenants.length <= 1) return;
      model.tenants.splice(Number(el.dataset.delTenant), 1);
      markStale();
      renderEditor();
    };
  });
}

function markStale() {
  previewStale = true;
  $('#btnApply').disabled = true;
  const badge = $('#previewStatus');
  if (preview) badge.innerHTML = '<span class="badge info">输入已变更，请重新计算预览</span>';
}

$('#addResource').onclick = () => {
  const resources = Object.keys(model.capacities);
  if (resources.length >= MAX_RESOURCES) return;
  let name = 'resource';
  let n = 1;
  while (model.capacities[name + n] !== undefined) n += 1;
  name = name + n;
  model.capacities[name] = 10;
  model.tenants.forEach((t) => (t.demand[name] = 0));
  markStale();
  renderEditor();
};

$('#addTenant').onclick = () => {
  if (model.tenants.length >= MAX_TENANTS) return;
  let id = 'T';
  let n = model.tenants.length + 1;
  const existing = new Set(model.tenants.map((t) => t.id));
  while (existing.has(id + n)) n += 1;
  id = id + n;
  const demand = {};
  Object.keys(model.capacities).forEach((r) => (demand[r] = 0));
  demand[Object.keys(model.capacities)[0]] = 1; // 保证至少一项正需求的初始形态
  model.tenants.push({ id, demand, weight: 1, minUnits: 0, maxUnits: 10 });
  markStale();
  renderEditor();
};

// ---------- 预览 / 方案 / 应用 ----------

async function runPreview() {
  $('#conflictBanner').hidden = true;
  const { ok, body } = await api('/api/preview', { method: 'POST', body: JSON.stringify({ input: clone(model) }) });
  if (!ok) {
    $('#previewStatus').innerHTML = '<span class="badge conflict">服务异常</span>';
    return;
  }
  const result = body.result;
  preview = { input: clone(model), result };
  previewStale = false;
  renderPreview(result);
  if (result.status === 'ok') {
    $('#btnApply').disabled = false;
  } else {
    $('#btnApply').disabled = true;
  }
}

function renderPreview(result) {
  const badge = $('#previewStatus');
  badge.innerHTML = `<span class="badge ${result.status}">${esc(result.status)}</span>`;
  const errBox = $('#inputErrors');
  if (result.errors && result.errors.length) {
    errBox.hidden = false;
    errBox.innerHTML = result.errors.map((e) => `<li>${esc(e)}</li>`).join('');
  } else {
    errBox.hidden = true;
    errBox.innerHTML = '';
  }
  if (result.status !== 'ok') {
    $('#candidatePanel').innerHTML =
      `<div class="banner conflict"><b>${esc(result.status)}</b>：不产生候选分配，也不会覆盖当前应用值。<br>${esc(
        (result.errors || []).join('；')
      )}</div>`;
    $('#usagePanel').innerHTML = '<span class="muted">无可展示的资源消耗。</span>';
    return;
  }
  $('#candidatePanel').innerHTML = allocationTable(result, true);
  $('#usagePanel').innerHTML = usageTable(result);
}

function allocationTable(result, withCompare) {
  const applied = serverState.applied;
  const rows = result.explanations
    .map((e) => {
      const tags = [];
      if (e.capped) tags.push('<span class="tag cap">上限 maxUnits</span>');
      e.saturatedResources.forEach((r) => tags.push(`<span class="tag res">饱和资源 ${esc(r)}</span>`));
      let compare = '';
      if (withCompare && applied && applied.result.allocations[e.id] !== undefined) {
        const old = applied.result.allocations[e.id];
        const delta = e.units - old;
        const cls = Math.abs(delta) < 1e-9 ? '' : delta > 0 ? 'delta-up' : 'delta-down';
        compare = `<br><span class="compare-old">旧 ${fmt(old)} → 新 ${fmt(e.units)}</span> <span class="${cls}">(${
          delta >= 0 ? '+' : ''
        }${fmt(delta)})</span>`;
      }
      return `<tr>
        <td>${esc(e.id)}</td>
        <td class="num mono">${fmt(e.units, 6)}</td>
        <td class="num mono">${fmt(e.dominantShare, 6)}</td>
        <td>${tags.join('') || '<span class="muted">—</span>'}</td>
        <td class="expl">${esc(e.message)}${compare}</td>
      </tr>`;
    })
    .join('');
  return `<table>
    <tr><th>租户</th><th>单位数 x</th><th>主导份额 s</th><th>停止增长原因</th><th>解释</th></tr>
    ${rows}
  </table>`;
}

function usageTable(result) {
  const resources = Object.keys(result.used);
  return (
    `<table><tr><th>资源</th><th>容量 C</th><th>实际消耗</th><th>剩余</th><th>使用率</th></tr>` +
    resources
      .map((r) => {
        const cap = preview.input.capacities[r];
        const used = result.used[r];
        const pct = cap > 0 ? (used / cap) * 100 : 0;
        const saturated = Math.abs(used - cap) <= 1e-9 + 1e-9 * Math.max(Math.abs(used), Math.abs(cap));
        return `<tr>
          <td>${esc(r)}</td>
          <td class="num mono">${fmt(cap, 6)}</td>
          <td class="num mono">${fmt(used, 6)}</td>
          <td class="num mono">${fmt(cap - used, 6)}</td>
          <td>
            <div class="bar ${saturated ? 'sat' : ''}"><i style="width:${Math.min(100, Math.max(0, pct)).toFixed(2)}%"></i></div>
            <span class="muted">${fmt(pct, 3)}%${saturated ? ' · 饱和' : ''}</span>
          </td>
        </tr>`;
      })
      .join('') +
    `</table><p class="expl">剩余容量不自动等于浪费：若某租户已达 maxUnits，或其增长被另一种饱和资源阻挡，这部分容量无法转化为它的配额。</p>`
  );
}

function renderApplied() {
  $('#versionBadge').textContent = serverState.version > 0 ? `v${serverState.version}` : '未应用';
  const panel = $('#appliedPanel');
  if (!serverState.applied) {
    panel.innerHTML = '<span class="muted">还没有应用过任何配额。</span>';
    return;
  }
  const a = serverState.applied;
  panel.innerHTML =
    `<p class="muted">v${a.version} · 应用于 ${esc(a.appliedAt)}</p>` + allocationTable(a.result, false);
  renderPlans();
}

function renderPlans() {
  const plans = $('#plansList');
  plans.innerHTML = serverState.plans.length
    ? serverState.plans
        .map(
          (p) =>
            `<li>${esc(p.name)} <span class="muted">(${esc(p.createdAt)})</span> ` +
            `<button data-load-plan="${esc(p.id)}">载入输入</button></li>`
        )
        .join('')
    : '<li class="muted">无</li>';
  const history = $('#historyList');
  history.innerHTML = serverState.history.length
    ? serverState.history.map((h) => `<li>v${h.version} <span class="muted">${esc(h.appliedAt)}</span></li>`).join('')
    : '<li class="muted">无</li>';
  document.querySelectorAll('[data-load-plan]').forEach((el) => {
    el.onclick = () => {
      const p = serverState.plans.find((x) => x.id === el.dataset.loadPlan);
      if (!p) return;
      model = clone(p.input);
      markStale();
      renderEditor();
    };
  });
}

async function refreshState() {
  const { body } = await api('/api/state');
  serverState = body;
  renderApplied();
  if (preview && preview.result.status === 'ok') renderPreview(preview.result);
}

$('#btnPreview').onclick = runPreview;

$('#btnSavePlan').onclick = async () => {
  const name = $('#planName').value || '未命名方案';
  const { ok, status, body } = await api('/api/plans', {
    method: 'POST',
    body: JSON.stringify({ name, input: clone(model) }),
  });
  if (!ok) {
    $('#previewStatus').innerHTML = `<span class="badge conflict">保存被拒（${esc(body.error || status)}）</span>`;
    if (body.result) renderPreview(body.result);
    return;
  }
  await refreshState();
  $('#previewStatus').innerHTML = '<span class="badge ok">方案已保存</span>';
};

$('#btnApply').onclick = async () => {
  if (!preview || previewStale || preview.result.status !== 'ok') return;
  const { ok, status, body } = await api('/api/apply', {
    method: 'POST',
    body: JSON.stringify({ version: serverState.version, input: preview.input }),
  });
  if (ok) {
    $('#conflictBanner').hidden = true;
    await refreshState();
    renderPreview(preview.result);
    $('#previewStatus').innerHTML = `<span class="badge ok">已应用 v${body.version}</span>`;
    return;
  }
  if (status === 409) {
    const banner = $('#conflictBanner');
    banner.hidden = false;
    banner.innerHTML =
      `<b>版本冲突：</b>${esc(body.message)}。` +
      ` 另一个浏览器已先应用。请点击「重新计算预览」核对候选后，再基于 v${body.currentVersion} 确认。` +
      ` <button id="recomputeAfterConflict">重新计算预览</button>`;
    await refreshState();
    $('#recomputeAfterConflict').onclick = async () => {
      await runPreview();
      if (preview.result.status === 'ok') {
        banner.hidden = true;
        $('#previewStatus').innerHTML =
          '<span class="badge info">已基于最新版本重算，请再次点击应用确认</span>';
      }
    };
    return;
  }
  $('#previewStatus').innerHTML = `<span class="badge conflict">应用被拒（${esc(body.error || status)}），旧应用值未改变</span>`;
  if (body.result) renderPreview(body.result);
};

$('#loadFixture').onclick = async () => {
  const { body } = await api('/api/fixture');
  model = clone(body);
  markStale();
  renderEditor();
};

$('#refreshState').onclick = refreshState;

renderEditor();
refreshState();
