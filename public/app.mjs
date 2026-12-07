// 浏览器端逻辑：原生 ES Module + fetch，无任何框架或构建步骤。
const $ = (sel) => document.querySelector(sel);

let catalog = null;        // 原始 fixture
let editor = null;         // { roots, pins, lock } 可编辑输入
let lastResult = null;     // 最近一次决议响应

const api = async (path, opts) => {
  const res = await fetch(path, opts);
  const data = await res.json();
  if (!res.ok) throw Object.assign(new Error(data.error || '请求失败'), { data });
  return data;
};

const currentInput = () => ({
  catalog: catalog.catalog,
  roots: Object.fromEntries(editor.roots.filter((r) => r.pkg)),
  pins: Object.fromEntries(editor.pins.filter((r) => r.pkg).map((r) => [r.pkg, r.value])),
  lock: Object.fromEntries(editor.lock.filter((r) => r.pkg).map((r) => [r.pkg, r.value])),
});

// ---------- 目录概览 ----------
function renderCatalog() {
  const rows = Object.entries(catalog.catalog).map(([name, versions]) => {
    const v = versions.map((e) => {
      const deps = Object.keys(e.dependencies || {});
      const peers = Object.keys(e.peerDependencies || {});
      return `<li><span class="pill">${e.version}</span>${
        deps.length ? ` 依赖 ${deps.map((d) => `<span class="pill">${d}</span>`).join(' ')}` : ''}${
        peers.length ? ` <span class="tag peer">peer ${peers.join(',')}</span>` : ''}`;
    }).join('');
    return `<tr><td><strong>${name}</strong></td><td><ul class="tight">${v}</ul></td></tr>`;
  }).join('');
  $('#catalog').innerHTML = `<table><tbody>${rows}</tbody></table>`;
}

// ---------- 可编辑三张表 ----------
function pkgOptions(selected) {
  const names = Object.keys(catalog.catalog).sort();
  return ['<option value="">（选择包）</option>']
    .concat(names.map((n) => `<option value="${n}"${n === selected ? ' selected' : ''}>${n}</option>`))
    .join('');
}

function renderTable(tbodyId, rows, placeholder) {
  const tb = $(tbodyId).querySelector('tbody');
  tb.innerHTML = rows.map((r, i) => `
    <tr>
      <td><select data-i="${i}">${pkgOptions(r.pkg)}</select></td>
      <td><input data-i="${i}" value="${r.value.replace(/"/g, '&quot;')}" placeholder="${placeholder}"></td>
      <td><button data-del="${i}" class="danger">删</button></td>
    </tr>`).join('');
  tb.querySelectorAll('select').forEach((sel) => sel.addEventListener('change', () => {
    rows[Number(sel.dataset.i)].pkg = sel.value;
  }));
  tb.querySelectorAll('input').forEach((inp) => inp.addEventListener('input', () => {
    rows[Number(inp.dataset.i)].value = inp.value;
  }));
  tb.querySelectorAll('button[data-del]').forEach((btn) => btn.addEventListener('click', () => {
    rows.splice(Number(btn.dataset.del), 1);
    refreshTables();
  }));
}

function refreshTables() {
  renderTable('#rootsTable', editor.roots, '例如 >=1.0.0 <3.0.0');
  renderTable('#pinsTable', editor.pins, '精确 x.y.z');
  renderTable('#lockTable', editor.lock, '精确 x.y.z');
}

document.querySelectorAll('button[data-add]').forEach((btn) => {
  btn.addEventListener('click', () => {
    editor[btn.dataset.add].push({ pkg: '', value: '' });
    refreshTables();
  });
});

// ---------- 决议与展示 ----------
async function runResolve(input = currentInput()) {
  const data = await api('/api/resolve', {
    method: 'POST',
    headers: { 'content-type': 'application/json' },
    body: JSON.stringify(input),
  });
  lastResult = { input, ...data };
  renderResult(data);
  return data;
}

