// public/app.js — 浏览器端工作面。通过 /core.mjs 直接复用与服务端相同的 LCS 计划器做即时预览；
// 真正的写入一律走 POST /api/apply（服务端经 Git 索引锁 + 原子替换完成）。

import { makeStagePlan } from '/core.mjs';

const $ = (sel, root = document) => root.querySelector(sel);
const $$ = (sel, root = document) => [...root.querySelectorAll(sel)];

const TYPE_LABEL = { replace: '替换', delete: '删除', insert: '新增' };
const DIR_META = {
  stage: { panel: 'remaining', list: '#remaining-blocks', all: '#remaining-all', btn: '#btn-stage', preview: '#stage-preview', label: '暂存' },
  unstage: { panel: 'staged', list: '#staged-blocks', all: '#staged-all', btn: '#btn-unstage', preview: '#unstage-preview', label: '撤回' },
};

let state = null;
const picked = { stage: new Set(), unstage: new Set() };
let busy = false;
let toastTimer = null;

function escapeHtml(value) {
  return String(value).replace(/[&<>"']/g, (ch) => ({
    '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;',
  })[ch]);
}

function toast(message, kind = 'ok', ms = 3600) {
  const el = $('#toast');
  el.textContent = message;
  el.className = `toast ${kind}`;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => el.classList.add('hidden'), ms);
}

function showBanner(kind, html, actions = []) {
  const banner = $('#banner');
  banner.className = `banner banner-${kind}`;
  banner.innerHTML = `<div class="banner-msg">${html}</div>`;
  for (const action of actions) {
    const btn = document.createElement('button');
    btn.className = `btn ${action.cls || ''}`;
    btn.textContent = action.label;
    btn.addEventListener('click', action.onClick);
    banner.appendChild(btn);
  }
}
function hideBanner() {
  $('#banner').className = 'banner hidden';
  $('#banner').innerHTML = '';
}

async function apiJson(url, options) {
  const res = await fetch(url, options);
  let data = null;
  try { data = await res.json(); } catch { /* 非 JSON */ }
  return { res, data };
}

async function loadHealth() {
  try {
    const { data } = await apiJson('/api/health');
    if (data?.ok) {
      $('#meta').textContent = `${data.gitVersion ?? 'git?'} · 仓 ${data.repoRoot} · 路径 ${data.path}`;
      $('#meta').title = data.repoRoot;
    }
  } catch { /* 元信息不阻塞 */ }
}

async function loadState() {
  const { res, data } = await apiJson('/api/state');
  if (!res.ok || !data?.ok) {
    renderFatalState(data);
    return false;
  }
  state = data.state;
  picked.stage.clear();
  picked.unstage.clear();
  render();
  return true;
}

function renderFatalState(data) {
  const code = data?.code ?? 'UNKNOWN';
  const message = data?.message ?? '无法读取仓库状态';
  $('#staged-blocks').innerHTML = '';
  $('#remaining-blocks').innerHTML = '';
  showBanner('error', `<b>该路径被明确拒绝，工作面不可用：</b> <code>${escapeHtml(code)}</code><br>${escapeHtml(message)}`);
  $('#meta').textContent = `状态读取失败：${code}`;
}

function eolBadge(token) {
  if (token.endsWith('\r\n')) return '<span class="eol eol-crlf" title="CRLF 行终止符（已保留）">CRLF</span>';
  if (token.endsWith('\n')) return '';
  return '<span class="eol eol-none" title="末行没有行终止符（已保留）">无末换行</span>';
}

function lineRows(lines, sign) {
  return lines.map((token) => {
    let content = token;
    if (content.endsWith('\r\n')) content = content.slice(0, -2);
    else if (content.endsWith('\n')) content = content.slice(0, -1);
    const glyph = sign === 'del' ? '−' : '+';
    return `<div class="line ${sign}"><span class="sign">${glyph}</span><code>${escapeHtml(content) || ' '}</code>${eolBadge(token)}</div>`;
  }).join('');
}

function rangeText(block) {
  const parts = [];
  if (block.oldLines.length) parts.push(`旧行 ${block.oldLineStart}${block.oldLineEnd > block.oldLineStart ? `–${block.oldLineEnd}` : ''}`);
  if (block.newLines.length) parts.push(`新行 ${block.newLineStart}${block.newLineEnd > block.newLineStart ? `–${block.newLineEnd}` : ''}`);
  if (!block.oldLines.length) parts.push(`旧侧间隙 #${block.oldStart}`);
  if (!block.newLines.length) parts.push(`新侧间隙 #${block.newStart}`);
  return parts.join(' · ');
}

