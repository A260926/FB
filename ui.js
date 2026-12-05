import * as engine from './src/engine.js';
import { canAdd, insertMorpheme, refsToMorphemeString, removeMorpheme, validateRefs } from './src/editor.js';

const state = {
  data: null,
  editorRefs: [],
  analysis: null,
  lockedRootId: null,
  generation: null,
  stepCursor: 0,
};

const el = (id) => document.getElementById(id);

const originLabels = {
  lexeme: '词素原字',
  preserved: '保留',
  changed: '规则改写',
  inserted: '规则插入',
};

const roleLabels = { root: '词根', prefix: '前缀', suffix: '后缀' };

function escapeHtml(value) {
  return String(value).replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c]);
}

function charBadge(segment) {
  const mark = segment.origin === 'changed' ? '~' : segment.origin === 'inserted' ? '+' : '';
  const origin = originLabels[segment.origin] ?? segment.origin;
  const where = segment.charIndex == null ? '新字符' : `${segment.morphemeId} 第 ${segment.charIndex + 1} 字`;
  const source = segment.sourceId ? `；来源 ${segment.sourceId}` : '';
  return `<span class="seg origin-${segment.origin}" title="${escapeHtml(
    `${origin} | ${where}${source}`,
  )}">${escapeHtml(segment.char)}${mark}</span>`;
}

function segmentsRow(segments) {
  return segments.map((segment) => charBadge(segment)).join('');
}

function morphemeChip(morpheme) {
  return `<span class="chip ${morpheme.role}"><b>${roleLabels[morpheme.role]}</b> ${escapeHtml(morpheme.entryId)}${
    morpheme.gloss ? `<i>${escapeHtml(morpheme.gloss)}</i>` : ''
  }</span>`;
}

function showError(message) {
  el('error-bar').textContent = message;
  el('error-bar').classList.add('visible');
}

function clearError() {
  el('error-bar').textContent = '';
  el('error-bar').classList.remove('visible');
}

/* ---------------------------------------------------------------- */
/* Dictionary                                                        */
/* ---------------------------------------------------------------- */

async function loadData() {
  const response = await fetch('./data/savi.json');
  if (!response.ok) throw new Error('无法读取词库 data/savi.json');
  state.data = await response.json();
  el('dictionary').innerHTML = renderDictionary();
  el('rule-list').innerHTML = (state.data.rules ?? [])
    .map(
      (rule, index) => `<div class="rule-row">
        <span class="rule-num">${index + 1}</span>
        <span class="rule-name">${escapeHtml(rule.name ?? rule.id)}</span>
        <code>${escapeHtml(rule.find)} → ${escapeHtml(rule.replace)}</code>
        ${rule.description ? `<span class="rule-desc">${escapeHtml(rule.description)}</span>` : ''}
      </div>`,
    )
    .join('');
}

function renderDictionary() {
  const block = (title, list, role) => `
    <details class="dict-group" open>
      <summary>${title} <span class="count">${list.length}</span></summary>
      <div class="dict-items">
        ${list
          .map(
            (entry) => `<button type="button" class="dict-item ${role}" data-role="${role}" data-entry="${escapeHtml(
              entry.id,
            )}" title="加入词素编辑器"><b>${escapeHtml(entry.form)}</b><i>${escapeHtml(entry.id)}</i><span>${escapeHtml(
              entry.gloss ?? '',
            )}</span></button>`,
          )
          .join('')}
      </div>
    </details>`;
  return [block('前缀', state.data.prefixes, 'prefix'), block('词根', state.data.roots, 'root'), block('后缀', state.data.suffixes, 'suffix')].join('');
}

/* ---------------------------------------------------------------- */
/* Morpheme editor                                                   */
/* ---------------------------------------------------------------- */