function renderResult({ result, explanation }) {
  const s = $('#resultSummary');
  s.innerHTML = `状态：<span class="status-${result.status}">${result.status}</span>`;
  const body = $('#resultBody');
  if (result.status === 'invalid') {
    body.innerHTML = '<ul class="tight">' + result.errors.map((e) =>
      `<li><span class="tag">${e.code}</span> <span class="pill">${e.where}</span> — ${e.message}</li>`).join('') + '</ul>';
  } else if (result.status === 'unsat') {
    body.innerHTML = `<p>合法输入但无解。删除极小冲突根集合（按名逐个删除过程得到，非最小基数）：</p>
      <p>${result.conflictRoots.map((r) => `<span class="tag root">${r}</span>`).join(' ') || '<span class="muted">空集（空根可解为空选择）</span>'}</p>`;
  } else {
    body.innerHTML = `<p>选择（同包全局唯一版本）：</p><table><tbody>${
      Object.entries(result.selection).map(([k, v]) =>
        `<tr><td><strong>${k}</strong></td><td><span class="pill">${v}</span></td></tr>`).join('')
    }</tbody></table><p>旧锁改动数：<strong>${result.changedCount}</strong>（版本变化或移除各计一次，新引入不计）</p>`;
  }
  renderCandidates(explanation);
  if (result.status === 'resolved') renderClosureAndDiff(result);
  else { $('#closure').textContent = '—'; $('#lockDiff').textContent = '—'; $('#exportPanel').textContent = 'resolved 后可导出。'; }
}

function renderCandidates(explanation) {
  if (!explanation) { $('#candidates').textContent = '—'; return; }
  if (explanation.status === 'invalid') {
    $('#candidates').innerHTML = '<span class="muted">输入损坏（invalid），先修正定位错误后再看候选。</span>';
    return;
  }
  $('#candidates').innerHTML = explanation.packages.map((p) => {
    const vers = p.versions.map((c) => `
      <li class="${c.selected ? 'selected' : ''} ${c.reachableInResult ? '' : 'excluded'}">
        <span class="pill">${c.version}</span>
        ${c.selected ? '<span class="tag root">已选</span>' : (c.reachableInResult ? '' : '<span class="muted">未进入闭包</span>')}
        ${c.inAnySolution ? '' : '<span class="tag" style="border-color:#dc2626">无合法完整解</span>'}
        ${c.reasons.map((r) => `<span class="reason">· ${r}</span>`).join('')}
        <span class="reason muted">deps: ${c.dependencies.join(', ') || '∅'}；peers: ${c.peerDependencies.join(', ') || '∅'}</span>
      </li>`).join('');
    return `<div style="margin-bottom:8px"><strong>${p.name}</strong>
      ${p.isRoot ? '<span class="tag root">root</span>' : ''}
      ${p.pinned ? `<span class="tag pin">pin ${p.pinned}</span>` : ''}
      ${p.locked ? `<span class="tag lock">lock ${p.locked}</span>` : ''}
      <ul class="tight">${vers}</ul></div>`;
  }).join('');
}

// 用目录数据在客户端复算普通依赖可达闭包（peer 不扩大闭包）。
function reachableClosure(selection) {
  const reach = new Set();
  const walk = (pkg) => {
    if (reach.has(pkg) || !selection[pkg]) return;
    reach.add(pkg);
    const entry = catalog.catalog[pkg].find((e) => e.version === selection[pkg]);
    for (const dep of Object.keys(entry.dependencies || {})) walk(dep);
  };
  for (const pkg of Object.keys(currentInput().roots)) walk(pkg);
  return reach;
}