function blockCard(block, dir) {
  const isPicked = picked[dir].has(block.id);
  const actionLabel = DIR_META[dir].label === '暂存' ? '暂存此块' : '撤回此块';
  return `
    <article class="block${isPicked ? ' selected' : ''}" data-block-id="${block.id}">
      <header class="block-head">
        <label class="pick">
          <input type="checkbox" data-pick-dir="${dir}" data-block-id="${block.id}" ${isPicked ? 'checked' : ''} aria-label="选择块 ${block.id}">
          <span class="bid">#${block.id}</span>
        </label>
        <span class="kind kind-${block.type}">${TYPE_LABEL[block.type] ?? block.type}</span>
        <span class="range">${escapeHtml(rangeText(block))}</span>
        <button class="btn-mini accent" data-action="apply-one" data-dir="${dir}" data-block-id="${block.id}" ${busy ? 'disabled' : ''}>${actionLabel} #${block.id}</button>
      </header>
      <div class="diff-lines">
        ${lineRows(block.oldLines, 'del')}
        ${lineRows(block.newLines, 'add')}
      </div>
    </article>`;
}

function renderBlocks() {
  if (!state) return;
  $('#staged-blocks').innerHTML = state.staged.map((b) => blockCard(b, 'unstage')).join('');
  $('#remaining-blocks').innerHTML = state.remaining.map((b) => blockCard(b, 'stage')).join('');
  $('#staged-summary').innerHTML = state.staged.length
    ? `HEAD→index 共 <b>${state.staged.length}</b> 个块（编号按 HEAD 旧侧顺序，上下文行不计入）；已选 <b id="staged-picked-count">${picked.unstage.size}</b> 块`
    : 'HEAD 与 index 一致，没有已暂存块。';
  $('#remaining-summary').innerHTML = state.remaining.length
    ? `index→worktree 共 <b>${state.remaining.length}</b> 个块；已选 <b id="remaining-picked-count">${picked.stage.size}</b> 块`
    : 'index 与 worktree 一致，没有未暂存块。';
  syncAllCheckbox('unstage', state.staged.length);
  syncAllCheckbox('stage', state.remaining.length);
  $('#btn-unstage').textContent = picked.unstage.size ? `撤回所选块（${picked.unstage.size}）` : '撤回所选块';
  $('#btn-stage').textContent = picked.stage.size ? `暂存所选块（${picked.stage.size}）` : '暂存所选块';
  $('#btn-unstage').disabled = busy || picked.unstage.size === 0;
  $('#btn-stage').disabled = busy || picked.stage.size === 0;
  renderPreview('unstage');
  renderPreview('stage');
  $('#snapshot-tag').textContent = state.snapshot ? `快照 ${state.snapshot.slice(0, 28)}… 绑定 ${state.fingerprints.headCommit?.slice(0, 10) ?? 'no-head'} / index ${state.fingerprints.indexBlob?.slice(0, 10) ?? 'null'} / wt ${state.fingerprints.worktreeSha256?.slice(0, 10) ?? 'null'}` : '';
}

function syncAllCheckbox(dir, total) {
  const all = $(DIR_META[dir].all);
  all.checked = total > 0 && picked[dir].size === total;
  all.indeterminate = picked[dir].size > 0 && picked[dir].size < total;
}

function renderPreview(dir) {
  const el = $(DIR_META[dir].preview);
  if (!state) { el.innerHTML = '<div class="preview-idle">等待状态…</div>'; return; }
  const ids = [...picked[dir]].sort((a, b) => a - b);
  if (ids.length === 0) {
    el.innerHTML = `<div class="preview-idle">勾选块后，这里用同一个 LCS 计划器即时预览“${DIR_META[dir].label}”后的新 index 与两侧块数（真正提交以服务端重算为准）。</div>`;
    return;
  }
  const plan = makeStagePlan({
    head: state.head,
    index: state.index,
    worktree: state.worktree,
    direction: dir,
    selectedBlocks: ids,
  });
  if (plan.errors.length > 0) {
    el.innerHTML = `<div class="preview-err">计划被拒绝：${plan.errors.map(escapeHtml).join('；')}</div>`;
    return;
  }
  const indexView = plan.index === null
    ? '<span class="null">null —— 新 index 中该路径条目将被删除（文件不存在）</span>'
    : plan.index === ''
      ? '<span class="empty">"" —— 新 index 保留一个存在但为空的文件（空 blob）</span>'
      : `<pre>${escapeHtml(plan.index)}</pre>`;
  el.innerHTML = `
    <div class="preview-title">本地预览 · ${DIR_META[dir].label}块 [${ids.join(', ')}] 后写入的新 index：</div>
    ${indexView}
    <div class="preview-counts">即时重算：HEAD→新 index 有 <b>${plan.staged.length}</b> 个已暂存块；新 index→原 worktree 有 <b>${plan.remaining.length}</b> 个未暂存块。</div>`;
}