function renderEditor() {
  const refs = state.editorRefs;
  const container = el('morpheme-list');
  if (refs.length === 0) {
    container.innerHTML = '<span class="empty">从词典选择一个词根，再添加最多三个前缀或后缀。</span>';
  } else {
    container.innerHTML = refs
      .map((ref, index) => {
        const entry = engine.findEntry(state.data, ref.role, ref.entryId);
        return `
          <span class="slot ${ref.role}">
            <span class="slot-order" title="${roleLabels[ref.role]}">${roleLabels[ref.role]}</span>
            <span class="slot-form">${escapeHtml(entry?.form ?? ref.entryId)}</span>
            <span class="slot-gloss">${escapeHtml(entry?.gloss ?? '')}</span>
            <button type="button" class="slot-x" data-remove="${index}" title="移除">×</button>
          </span>${index < refs.length - 1 ? '<span class="slot-plus">+</span>' : ''}`;
      })
      .join('');
  }

  const problem = validateRefs(refs);
  el('editor-warnings').innerHTML = problem ? `<div class="editor-warn">${escapeHtml(problem)}</div>` : '';

  for (const button of el('dictionary').querySelectorAll('.dict-item')) {
    button.disabled = !canAdd(refs, button.dataset.role);
  }

  el('morpheme-string').value = refsToMorphemeString(refs, (ref) =>
    engine.findEntry(state.data, ref.role, ref.entryId)?.form ?? ref.entryId,
  );
}

function addMorpheme(role, entryId) {
  state.editorRefs = insertMorpheme(state.editorRefs, role, entryId);
  renderEditor();
  clearError();
}

/* ---------------------------------------------------------------- */
/* Generation                                                        */
/* ---------------------------------------------------------------- */

function generateCurrent() {
  clearError();
  if (state.editorRefs.length === 0) {
    showError('请先选择至少一个词素。');
    return;
  }
  try {
    state.generation = engine.generate(state.data, state.editorRefs);
    state.stepCursor = state.generation.steps.length - 1;
    renderGeneration(state.generation);
  } catch (error) {
    showError(error.message);
  }
}

function renderGeneration(result) {
  const stepsHtml = result.steps
    .map((step, index) => {
      const matches = step.matches.length;
      const deleted = step.matches.flatMap((match) => match.deletedSegments);
      const active = index <= state.stepCursor;
      return `
        <li class="step ${step.changed ? 'changed' : 'unchanged'} ${active ? 'visible' : 'hidden'}">
          <div class="step-head">
            <span class="step-num">${index + 1}</span>
            <b>${escapeHtml(step.ruleName ?? step.ruleId)}</b>
            <code>${escapeHtml(step.find)} → ${escapeHtml(step.replace)}</code>
            <span class="step-count">${step.changed ? `${matches} 处应用` : '未匹配'}</span>
          </div>
          ${step.description ? `<p class="step-desc">${escapeHtml(step.description)}</p>` : ''}
          <div class="step-io">
            <div><label>规则前</label><div class="segline">${segmentsRow(step.before)}</div></div>
            <div><label>规则后</label><div class="segline">${segmentsRow(step.after)}</div></div>
          </div>
          ${matches
            .map(
              (match, mi) => `
              <div class="match">
                <div class="match-title">匹配 ${mi + 1}：序列位置 ${match.start}–${match.end - 1}</div>
                <div class="mapping">
                  ${match.mapping
                    .map((entry) => {
                      const out = match.outputSegments.find((s) => s.id === entry.outputId);
                      return `<span class="map-pair" title="${escapeHtml(entry.origin)}">
                        <span class="map-out">${escapeHtml(out?.char ?? '∅')}</span><span class="arrow">←</span><span class="map-src">${escapeHtml(
                          entry.sourceId ?? '∅',
                        )}</span></span>`;
                    })
                    .join('')}
                </div>
              </div>`,
            )
            .join('')}
          ${deleted.length ? `<div class="match-note">删除音 ${deleted.length} 个：${deleted
              .map((s) => `${escapeHtml(s.char)}{{${s.morphemeId} #${s.charIndex}}}`)
              .join('、')}；后续字符的来源索引保持不变。</div>` : ''}
        </li>`;
    })
    .join('');

  const total = result.steps.length;
  const shown = Math.min(state.stepCursor + 1, total);
  const currentSurface = total ? result.steps[state.stepCursor].after : result.finalSegments;
  el('generation').innerHTML = `
    <div class="surface-big"><span class="label">表层形式（最终）</span><span class="word">${escapeHtml(result.surface)}</span></div>
    <div class="morpheme-summary">${result.morphemes.map(morphemeChip).join('<span class="plus">+</span>')}</div>
    <div class="final-line"><label>逐字来源（当前展示步骤）</label><div class="segline strong">${segmentsRow(currentSurface)}</div></div>
    <div class="step-nav">
      <button type="button" class="ghost" data-step="prev" ${state.stepCursor === 0 ? 'disabled' : ''}>上一步</button>
      <span class="step-progress">音变步骤 ${total ? shown : 0} / ${total}</span>
      <button type="button" class="ghost" data-step="next" ${shown >= total ? 'disabled' : ''}>下一步</button>
      <button type="button" class="ghost" data-step="all">全部展开</button>
    </div>
    <ol class="steps">${stepsHtml || '<li class="empty">词库未配置音变规则。</li>'}</ol>`;
}