function renderClosureAndDiff(result) {
  const reach = reachableClosure(result.selection);
  $('#closure').innerHTML = [...reach].sort().map((p) =>
    `<div><strong>${p}</strong> <span class="pill">${result.selection[p]}</span></div>`).join('') || '<span class="muted">空闭包</span>';

  const lock = currentInput().lock;
  const diffs = [];
  for (const [pkg, ver] of Object.entries(lock)) {
    if (!(pkg in result.selection)) diffs.push(`<div><span class="tag lock">移除</span> ${pkg}@${ver} 已不可达，不保留</div>`);
    else if (result.selection[pkg] !== ver) diffs.push(`<div><span class="tag">变更</span> ${pkg}: ${ver} → ${result.selection[pkg]}</div>`);
    else diffs.push(`<div class="muted">${pkg}@${ver} 保持不变</div>`);
  }
  for (const [pkg, ver] of Object.entries(result.selection)) {
    if (!(pkg in lock)) diffs.push(`<div><span class="tag pin">新增（不计改动）</span> ${pkg}@${ver}</div>`);
  }
  $('#lockDiff').innerHTML = diffs.join('') || '<span class="muted">无旧锁</span>';

  $('#exportPanel').innerHTML = `导出锁（可作为下一轮 lock 输入）：<pre>${JSON.stringify(result.selection, null, 2)}</pre>`;
}

// ---------- 导出锁回读 ----------
$('#roundtripBtn').addEventListener('click', async () => {
  if (!lastResult || lastResult.result.status !== 'resolved') return;
  const input = { ...lastResult.input, lock: { ...lastResult.result.selection } };
  const data = await runResolve(input);
  const same = JSON.stringify(data.result.selection) === JSON.stringify(lastResult.result.selection);
  $('#roundtripOut').textContent =
    `回读输入.lock = 导出锁后重新决议：status=${data.result.status}，changedCount=${data.result.changedCount}\n` +
    `选择一致：${same ? '是 ✔' : '否 ✘'}\n` + JSON.stringify(data.result.selection, null, 2);
});

// ---------- 计划保存/重载 ----------
async function loadPlanList() {
  const { plans } = await api('/api/plans');
  const tb = $('#plansBody');
  if (!plans.length) { tb.innerHTML = '<tr><td colspan="4" class="muted">暂无计划</td></tr>'; return; }
  tb.innerHTML = plans.reverse().map((p) =>
    `<tr class="plan-item" data-id="${p.id}"><td>${p.createdAt.replace('T', ' ').slice(0, 19)}</td>
     <td class="status-${p.status}">${p.status}</td><td>${p.changedCount}</td><td>${p.note || ''}</td></tr>`).join('');
  tb.querySelectorAll('tr[data-id]').forEach((tr) => tr.addEventListener('click', async () => {
    const plan = await api(`/api/plans/${tr.dataset.id}`);
    loadFromInput(plan.input);
    await runResolve(plan.input);
    $('#editorHint').textContent = `已重载计划 ${plan.id}`;
  }));
}

$('#saveBtn').addEventListener('click', async () => {
  const note = prompt('计划备注（可空）：', '') ?? '';
  const plan = await api('/api/plans', {
    method: 'POST',
    headers: { 'content-type': 'application/json' },
    body: JSON.stringify({ input: currentInput(), note }),
  });
  $('#editorHint').textContent = `已保存计划 ${plan.id}`;
  await loadPlanList();
});

$('#resolveBtn').addEventListener('click', () => runResolve().catch((e) => {
  $('#resultSummary').innerHTML = `<span class="status-invalid">请求失败：${e.message}</span>`;
}));

// ---------- 初始化 ----------
function toRows(table) {
  return Object.entries(table || {}).map(([pkg, value]) => ({ pkg, value }));
}
function loadFromInput(input) {
  editor = { roots: toRows(input.roots), pins: toRows(input.pins), lock: toRows(input.lock) };
  refreshTables();
}

$('#resetBtn').addEventListener('click', async () => {
  catalog = await api('/api/catalog');
  loadFromInput(catalog);
  await runResolve();
  $('#editorHint').textContent = '已恢复 fixtures/catalog.json 输入';
});

(async function init() {
  catalog = await api('/api/catalog');
  renderCatalog();
  loadFromInput(catalog);
  await runResolve();
  await loadPlanList();
})();