function renderRaw() {
  if (!state) return;
  const renderOne = (value) => {
    if (value === null) return '<span class="null">null（文件不存在）</span>';
    if (value === '') return '<span class="empty">""（存在但为空）</span>';
    return escapeHtml(value);
  };
  $('#raw-head').innerHTML = renderOne(state.head);
  $('#raw-index').innerHTML = renderOne(state.index);
  $('#raw-worktree').innerHTML = renderOne(state.worktree);
}

function render() {
  renderBlocks();
  renderRaw();
}

function setBusy(value) {
  busy = value;
  $$('.btn-mini').forEach((b) => { b.disabled = value; });
  $('#btn-refresh').disabled = value;
  $('#btn-reset').disabled = value;
  renderBlocks();
}

async function applyDirection(dir, ids) {
  if (busy || !state) return;
  if (!ids.length) { toast('请先选择至少一个变更块', 'warn'); return; }
  hideBanner();
  setBusy(true);
  try {
    const { res, data } = await apiJson('/api/apply', {
      method: 'POST',
      headers: { 'content-type': 'application/json' },
      body: JSON.stringify({ snapshot: state.snapshot, direction: dir, selectedBlocks: ids }),
    });
    if (!res.ok || !data?.ok) {
      handleApplyError(data, dir);
      return;
    }
    state = data.state;
    picked.stage.clear();
    picked.unstage.clear();
    render();
    toast(`${DIR_META[dir].label}完成：${ids.length} 个块已写入真实索引，两侧已按新 index 重新计算`, 'ok', 4200);
  } catch (err) {
    showBanner('error', `请求失败：<code>${escapeHtml(err.message)}</code>（索引未被本页面改动）`);
  } finally {
    setBusy(false);
  }
}

function handleApplyError(data, dir) {
  const code = data?.code ?? 'UNKNOWN';
  const message = data?.message ?? '应用失败';
  const fresh = data?.details?.freshState ?? null;
  if (code === 'STALE_SNAPSHOT') {
    showBanner('error',
      `<b>409 选择快照已过期，旧请求被拒绝，索引保持不变。</b><br>${escapeHtml(message)}`,
      fresh ? [{ label: '加载服务端最新状态', cls: 'btn-primary', onClick: () => { state = fresh; picked.stage.clear(); picked.unstage.clear(); hideBanner(); render(); toast('已加载最新三基底与块编号', 'info'); } }] : []);
    toast('旧选择被 409 拒绝', 'error', 5000);
  } else if (code === 'INDEX_LOCK_BUSY') {
    showBanner('warn',
      `<b>409 真实 index.lock 被持有。</b><br>${escapeHtml(message)}<br>本工具不会强抢或删除他人的锁；等持锁进程结束后重试，或用“释放锁”清除本页面演示持有的锁。`,
      [{ label: '释放演示锁', cls: 'btn-warn', onClick: async () => { await apiJson('/api/demo/release-lock', { method: 'POST' }); hideBanner(); toast('演示锁已释放', 'ok'); } }]);
    toast('索引锁竞争，请求安全失败', 'warn', 5000);
  } else if (code === 'INVALID_PLAN') {
    const errs = data?.details?.errors ?? [];
    showBanner('error', `<b>计划被拒绝（未写入索引）：</b><br>${errs.map(escapeHtml).join('<br>')}`);
  } else if (['SYMLINK', 'GITLINK', 'UNMERGED_INDEX', 'RENAME_DETECTED', 'BINARY_FILE', 'INVALID_UTF8', 'LINE_LIMIT_EXCEEDED', 'UNSUPPORTED_MODE'].includes(code)) {
    showBanner('error', `<b>仓库状态不被第一版支持（${escapeHtml(code)}）：</b>${escapeHtml(message)}`);
  } else {
    showBanner('error', `<b>${escapeHtml(code)}</b>：${escapeHtml(message)}`);
  }
  // 出错后尽量刷新一次状态，让编号与服务端一致（但保留 banner）。
  loadState();
}

