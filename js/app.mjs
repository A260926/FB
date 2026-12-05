// 格律扫描练习页控制器：状态 -> 引擎扫描 -> SVG/HTML 渲染 -> 交互与存档。
// 领域逻辑全部在 js/engine.mjs（可 Node 测试），本文件只负责浏览器编排。
import {
  METERS, SESSION_KEY, createUidFactory, indexDictionary, defaultRules,
  lessonToState, parseLine, createState, normalizeState, reconcileState,
  scanState, resolveViewingId, candidateById, saveSession, readSession,
  parseSessionText, sessionEnvelope, setMeterId, setRuleEnabled, replaceItems,
  appendItem, reorderItem, insertAt, removeUid, toggleElisionAt,
  toggleLockReading, setViewingId, setSelectedUid
} from './engine.mjs';
import { computeBoardLayout } from './layout.mjs';
import { renderBoard, renderMiniStrip } from './svg.mjs';

const $ = (id) => document.getElementById(id);

let dictionaryData = null;
let materialsData = null;
let index = null;
let state = null;
let scan = null;
let viewing = null;
let layout = null;
let selectedSlotIndex = null;
let dictFilter = '';
let saveTimer = null;
let toastTimer = null;
const appUid = createUidFactory('chip');

const escapeHtml = (s) => String(s ?? '').replace(/[&<>"']/g, (ch) => ({
  '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;'
}[ch]));

// 来源表中的匹配/偏离标记（独立函数，避免深层嵌套模板里的内联三元）。
function matchMark(ok) {
  if (ok) return '<span class="match-ok" title="该位置与模板一致">✓</span>';
  return '<span class="match-bad" title="该位置与模板偏离">✗</span>';
}

async function fetchJson(url) {
  const res = await fetch(url, { cache: 'no-store' });
  if (!res.ok) throw new Error(`${url} -> HTTP ${res.status}`);
  return res.json();
}

function toast(message) {
  const el = $('toast');
  el.textContent = message;
  el.hidden = false;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => { el.hidden = true; }, 2600);
}

// ---------------------------------------------------------------------------
// 初始化
// ---------------------------------------------------------------------------

async function init() {
  try {
    [dictionaryData, materialsData] = await Promise.all([
      fetchJson('data/dictionary.json'),
      fetchJson('data/lesson-materials.json')
    ]);
  } catch (err) {
    $('board').replaceChildren();
    const note = document.createElement('div');
    note.className = 'empty-hint';
    note.textContent = `数据加载失败：${err.message}。请通过 node tools/preview.mjs 打开页面。`;
    $('board').appendChild(note);
    throw err;
  }
  index = indexDictionary(dictionaryData);

  const restored = readSession(window.localStorage);
  let restoredAt = null;
  if (restored && restored.items.length > 0) {
    state = restored;
    state.rules = { ...defaultRules(index), ...(state.rules ?? {}) };
    $('line-input').value = state.text ?? '';
    try {
      const env = JSON.parse(window.localStorage.getItem(SESSION_KEY) ?? 'null');
      restoredAt = env?.savedAt ?? null;
    } catch { /* 忽略 */ }
    showRestoreBanner(restoredAt);
  } else {
    const first = materialsData.groups[0].lessons[0];
    state = lessonToState(first, dictionaryData);
    $('line-input').value = state.text;
  }

  buildControls();
  buildMaterials();
  buildDictionary();
  bindEvents();
  renderAll();
  scheduleSave();
}

function showRestoreBanner(savedAt) {
  const banner = $('restore-banner');
  const time = savedAt ? new Date(savedAt).toLocaleString('zh-CN') : '上次';
  $('restore-text').textContent = `已恢复本机保存的课堂进度（存档时间：${time}），可继续修订。`;
  banner.hidden = false;
}

// ---------------------------------------------------------------------------
// 状态提交与渲染编排
// ---------------------------------------------------------------------------

function commit(nextState, opts = {}) {
  const rec = reconcileState(nextState, index);
  state = rec.state;
  selectedSlotIndex = null;
  if (state.selectedUid && !state.items.some((i) => i.uid === state.selectedUid)) {
    state = setSelectedUid(state, null);
  }
  renderAll();
  scheduleSave();
  if (!opts.silent && rec.notices.length) {
    const n = rec.notices[0];
    if (n.type === 'elision-boundary-gone') toast('边界已随词序/停顿变化重算，失效省音已撤销');
    else if (n.type === 'elision-rule-disallowed') toast('教师规则已不允许该省音，已撤销对应省并');
    else if (n.type === 'lock-dropped') toast('对应词片已移除，其锁定选择一并清除');
  }
}