/* ---------------------------------------------------------------- */
/* Analysis                                                          */
/* ---------------------------------------------------------------- */

function runAnalysis() {
  clearError();
  const surface = el('analysis-input').value.trim();
  if (!surface) {
    el('analysis-result').innerHTML = '<p class="empty">请输入一个表层词。</p>';
    return;
  }
  const estimated = engine.estimateSearchSize(state.data);
  if (
    estimated > engine.DEFAULT_SEARCH_LIMIT &&
    !window.confirm(
      `有限搜索空间约 ${estimated} 个候选，超过单次建议上限 ${engine.DEFAULT_SEARCH_LIMIT}。仍要分析吗？`,
    )
  ) {
    return;
  }
  state.analysis = engine.analyze(state.data, surface);
  state.lockedRootId = null;
  renderAnalysis();
}

function renderAnalysis() {
  const result = state.analysis;
  if (!result) return;
  const panel = el('analysis-result');
  let analyses = result.analyses;
  if (state.lockedRootId != null) analyses = engine.filterAnalysesByRoot(analyses, state.lockedRootId);
  const pruned = result.analyses.length - analyses.length;

  const rootLock = result.analyses.length
    ? `<div class="root-lock">
        <span class="root-lock-label">锁定词根：</span>
        <button type="button" class="root-btn ${state.lockedRootId == null ? 'active' : ''}" data-root="">全部</button>
        ${result.rootOptions
          .map(
            (root) => `<button type="button" class="root-btn ${state.lockedRootId === root.entryId ? 'active' : ''}" data-root="${escapeHtml(
              root.entryId,
            )}">${escapeHtml(root.entryId)}<i>${escapeHtml(root.gloss ?? '')}</i></button>`,
          )
          .join('')}
      </div>`
    : '';

  const summary = result.truncated
    ? '<span class="warn">搜索达到上限，结果可能不完整。</span>'
    : `有限搜索：每个词根 × 至多 ${result.maxAffixes} 个有序词缀，共检查 ${result.searched} 个候选。`;

  panel.innerHTML = `
    <div class="analysis-summary">
      <span class="count"><b>${result.analyses.length}</b> 种分析</span>
      ${summary}
      ${state.lockedRootId != null ? `<span class="locked-hint">锁定 ${escapeHtml(state.lockedRootId)}：剪去 ${pruned} 条不兼容路径，保留 ${analyses.length} 条。</span>` : ''}
    </div>
    ${rootLock}
    ${
      analyses.length === 0
        ? `<p class="empty">${result.analyses.length ? '锁定该词根后没有兼容路径。' : '没有找到分析。请确认表层词与词库规则一致。'}</p>`
        : `<div class="analysis-cards">${analyses.map(renderAnalysisCard).join('')}</div>`
    }`;
}

function renderAnalysisCard(analysis) {
  const changedSteps = analysis.generation.steps.filter((step) => step.changed);
  return `
    <article class="analysis-card">
      <div class="card-head">
        <span class="algo">${escapeHtml(engine.analysisLabel(analysis))}</span>
        <span class="badge">${analysis.affixCount} 个词缀</span>
      </div>
      <div class="card-morphemes">${analysis.morphemes.map(morphemeChip).join('<span class="plus">+</span>')}</div>
      <div class="card-final"><label>来源映射</label><div class="segline strong">${segmentsRow(
        analysis.generation.finalSegments,
      )}</div></div>
      ${changedSteps.length ? changedSteps
              .map(
                (step) => `<div class="mini-step"><span class="mini-rule">${escapeHtml(step.find)} → ${escapeHtml(
                  step.replace,
                )}</span><div class="segline">${segmentsRow(step.after)}</div></div>`,
              )
              .join('')
          : '<span class="muted">无需音变</span>'
      }
    </article>`;
}

/* ---------------------------------------------------------------- */
/* Morpheme-string bridge                                            */
/* ---------------------------------------------------------------- */

function stringToEditor() {
  clearError();
  try {
    const refs = engine.parseMorphemeString(state.data, el('morpheme-string').value);
    state.editorRefs = refs;
    renderEditor();
    el('editor-status').textContent = `已解析 ${refs.length} 个词素。`;
  } catch (error) {
    showError(error.message);
  }
}

function editorToString() {
  clearError();
  if (!state.editorRefs.length) {
    showError('编辑器为空。');
    return;
  }
  renderEditor();
  el('editor-status').textContent = '词素串已同步。';
}

function renderMorphemeGuide() {
  const guide = state.data.practice
    .filter((item) => item.kind !== 'homograph')
    .map((item) => {
      const morphemes = item.morphemes.join('+');
      return `<div class="guide-row"><code>${escapeHtml(morphemes)}</code><span class="arrow">→</span><code>${escapeHtml(
        item.expectedSurface,
      )}</code></div>`;
    })
    .join('');
  el('editor-guide').innerHTML = guide
    ? `<details><summary>示意词素串（供生成练习）</summary>${guide}</details>`
    : '';
}

/* ---------------------------------------------------------------- */
/* Practice materials                                                */
/* ---------------------------------------------------------------- */

function loadPractice(index) {
  clearError();
  const item = state.data.practice[index];
  if (!item) return;
  if (item.kind === 'homograph') {
    el('analysis-input').value = item.surface;
    runAnalysis();
    el('practice-note').textContent = item.note ?? '';
    el('analysis-input').scrollIntoView({ behavior: 'smooth', block: 'center' });
    return;
  }
  el('morpheme-string').value = item.morphemes.join('+');
  stringToEditor();
  generateCurrent();
  el('practice-note').textContent = item.note ?? '';
  el('generation').scrollIntoView({ behavior: 'smooth', block: 'center' });
}

function renderPractice() {
  el('practice-list').innerHTML = state.data.practice
    .map((item, index) => {
      const kind =
        item.kind === 'homograph' ? '同形异析' : item.kind === 'deletion' ? '删除音与索引' : '跨边界音变';
      return `<button type="button" class="practice-btn ${item.kind}" data-practice="${index}">
        <span class="practice-kind">${kind}</span><span>${escapeHtml(item.label)}</span>
      </button>`;
    })
    .join('');
}

/* ---------------------------------------------------------------- */
/* Wiring                                                            */
/* ---------------------------------------------------------------- */

document.addEventListener('click', (event) => {
  const button = event.target.closest('button');
  if (!button) return;
  if (button.matches('.dict-item')) {
    addMorpheme(button.dataset.role, button.dataset.entry);
  } else if (button.matches('.slot-x')) {
    state.editorRefs = removeMorpheme(state.editorRefs, Number(button.dataset.remove));
    renderEditor();
  } else if (button.matches('.root-btn')) {
    state.lockedRootId = button.dataset.root === '' ? null : button.dataset.root;
    renderAnalysis();
  } else if (button.matches('[data-step]')) {
    const total = state.generation ? state.generation.steps.length : 0;
    if (!total) return;
    if (button.dataset.step === 'prev') state.stepCursor = Math.max(0, state.stepCursor - 1);
    else if (button.dataset.step === 'next') state.stepCursor = Math.min(total - 1, state.stepCursor + 1);
    else state.stepCursor = total - 1;
    renderGeneration(state.generation);
  } else if (button.matches('[data-practice]')) {
    loadPractice(Number(button.dataset.practice));
  }
});

async function init() {
  try {
    await loadData();
  } catch (error) {
    showError(error.message);
    return;
  }
  renderPractice();
  renderMorphemeGuide();
  renderEditor();

  el('generate-btn').addEventListener('click', generateCurrent);
  el('generate-to-analysis-btn').addEventListener('click', () => {
    if (!state.generation) generateCurrent();
    if (!state.generation) return;
    el('analysis-input').value = state.generation.surface;
    runAnalysis();
    el('analysis-result').scrollIntoView({ behavior: 'smooth', block: 'center' });
  });
  el('analyze-btn').addEventListener('click', runAnalysis);
  el('analysis-input').addEventListener('keydown', (event) => {
    if (event.key === 'Enter') runAnalysis();
  });
  el('string-to-editor-btn').addEventListener('click', stringToEditor);
  el('editor-to-string-btn').addEventListener('click', editorToString);
  el('clear-editor-btn').addEventListener('click', () => {
    state.editorRefs = [];
    renderEditor();
    el('editor-status').textContent = '';
    clearError();
  });
}

init();