// ---------- 事件绑定（委托） ----------

document.addEventListener('change', (event) => {
  const input = event.target;
  if (input.matches('input[data-pick-dir]')) {
    const dir = input.dataset.pickDir;
    const id = Number(input.dataset.blockId);
    if (input.checked) picked[dir].add(id); else picked[dir].delete(id);
    renderBlocks();
  }
});

document.addEventListener('click', async (event) => {
  const one = event.target.closest('button[data-action="apply-one"]');
  if (one) {
    const dir = one.dataset.dir;
    await applyDirection(dir, [Number(one.dataset.blockId)]);
    return;
  }
  const bulk = event.target.closest('#btn-stage, #btn-unstage');
  if (bulk) {
    const dir = bulk.dataset.dir;
    await applyDirection(dir, [...picked[dir]].sort((a, b) => a - b));
  }
});

for (const dir of ['stage', 'unstage']) {
  $(DIR_META[dir].all).addEventListener('change', (event) => {
    const ids = state ? state[dir === 'stage' ? 'remaining' : 'staged'].map((b) => b.id) : [];
    picked[dir] = new Set(event.target.checked ? ids : []);
    renderBlocks();
  });
}

$('#btn-refresh').addEventListener('click', async () => {
  await loadState();
  toast('已重新读取 HEAD / index / worktree', 'ok', 1800);
});

$('#btn-reset').addEventListener('click', async () => {
  if (busy) return;
  setBusy(true);
  try {
    const { data } = await apiJson('/api/demo/reset', { method: 'POST' });
    if (data?.ok) {
      state = data.state;
      picked.stage.clear(); picked.unstage.clear();
      hideBanner();
      render();
      toast('夹具仓已按 fixtures/staging.json 重建', 'ok');
    } else {
      showBanner('error', `重置失败：${escapeHtml(data?.message ?? '未知错误')}`);
    }
  } catch (err) {
    showBanner('error', `重置请求失败：${escapeHtml(err.message)}`);
  } finally {
    setBusy(false);
  }
});

$('#btn-demo-external').addEventListener('click', async () => {
  try {
    const { res, data } = await apiJson('/api/demo/external-change', { method: 'POST' });
    if (!res.ok || !data?.ok) {
      showBanner('error', `模拟外部修改失败：${escapeHtml(data?.message ?? res.status)}`);
      return;
    }
    // 关键：不采用返回的新状态——页面仍持有旧快照，用于演示旧选择被 409 拒绝。
    showBanner('warn',
      '<b>另一进程已经通过真实 git 改变了 index</b>（演示端点执行了 <code>git add sample.txt</code>，index 指纹已变）。<br>' +
      '页面两侧仍显示旧差异、快照仍是旧绑定。现在勾选任意块并执行，服务端重验三基底后会返回 <b>409 STALE_SNAPSHOT</b> 且索引不变；随后可点 banner 里的“加载最新状态”。');
    toast('外部进程已改 index，旧快照仍在页面中', 'warn', 5200);
  } catch (err) {
    showBanner('error', `演示请求失败：${escapeHtml(err.message)}`);
  }
});

$('#btn-demo-lock').addEventListener('click', async () => {
  const { res, data } = await apiJson('/api/demo/hold-lock', { method: 'POST' });
  if (!res.ok || !data?.ok) {
    showBanner('warn', `无法持有锁：${escapeHtml(data?.message ?? res.status)}（若已有外部 index.lock，请先处理）`);
    return;
  }
  showBanner('warn', `<b>演示进程已持有真实索引锁</b> <code>${escapeHtml(data.lockPath)}</code>（30 秒自动释放）。<br>现在执行任意 stage/unstage 都会在 O_EXCL 抢锁阶段收到 <b>409 INDEX_LOCK_BUSY</b>；本工具不会删除或强抢该锁。`);
  toast('index.lock 已被演示持有', 'warn');
});

$('#btn-demo-unlock').addEventListener('click', async () => {
  await apiJson('/api/demo/release-lock', { method: 'POST' });
  hideBanner();
  toast('演示锁已释放', 'ok', 1800);
});

// 启动
loadHealth();
loadState();