function runScan() {
  scan = scanState(state, index);
  const vid = resolveViewingId(state, scan);
  if (vid !== state.viewingId) state = setViewingId(state, vid);
  viewing = candidateById(scan, state.viewingId) || scan.candidates[0] || null;
}

function renderBoardView() {
  layout = computeBoardLayout(state, scan, viewing);
  renderBoard($('board'), layout, {
    selectedSlotIndex,
    selectedUid: state.selectedUid
  });
}

function renderAll() {
  runScan();
  updateControlState();
  updateMaterialActive();
  renderBoardView();
  renderSummary();
  renderInspector();
  renderSourceTable();
  renderCandidates();
}

// ---------------------------------------------------------------------------
// 控件构建（只构建一次，状态变化时同步 pressed/checked）
// ---------------------------------------------------------------------------

function buildControls() {
  $('meter-toggle').innerHTML = Object.values(METERS).map((m) => `
    <button type="button" class="seg-btn" data-meter="${m.id}" aria-pressed="false">
      ${m.name}<small>${m.short}</small>
    </button>`).join('');

  $('rules-panel').innerHTML = dictionaryData.elisionRules.map((r) => `
    <label class="rule-check">
      <input type="checkbox" data-rule="${r.id}">
      <span><span class="rule-name">${escapeHtml(r.name)}</span>
      <span class="rule-summary">${escapeHtml(r.summary)}</span></span>
    </label>`).join('');
  updateControlState();
}

function updateControlState() {
  document.querySelectorAll('#meter-toggle .seg-btn').forEach((btn) => {
    btn.setAttribute('aria-pressed', String(btn.dataset.meter === state.meterId));
  });
  document.querySelectorAll('#rules-panel input[data-rule]').forEach((cb) => {
    cb.checked = state.rules?.[cb.dataset.rule] !== false;
  });
}

function buildMaterials() {
  const root = $('materials-groups');
  root.innerHTML = materialsData.groups.map((g) => `
    <div class="mat-group" data-group="${g.id}">
      <h3 class="mat-group-title">${escapeHtml(g.title)}</h3>
      <p class="mat-group-summary">${escapeHtml(g.summary)}</p>
      ${g.lessons.map((l) => `
        <button type="button" class="mat-lesson" data-lesson-id="${l.id}">
          <span class="ml-title">${escapeHtml(l.title)}<span class="ml-meter-tag">${METERS[l.meterId]?.short ?? l.meterId}</span></span>
          <span class="ml-line">${escapeHtml(l.line)}</span>
          <span class="ml-desc">${escapeHtml(l.description)}</span>
        </button>`).join('')}
    </div>`).join('');
}

function updateMaterialActive() {
  document.querySelectorAll('.mat-lesson').forEach((b) => {
    b.classList.toggle('active', b.dataset.lessonId === state.lessonId);
  });
}

function buildDictionary() {
  $('dict-count').textContent = `${dictionaryData.words.length} 词 / ${dictionaryData.words.reduce((n, w) => n + w.readings.length, 0)} 读法`;
  renderDictionary();
  $('dict-search').addEventListener('input', (e) => {
    dictFilter = e.target.value.trim().toLowerCase();
    renderDictionary();
  });
}

function renderDictionary() {
  const root = $('dict-browser');
  const words = dictionaryData.words.filter((w) =>
    !dictFilter || w.text.toLowerCase().includes(dictFilter) || w.gloss.toLowerCase().includes(dictFilter));
  root.innerHTML = words.map((w) => `
    <div class="dict-entry" data-word-id="${w.id}">
      <div class="dict-entry-head" data-dict-toggle="${w.id}" role="button" tabindex="0" aria-expanded="false">
        <span class="dict-word">${escapeHtml(w.text)}</span>
        <span class="dict-gloss">${escapeHtml(w.gloss)}</span>
        <span class="dict-count">${w.readings.length} 读</span>
        <button type="button" class="dict-add" aria-label="追加 ${escapeHtml(w.text)} 到诗行" data-add-word="${w.id}" title="追加到诗行">+</button>
      </div>
      <div class="dict-readings">
        ${w.readings.map((r) => `
          <span class="dict-reading">
            <span class="reading-pattern">${patternDots(r.stresses ?? r.syllables.map((s) => s.stress))}</span>
            <span class="dr-label">${escapeHtml(r.label)}</span>
          </span>`).join('')}
      </div>
    </div>`).join('') || '<p class="hint">没有匹配词条。</p>';
  root.querySelectorAll('.dict-entry-head').forEach((head) => {
    head.addEventListener('keydown', (e) => {
      if (e.key === 'Enter' || e.key === ' ') {
        e.preventDefault();
        head.closest('.dict-entry').classList.toggle('open');
        head.setAttribute('aria-expanded', head.closest('.dict-entry').classList.contains('open'));
      }
    });
  });
}

function patternDots(stresses) {
  return `<span class="reading-pattern">${stresses.map((s) =>
    `<span class="pat-dot ${s === 1 ? 'strong' : 'weak'}"></span>`).join('')}</span>`;
}

// ---------------------------------------------------------------------------
// 摘要：完全匹配或最少偏离位置及其来源
// ---------------------------------------------------------------------------

function sourceText(slot) {
  return slot.sources.map((s) => `${s.wordText}·${s.syllableText}`).join(' ＋ ');
}

function renderSummary() {
  const el = $('summary');
  if (!scan.words.length) {
    el.innerHTML = '<p class="inspect-empty">当前诗行为空。输入短诗行、点击词典词条，或从右侧三组课堂材料载入。</p>';
    return;
  }
  const lengths = scan.candidates.map((c) => c.slots.length);
  const lenRange = lengths.length ? `${Math.min(...lengths)}–${Math.max(...lengths)}` : '—';
  const head = [];
  if (scan.exactCandidates.length) {
    head.push(`<span class="badge badge-exact">✓ 完全匹配 ${scan.exactCandidates.length} 组</span>`);
  } else if (scan.bestScore !== null) {
    head.push(`<span class="badge badge-near">无完全匹配 · 最少偏离 ${scan.bestScore} 处</span>`);
  }
  head.push(`<span class="summary-meta">模板：${escapeHtml(scan.meter.name)}（${escapeHtml(scan.meter.short)}）｜枚举 ${scan.candidateCount}/${scan.totalCombos} 组候选${scan.truncated ? '（已达上限截断）' : ''}｜音节数 ${lenRange}｜词片 ${scan.words.length}｜停顿 ${scan.pauses.length}｜省音边界 ${scan.boundaries.filter((b) => b.elided).length}</span>`);
  let body = '';
  if (scan.exactCandidates.length) {
    const rows = scan.exactCandidates.slice(0, 8).map((c, i) => `
      <div class="deviation-row">
        <span class="pos">匹配 ${i + 1}</span>
        <span class="src">${c.assignment.map((a) => `<b>${escapeHtml(a.wordText)}</b>：${escapeHtml(a.readingLabel)}`).join('；')}</span>
        <button type="button" class="btn btn-mini" data-view-cid="${escapeHtml(c.id)}">在图中检视</button>
      </div>`).join('');
    body = `<div class="deviation-list">${rows}${scan.exactCandidates.length > 8 ? `<p class="hint">其余 ${scan.exactCandidates.length - 8} 组见下方候选列表。</p>` : ''}</div>`;
  } else if (scan.bestCandidates.length) {
    const shown = scan.bestCandidates.slice(0, 4);
    body = '<div class="deviation-list">' + shown.map((c, bi) => {
      const rows = c.mismatches.map((m) => {
        const slot = c.slots[m.index];
        return `<button type="button" class="deviation-row" data-view-cid="${escapeHtml(c.id)}" data-slot="${m.index}">
          <span class="pos">位置 ${m.index + 1}</span>
          <span>实际 <b class="stress-pill ${m.actual ? 'strong' : 'weak'}">${m.actual === 1 ? '强' : '弱'}</b>
             模板 <b class="stress-pill ${m.expected ? 'strong' : 'weak'}">${m.expected === 1 ? '强' : '弱'}</b></span>
          <span class="src">来源：${escapeHtml(sourceText(slot))}${slot.kind === 'merged' ? '<span class="merge-tag">省并槽 · 双原词来源</span>' : ''}</span>
        </button>`;
      }).join('');
      return `<div class="deviation-row" style="background:transparent;border:none;padding:2px 0"><span class="pos">最少偏离候选 ${bi + 1}（${c.score} 处）</span></div>${rows}`;
    }).join('') + '</div>';
  }
  el.innerHTML = `<div class="summary-head">${head.join('')}</div>${body}`;
}

// ---------------------------------------------------------------------------
// 检视器：词读法锁定 / 停顿类型 / 音节来源详情
// ---------------------------------------------------------------------------

function renderInspector() {
  const el = $('inspector');
  const uid = state.selectedUid;
  const item = uid ? state.items.find((i) => i.uid === uid) : null;

  if (item && item.kind === 'word') {
    const wv = scan.wordByUid.get(uid);
    if (!wv) { el.innerHTML = '<p class="inspect-empty">该词片已不在当前排列中。</p>'; return; }
    const lock = wv.lock;
    el.innerHTML = `
      <div class="word-head">
        <span class="w-text">${escapeHtml(wv.text)}</span>
        <span class="w-gloss">${escapeHtml(wv.pos)} · ${escapeHtml(wv.gloss)}</span>
        <button type="button" class="btn btn-mini" data-remove-uid="${uid}">移除词片</button>
      </div>
      ${lock ? `<div class="lock-note">🔒 已锁定读法 <b>${escapeHtml(lock.readingId)}</b>：候选集合只保留该读法；其他词的读法仍保持歧义组合。再次点击该读法可解锁。</div>`
             : '<div class="lock-note" style="background:#f7f8fa;color:var(--ink-soft);border-color:var(--line)">未锁定：该词的全部读法都参与候选组合。点击任一读法行即可手动锁定。</div>'}
      <div class="reading-list">
        ${wv.readings.map((r) => {
          const st = scan.byWord[uid]?.[r.id] ?? { candidates: 0, exact: 0, best: 0 };
          const isLocked = lock?.readingId === r.id;
          return `
          <button type="button" class="reading-row ${isLocked ? 'is-locked' : ''}"
                  data-lock-uid="${uid}" data-lock-rid="${r.id}" data-lock-wid="${wv.wordId}">
            <span>
              <span class="reading-label">${escapeHtml(r.label)}</span>
              ${patternDots(r.stresses)}
            </span>
            <span class="reading-stats">兼容候选 ${st.candidates} ｜ 完全匹配 ${st.exact} ｜ 最少偏离 ${st.best}</span>
            <span class="reading-lock-btn">${isLocked ? '🔓 解除锁定' : '🔒 锁定此读法'}</span>
          </button>`;
        }).join('')}
      </div>`;
    return;
  }

  if (item && item.kind === 'pause') {
    const types = dictionaryData.pauseTypes;
    el.innerHTML = `
      <div class="word-head"><span class="w-text">停顿片</span>
        <span class="w-gloss">停顿不产生音节，并阻断该处跨词省音</span>
        <button type="button" class="btn btn-mini" data-remove-uid="${uid}">移除停顿</button>
      </div>
      <div class="pause-type-row">
        ${types.map((t) => `
          <button type="button" class="pause-type-btn" data-pause-uid="${uid}" data-pause-type="${t.id}"
                  aria-pressed="${(item.pauseType ?? 'caesura') === t.id}">
            ${escapeHtml(t.symbol)} ${escapeHtml(t.name)}
          </button>`).join('')}
      </div>
      <p class="hint">${escapeHtml(types.find((t) => t.id === (item.pauseType ?? 'caesura'))?.hint ?? '')}</p>`;
    return;
  }

  if (selectedSlotIndex !== null && viewing) {
    const slot = viewing.slots[selectedSlotIndex];
    if (slot) {
      const m = viewing.mismatches.find((x) => x.index === selectedSlotIndex);
      el.innerHTML = `
        <div class="slot-detail">
          <h4>位置 ${selectedSlotIndex + 1}：音节「${escapeHtml(slot.text)}」
            <span class="stress-pill ${slot.stress === 1 ? 'strong' : 'weak'}">实际 ${slot.stress === 1 ? '强' : '弱'}</span>
            <span class="stress-pill ${viewing.target[selectedSlotIndex] === 1 ? 'strong' : 'weak'}">模板 ${viewing.target[selectedSlotIndex] === 1 ? '强' : '弱'}</span>
            ${m ? '<span class="stress-pill bad">偏离</span>' : '<span class="stress-pill" style="background:#f0fff4;color:#389e0d">匹配</span>'}
            ${slot.kind === 'merged' ? '<span class="merge-tag">省并音节 · 指回两个原词</span>' : ''}
          </h4>
          ${slot.sources.map((s, k) => `
            <div class="source-card" style="border-left-color:${layout?.colorByUid.get(s.uid) ?? '#2f54eb'}">
              <div class="sc-title">来源 ${k + 1}：${escapeHtml(s.wordText)} <span class="sc-meta">（${escapeHtml(s.wordId)} · ${escapeHtml(s.pos ?? '')}）</span></div>
              <div class="sc-meta">读法「${escapeHtml(s.readingLabel)}」的第 ${s.syllableIndex + 1} 音节「${escapeHtml(s.syllableText)}」（元音 ${escapeHtml(s.vowel)}，${s.stress === 1 ? '重' : '弱'}读）</div>
            </div>`).join('')}
        </div>`;
      return;
    }
  }

  el.innerHTML = '<p class="inspect-empty">点击 SVG 中的词片可查看并锁定该词读法；点击重音列的圆点/偏离环可查看该位置的实际重音、模板要求与来源词。下方表格给出当前候选的完整来源映射。</p>';
}

function renderSourceTable() {
  const root = $('source-table');
  if (!viewing || !viewing.slots.length) {
    root.innerHTML = '<p class="hint">暂无音节映射。</p>';
    return;
  }
  const rows = viewing.slots.map((slot, i) => {
    const ok = slot.stress === viewing.target[i];
    const src = slot.sources.map((s) => `
      <span style="color:${layout?.colorByUid.get(s.uid) ?? 'inherit'};font-weight:700">${escapeHtml(s.wordText)}</span>
      <span class="sc-meta"> → ${escapeHtml(s.readingLabel.split('（')[0])} · 第${s.syllableIndex + 1}音节「${escapeHtml(s.syllableText)}」</span>`).join('<br>');
    return `<tr data-slot="${i}" class="${selectedSlotIndex === i ? 'is-active' : ''}">
      <td>${i + 1}${slot.kind === 'merged' ? '<span class="merge-tag">省并</span>' : ''}</td>
      <td>${escapeHtml(slot.text)}<br>
        <span class="stress-pill ${slot.stress === 1 ? 'strong' : 'weak'}">${slot.stress === 1 ? '强' : '弱'}</span>
        / 模板 <span class="stress-pill ${viewing.target[i] === 1 ? 'strong' : 'weak'}">${viewing.target[i] === 1 ? '强' : '弱'}</span>
        ${matchMark(ok)}
      </td>
      <td>${src}</td>
    </tr>`;
  }).join('');
  root.innerHTML = `<table class="source-table">
    <thead><tr><th>位置</th><th>音节 / 重音对照</th><th>来源映射（省并槽含两个原词）</th></tr></thead>
    <tbody>${rows}</tbody></table>`;
}

// ---------------------------------------------------------------------------
// 候选卡片
// ---------------------------------------------------------------------------

const CARD_LIMIT = 40;

function renderCandidates() {
  const root = $('candidate-list');
  const scrollTop = root.scrollTop;
  if (!scan.candidates.length) {
    root.innerHTML = '<p class="hint">没有可枚举的候选（可能锁定了不存在的读法）。</p>';
    return;
  }
  const sorted = scan.candidates.slice().sort((a, b) => a.score - b.score || a.id.localeCompare(b.id));
  const shown = sorted.slice(0, CARD_LIMIT);
  root.innerHTML = shown.map((c, i) => `
    <div class="candidate-card ${viewing?.id === c.id ? 'is-viewing' : ''}" data-cid="${escapeHtml(c.id)}" role="button" tabindex="0">
      <div class="cand-head">
        <span class="cand-rank">候选 ${i + 1}${c.score === scan.bestScore ? ' · 最优' : ''}</span>
        <span class="cand-score ${c.exact ? 'exact' : 'near'}">${c.exact ? '✓ 完全匹配' : `偏离 ${c.score} 处`}</span>
      </div>
      <div class="cand-body">
        <div class="cand-strip" aria-hidden="true"></div>
        <div class="cand-assign">
          ${c.assignment.map((a) => `
            <span class="cand-word-line">
              <span class="cand-word-text">${escapeHtml(a.wordText)}</span>
              <span class="cand-reading">${escapeHtml(a.readingLabel)}</span>
              <button type="button" class="cand-lock-btn"
                      data-lock-uid="${escapeHtml(a.uid)}" data-lock-rid="${escapeHtml(a.readingId)}" data-lock-wid="${escapeHtml(a.wordId)}"
                      title="把该词锁定为此读法，只筛掉不兼容候选">🔒 锁定</button>
            </span>`).join('')}
        </div>
      </div>
      ${c.mismatches.length ? `<div class="cand-mismatches">${c.mismatches.slice(0, 6).map((m) => {
        const slot = c.slots[m.index];
        return `位置${m.index + 1}（实际${m.actual ? '强' : '弱'}/模板${m.expected ? '强' : '弱'}）← ${escapeHtml(sourceText(slot))}`;
      }).join('；')}${c.mismatches.length > 6 ? ` 等 ${c.mismatches.length} 处` : ''}</div>` : ''}
    </div>`).join('')
    + (sorted.length > CARD_LIMIT ? `<p class="cand-more">仅显示偏离最小的前 ${CARD_LIMIT} 组；共 ${sorted.length} 组候选。</p>` : '');

  root.querySelectorAll('.candidate-card').forEach((card, i) => {
    const stripHost = card.querySelector('.cand-strip');
    if (stripHost) stripHost.appendChild(renderMiniStrip(shown[i]));
  });
  root.scrollTop = scrollTop;
}

function viewCandidate(cid, slotIndex = null) {
  const c = candidateById(scan, cid);
  if (!c) return;
  state = setViewingId(state, cid);
  viewing = c;
  selectedSlotIndex = slotIndex;
  renderBoardView();
  renderInspector();
  renderSourceTable();
  document.querySelectorAll('.candidate-card').forEach((card) => {
    card.classList.toggle('is-viewing', card.dataset.cid === cid);
  });
}

// ---------------------------------------------------------------------------
// 事件绑定
// ---------------------------------------------------------------------------

function bindEvents() {
  $('btn-parse').addEventListener('click', doParse);
  $('line-input').addEventListener('keydown', (e) => { if (e.key === 'Enter') doParse(); });

  $('meter-toggle').addEventListener('click', (e) => {
    const btn = e.target.closest('[data-meter]');
    if (!btn) return;
    commit(setMeterId(state, btn.dataset.meter));
  });

  $('rules-panel').addEventListener('change', (e) => {
    const cb = e.target.closest('input[data-rule]');
    if (!cb) return;
    commit(setRuleEnabled(state, cb.dataset.rule, cb.checked));
  });

  $('materials-groups').addEventListener('click', (e) => {
    const btn = e.target.closest('[data-lesson-id]');
    if (!btn) return;
    const lesson = materialsData.groups.flatMap((g) => g.lessons).find((l) => l.id === btn.dataset.lessonId);
    if (lesson) loadLesson(lesson);
  });

  $('dict-browser').addEventListener('click', (e) => {
    const add = e.target.closest('[data-add-word]');
    if (add) {
      e.stopPropagation();
      const wordId = add.dataset.addWord;
      commit(appendItem(state, { uid: appUid(), kind: 'word', wordId }));
      toast(`已追加词片 ${wordId}`);
      return;
    }
    const toggle = e.target.closest('[data-dict-toggle]');
    if (toggle) {
      const entry = toggle.closest('.dict-entry');
      const open = entry.classList.toggle('open');
      toggle.setAttribute('aria-expanded', String(open));
    }
  });

  // 扫描板：动作委托 + 词片指针拖拽
  const svg = $('board');
  svg.addEventListener('click', onBoardClick);
  svg.addEventListener('pointerdown', onBoardPointerDown);

  // 摘要中的“检视 / 偏离位置”
  $('summary').addEventListener('click', (e) => {
    const btn = e.target.closest('[data-view-cid]');
    if (!btn) return;
    viewCandidate(btn.dataset.viewCid, btn.dataset.slot != null ? Number(btn.dataset.slot) : null);
  });

  // 来源表格行
  $('source-table').addEventListener('click', (e) => {
    const row = e.target.closest('tr[data-slot]');
    if (!row || !viewing) return;
    selectedSlotIndex = Number(row.dataset.slot);
    renderBoardView();
    renderInspector();
    renderSourceTable();
  });

  // 检视器：锁定 / 停顿类型 / 移除
  $('inspector').addEventListener('click', (e) => {
    const lockBtn = e.target.closest('[data-lock-uid]');
    if (lockBtn) {
      commit(toggleLockReading(state, lockBtn.dataset.lockUid, lockBtn.dataset.lockRid, lockBtn.dataset.lockWid));
      return;
    }
    const pauseBtn = e.target.closest('[data-pause-type]');
    if (pauseBtn) {
      const uid = pauseBtn.dataset.pauseUid;
      state = {
        ...state,
        items: state.items.map((i) => (i.uid === uid ? { ...i, pauseType: pauseBtn.dataset.pauseType } : i))
      };
      renderAll();
      scheduleSave();
      return;
    }
    const removeBtn = e.target.closest('[data-remove-uid]');
    if (removeBtn) {
      const uid = removeBtn.dataset.removeUid;
      if (state.selectedUid === uid) state = setSelectedUid(state, null);
      commit(removeUid(state, uid));
    }
  });

  // 候选列表：锁定按钮 / 卡片检视
  $('candidate-list').addEventListener('click', (e) => {
    const lockBtn = e.target.closest('[data-lock-uid]');
    if (lockBtn) {
      e.stopPropagation();
      commit(toggleLockReading(state, lockBtn.dataset.lockUid, lockBtn.dataset.lockRid, lockBtn.dataset.lockWid));
      return;
    }
    const card = e.target.closest('.candidate-card[data-cid]');
    if (card) viewCandidate(card.dataset.cid);
  });
  $('candidate-list').addEventListener('keydown', (e) => {
    if (e.key !== 'Enter' && e.key !== ' ') return;
    if (e.target.closest('[data-lock-uid]')) return; // 锁定按钮自行处理点击
    const card = e.target.closest('.candidate-card[data-cid]');
    if (card) { e.preventDefault(); viewCandidate(card.dataset.cid); }
  });

  // 存档
  $('btn-save').addEventListener('click', () => doSave(true));
  $('btn-save-side').addEventListener('click', () => doSave(true));
  $('btn-export').addEventListener('click', exportSession);
  $('btn-export-side').addEventListener('click', exportSession);
  $('btn-import').addEventListener('click', () => $('import-file').click());
  $('btn-import-side').addEventListener('click', () => $('import-file').click());
  $('import-file').addEventListener('change', onImportFile);
  $('btn-new').addEventListener('click', newBlank);
  $('btn-restore-dismiss').addEventListener('click', () => { $('restore-banner').hidden = true; });
  $('btn-restore-discard').addEventListener('click', discardRestore);
}

function onBoardClick(e) {
  const actEl = e.target.closest('[data-act]');
  if (!actEl) return;
  const act = actEl.dataset.act;
  if (act === 'insert-pause') {
    const gapIndex = Number(actEl.dataset.index);
    commit(insertAt(state, gapIndex + 1, { uid: appUid(), kind: 'pause', pauseType: 'caesura' }));
  } else if (act === 'remove-item') {
    const uid = actEl.dataset.uid;
    if (state.selectedUid === uid) state = setSelectedUid(state, null);
    commit(removeUid(state, uid));
  } else if (act === 'toggle-elision') {
    commit(toggleElisionAt(state, actEl.dataset.key, index));
  } else if (act === 'select-slot') {
    selectedSlotIndex = Number(actEl.dataset.index);
    renderBoardView();
    renderInspector();
    renderSourceTable();
  }
}

// ---- 词片指针拖拽排序 ----
function onBoardPointerDown(e) {
  const chipEl = e.target.closest?.('.chip-word, .chip-pause');
  if (!chipEl) return;
  if (e.target.closest('[data-no-drag]')) return; // 停顿删除按钮
  const uid = chipEl.dataset.uid;
  const drag = {
    uid,
    chipEl,
    pointerId: e.pointerId,
    startX: e.clientX,
    startY: e.clientY,
    moved: false,
    beforeIndex: null,
    indicator: null
  };

  const svg = $('board');
  const onMove = (ev) => {
    const dx = ev.clientX - drag.startX;
    const dy = ev.clientY - drag.startY;
    if (!drag.moved && Math.hypot(dx, dy) < 7) return;
    if (!drag.moved) {
      drag.moved = true;
      chipEl.setAttribute('opacity', '0.4');
      const layer = svg.querySelector('#drag-layer');
      drag.indicator = document.createElementNS('http://www.w3.org/2000/svg', 'line');
      drag.indicator.setAttribute('stroke', '#2f54eb');
      drag.indicator.setAttribute('stroke-width', '3');
      drag.indicator.setAttribute('stroke-dasharray', '6 5');
      drag.indicator.setAttribute('stroke-linecap', 'round');
      layer?.appendChild(drag.indicator);
    }
    const rect = svg.getBoundingClientRect();
    const x = ev.clientX - rect.left;
    const chips = layout?.chips ?? [];
    let before = chips.findIndex((c) => c.cx > x);
    if (before < 0) before = chips.length;
    drag.beforeIndex = before;
    if (drag.indicator) {
      let indX;
      if (before === 0) indX = chips[0]?.x - 12 ?? 12;
      else if (before >= chips.length) indX = (chips[chips.length - 1]?.x ?? 0) + (chips[chips.length - 1]?.w ?? 0) + 12;
      else indX = (chips[before - 1].x + chips[before - 1].w + chips[before].x) / 2;
      drag.indicator.setAttribute('x1', indX);
      drag.indicator.setAttribute('x2', indX);
      drag.indicator.setAttribute('y1', 48);
      drag.indicator.setAttribute('y2', 122);
    }
  };

  const onUp = () => {
    window.removeEventListener('pointermove', onMove);
    window.removeEventListener('pointerup', onUp);
    window.removeEventListener('pointercancel', onUp);
    chipEl.removeAttribute('opacity');
    drag.indicator?.remove();
    if (drag.moved && drag.beforeIndex != null) {
      commit(reorderItem(state, drag.uid, drag.beforeIndex));
    } else if (!drag.moved) {
      state = setSelectedUid(state, uid);
      selectedSlotIndex = null;
      renderBoardView();
      renderInspector();
    }
  };

  window.addEventListener('pointermove', onMove);
  window.addEventListener('pointerup', onUp);
  window.addEventListener('pointercancel', onUp);
}

// ---------------------------------------------------------------------------
// 材料载入 / 解析 / 存档
// ---------------------------------------------------------------------------

function doParse() {
  const text = $('line-input').value;
  const parsed = parseLine(text, dictionaryData, createUidFactory('parse'));
  $('unknown-bar').hidden = true;
  if (parsed.unknown.length) {
    $('unknown-bar').innerHTML = `词典未收录：${parsed.unknown.map((u) => `<span class="unk-token">${escapeHtml(u)}</span>`).join('')}
      <span>（请改用内置词典词条，或从材料/词典面板追加；不会自动生成词典）</span>`;
    $('unknown-bar').hidden = false;
  }
  commit(replaceItems(state, parsed.items, text));
  if (parsed.items.length) toast(`已解析 ${parsed.items.length} 个词片`);
  else toast('没有可识别的词，请输入词典中的词');
}

function loadLesson(lesson) {
  state = lessonToState(lesson, dictionaryData);
  selectedSlotIndex = null;
  $('line-input').value = lesson.line;
  $('unknown-bar').hidden = true;
  renderAll();
  scheduleSave();
  toast(`已载入材料：${lesson.title}`);
  $('board-scroll').scrollIntoView({ behavior: 'smooth', block: 'nearest' });
}

function doSave(manual) {
  try {
    const at = saveSession(window.localStorage, state);
    const t = new Date(at).toLocaleTimeString('zh-CN');
    $('save-status').textContent = `已保存 ${t}`;
    $('save-detail').textContent = `本机存档时间：${new Date(at).toLocaleString('zh-CN')}（键 ${SESSION_KEY}）`;
    if (manual) toast('课堂进度已保存，刷新页面可继续修订');
  } catch {
    if (manual) toast('浏览器存储不可用，请使用「导出 JSON」保存');
  }
}

function scheduleSave() {
  clearTimeout(saveTimer);
  saveTimer = setTimeout(() => doSave(false), 500);
}

function exportSession() {
  const blob = new Blob([JSON.stringify(sessionEnvelope(state), null, 2)], { type: 'application/json' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  const stamp = new Date().toISOString().slice(0, 16).replace(/[:T]/g, '-');
  a.href = url;
  a.download = `格律扫描课堂-${stamp}.json`;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 4000);
  toast('已导出课堂 JSON（含词序、停顿、省音、锁定与模板）');
}

function onImportFile(e) {
  const file = e.target.files?.[0];
  if (!file) return;
  file.text().then((text) => {
    try {
      const imported = parseSessionText(text);
      const rec = reconcileState(imported, index);
      state = rec.state;
      selectedSlotIndex = null;
      $('line-input').value = state.text ?? '';
      $('unknown-bar').hidden = true;
      $('restore-banner').hidden = true;
      renderAll();
      scheduleSave();
      toast('课堂 JSON 已导入，可继续修订');
    } catch (err) {
      toast(`导入失败：${err.message}`);
    } finally {
      e.target.value = '';
    }
  });
}

function newBlank() {
  state = createState({ rules: defaultRules(index) });
  selectedSlotIndex = null;
  $('line-input').value = '';
  $('unknown-bar').hidden = true;
  $('restore-banner').hidden = true;
  renderAll();
  scheduleSave();
  toast('已新建空白行');
}

function discardRestore() {
  try { window.localStorage.removeItem(SESSION_KEY); } catch { /* ignore */ }
  $('restore-banner').hidden = true;
  const first = materialsData.groups[0].lessons[0];
  state = lessonToState(first, dictionaryData);
  $('line-input').value = state.text;
  renderAll();
  toast('已放弃旧存档并载入第一组材料');
}

init().catch((err) => { console.error(err); });
