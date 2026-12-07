// 工作台前端：槽位板、撕格标记、拖放/点选排版、校准录入、预览与原生打印、显式确认、重印谱系。
// 与服务端共用 /core.mjs 的几何与仿射/ SVG 构建逻辑，保证预览与打印使用同一变换。

import { slotRect, slotCount, buildPrintSvg, matrixToSvg, escapeXml } from '/core.mjs';

const $ = (id) => document.getElementById(id);

const ui = {
  sheetSelect: $('sheet-select'),
  newSheetBtn: $('new-sheet-btn'),
  sheetMeta: $('sheet-meta'),
  modeLayout: $('mode-layout'),
  modeMark: $('mode-mark'),
  modeHint: $('mode-hint'),
  sheetSvg: $('sheet-svg'),
  slotCount: $('slot-count'),
  markSheetId: $('mark-sheet-id'),
  clearMarksBtn: $('clear-marks-btn'),
  labelPalette: $('label-palette'),
  assignNextBtn: $('assign-next-btn'),
  batchStatus: $('batch-status'),
  batchBanner: $('batch-banner'),
  assignmentList: $('assignment-list'),
  newBatchBtn: $('new-batch-btn'),
  previewBtn: $('preview-btn'),
  printBtn: $('print-btn'),
  confirmBtn: $('confirm-btn'),
  actionMsg: $('action-msg'),
  calPrintBtn: $('cal-print-btn'),
  calForm: $('cal-form'),
  calApplyBtn: $('cal-apply-btn'),
  calResetInputsBtn: $('cal-reset-inputs-btn'),
  calMatrix: $('cal-matrix'),
  calStatus: $('cal-status'),
  calError: $('cal-error'),
  historyList: $('history-list'),
  previewModal: $('preview-modal'),
  previewRoot: $('preview-root'),
  previewClose: $('preview-close'),
  modalPrintBtn: $('modal-print-btn'),
  modalConfirmBtn: $('modal-confirm-btn'),
  printRoot: $('print-root'),
};

let state = null;
let activeSheetId = localStorage.getItem('wb-active-sheet') || '';
let activeBatchId = localStorage.getItem('wb-active-batch') || '';
let mode = 'layout'; // 'layout' | 'mark'
let armedLabelId = null;
let selectedSlot = null;
const checkedLabels = new Set();
let confirmToken = null;
let calDraft = null; // 当前校准表单中的 measured 三对坐标

// ---------- API ----------
async function api(path, options = {}) {
  const res = await fetch(path, {
    ...options,
    headers: { 'content-type': 'application/json', ...(options.headers || {}) },
    body: options.body ? JSON.stringify(options.body) : undefined,
  });
  const data = await res.json().catch(() => null);
  if (!res.ok || (data && data.ok === false)) {
    const err = new Error(data?.error?.message || `请求失败（HTTP ${res.status}）`);
    err.status = res.status;
    err.data = data;
    throw err;
  }
  return data;
}

async function refreshState() {
  state = (await api('/api/state')).state;
}

function activeSheet() {
  return state.sheets[activeSheetId] || Object.values(state.sheets)[0];
}

function activeBatch() {
  const sheet = activeSheet();
  let batch = activeBatchId && state.batches[activeBatchId] && state.batches[activeBatchId].sheetId === sheet.id
    ? state.batches[activeBatchId] : null;
  if (!batch) {
    const drafts = Object.values(state.batches)
      .filter((b) => b.sheetId === sheet.id && b.status === 'draft')
      .sort((a, b) => b.updatedAt.localeCompare(a.updatedAt));
    batch = drafts[0] || null;
    if (batch) { activeBatchId = batch.id; localStorage.setItem('wb-active-batch', activeBatchId); }
  }
  return batch;
}

function batchItems(batch) {
  if (!batch) return [];
  return batch.assignments.map((a) => ({
    labelId: a.labelId,
    slotIndex: a.slotIndex,
    instanceId: a.instanceId,
    text: state.labels[a.labelId]?.text ?? a.labelId,
  }));
}

function currentMatrix(sheet) {
  return state.calibrations[sheet.templateId]?.matrix || [1, 0, 0, 1, 0, 0];
}

function setMessage(text, kind = 'ok') {
  ui.actionMsg.textContent = text || '';
  ui.actionMsg.className = `action-msg ${kind === 'err' ? 'err' : 'ok'}`;
}

// ---------- 初始化 ----------
async function init() {
  await refreshState();
  if (!state.sheets[activeSheetId]) activeSheetId = Object.keys(state.sheets)[0];
  activeSheetId = activeSheetId || Object.keys(state.sheets)[0];
  localStorage.setItem('wb-active-sheet', activeSheetId);
  await ensureDraft();
  bindEvents();
  renderAll();
}

async function ensureDraft() {
  const sheet = activeSheet();
  const batch = activeBatch();
  if (!batch || batch.status !== 'draft') {
    try {
      const res = await api('/api/batches', { method: 'POST', body: { sheetId: sheet.id } });
      activeBatchId = res.batch.id;
      localStorage.setItem('wb-active-batch', activeBatchId);
      await refreshState();
    } catch (err) {
      setMessage(err.message, 'err');
    }
  }
}

// ---------- 渲染：纸张槽位 SVG ----------
function renderSheetSvg() {
  const sheet = activeSheet();
  const n = slotCount(sheet);
  const batch = activeBatch();
  const items = batchItems(batch);
  const slotToItem = new Map(items.map((it) => [it.slotIndex, it]));
  const usedSet = new Set(sheet.usedSlots);

  let svg = '';
  svg += `<rect x="0" y="0" width="${sheet.width}" height="${sheet.height}" fill="#ffffff" stroke="#c3cede" stroke-width="0.3"/>`;
  for (let i = 0; i < n; i++) {
    const r = slotRect(sheet, i);
    const item = slotToItem.get(i);
    const isUsed = usedSet.has(i);
    const cls = ['slot-group'];
    if (isUsed) cls.push('used');
    else if (item) cls.push('pending');
    else cls.push('free');
    if (selectedSlot === i) cls.push('selected');
    svg += `<g class="${cls.join(' ')}" data-slot-index="${i}" tabindex="0" role="button" aria-label="槽位 ${i}${isUsed ? '，已撕掉' : item ? `，已放 ${item.text}` : '，空槽'}">`;
    svg += `<rect class="slot-rect" x="${r.x}" y="${r.y}" width="${r.width}" height="${r.height}" rx="0.8"/>`;
    svg += `<text class="slot-index" x="${r.x + 1.1}" y="${r.y + 3.1}">${i}</text>`;
    if (isUsed) {
      const cx = r.x + r.width / 2, cy = r.y + r.height / 2;
      svg += `<line class="slot-tear" x1="${r.x + 2}" y1="${r.y + 2}" x2="${r.x + r.width - 2}" y2="${r.y + r.height - 2}"/>`;
      svg += `<line class="slot-tear" x1="${r.x + r.width - 2}" y1="${r.y + 2}" x2="${r.x + 2}" y2="${r.y + r.height - 2}"/>`;
      svg += `<text class="slot-tear-text" x="${cx}" y="${cy + 1}" text-anchor="middle" dominant-baseline="middle">已撕</text>`;
    } else if (item) {
      const cx = r.x + r.width / 2, cy = r.y + r.height / 2;
      svg += `<text class="slot-label-text" x="${cx}" y="${cy - 1.6}" text-anchor="middle" dominant-baseline="middle">${escapeXml(item.text)}</text>`;
      svg += `<text class="slot-label-id" x="${cx}" y="${cy + 3.4}" text-anchor="middle" dominant-baseline="middle">${escapeXml(item.labelId)}</text>`;
    }
    svg += `</g>`;
  }
  ui.sheetSvg.innerHTML = svg;

  const freeCount = n - sheet.usedSlots.length - items.length;
  ui.slotCount.textContent = `共 ${n} 槽 · 已撕/已用 ${sheet.usedSlots.length} · 本次待印 ${items.length} · 空闲 ${Math.max(0, freeCount)}`;
  ui.markSheetId.textContent = sheet.id;
}

// ---------- 渲染：标签池 ----------
function renderLabelPalette() {
  const recordsByLabel = new Map();
  for (const rec of state.records) {
    if (!recordsByLabel.has(rec.labelId)) recordsByLabel.set(rec.labelId, []);
    recordsByLabel.get(rec.labelId).push(rec);
  }
  const batch = activeBatch();
  const placedIds = new Set(batch ? batch.assignments.map((a) => a.labelId) : []);

  ui.labelPalette.innerHTML = Object.values(state.labels).map((label) => {
    const recs = recordsByLabel.get(label.id) || [];
    const reprints = recs.filter((r) => (r.lineage?.generation ?? 0) > 0).length;
    const armed = armedLabelId === label.id ? ' armed' : '';
    const checked = checkedLabels.has(label.id) ? 'checked' : '';
    return `
      <div class="label-card${armed}" draggable="true" data-label-id="${escapeXml(label.id)}" title="拖到槽位，或点选后点槽位">
        <div class="lc-top">
          <input type="checkbox" data-check-label="${escapeXml(label.id)}" ${checked} aria-label="选择 ${escapeXml(label.text)}">
          <div>
            <div class="lc-text">${escapeXml(label.text)}</div>
            <div class="lc-id">${escapeXml(label.id)}</div>
          </div>
        </div>
        <div class="lc-tags">
          ${placedIds.has(label.id) ? '<span class="tag">已在本批次</span>' : ''}
          ${recs.length ? `<span class="tag tag-done">已印 ${recs.length} 次</span>` : ''}
          ${reprints ? `<span class="tag tag-reprint">重印 ${reprints} 次</span>` : ''}
        </div>
      </div>`;
  }).join('');
}

// ---------- 渲染：批次列表与按钮状态 ----------
function renderBatchPanel() {
  const batch = activeBatch();
  const sheet = activeSheet();
  const items = batchItems(batch);
  const confirmed = batch?.status === 'confirmed';

  ui.batchStatus.textContent = confirmed ? '已确认完成' : batch ? '未确认草稿（可继续排版）' : '无批次';
  ui.batchStatus.className = `badge ${confirmed ? 'confirmed' : 'draft'}`;

  if (confirmed) {
    const recs = state.records.filter((r) => r.batchId === batch.id);
    ui.batchBanner.className = 'batch-banner confirmed';
    ui.batchBanner.textContent = `批次 ${batch.id} 已于 ${new Date(batch.confirmedAt).toLocaleString('zh-CN')} 确认，写入 ${recs.length} 条打印记录，槽位 ${batch.assignments.map((a) => a.slotIndex).join('、')} 已计入纸张 ${sheet.id} 的 usedSlots。已完成实例不能原地修改；需要再印请用历史中的“重印”。`;
  } else if (batch) {
    ui.batchBanner.className = 'batch-banner';
    ui.batchBanner.textContent = `批次 ${batch.id}（${batch.kind === 'reprint' ? '重印批次，关联原实例 ' + (batch.originPrintInstanceId || '') : '普通排版'}）保存在服务端；刷新页面可继续。浏览器打印取消不会完成，需手动确认。`;
  } else {
    ui.batchBanner.className = 'batch-banner hidden';
    ui.batchBanner.textContent = '';
  }

  ui.assignmentList.innerHTML = items.length === 0
    ? '<li class="hint">还没有放入标签：拖标签到槽位，或勾选标签后点“放入最小空槽”。</li>'
    : items.map((it) => {
        const inst = state.instances[it.instanceId];
        const isReprint = inst?.lineage?.kind === 'reprint';
        return `
        <li class="assignment-item" draggable="true" data-drag-label="${escapeXml(it.labelId)}" data-drag-instance="${escapeXml(it.instanceId || '')}">
          <span class="ai-slot">槽 ${it.slotIndex}</span>
          <span>
            <span class="ai-text">${escapeXml(it.text)}</span>
            <span class="ai-id"> ${escapeXml(it.labelId)}</span>
          </span>
          ${isReprint ? `<span class="ai-lineage">重印自 ${escapeXml(inst.lineage.reprintOf)}（第 ${inst.lineage.generation} 代）</span>` : ''}
          <span class="ai-spacer"></span>
          ${!confirmed ? `
            <button type="button" class="icon-btn" data-move-auto="${escapeXml(it.labelId)}" title="移到下一个最小空槽">移空槽</button>
            <button type="button" class="icon-btn danger" data-remove="${escapeXml(it.labelId)}">移出</button>` : ''}
        </li>`;
      }).join('');

  const hasItems = items.length > 0;
  ui.previewBtn.disabled = !hasItems;
  ui.printBtn.disabled = !hasItems;
  ui.modalPrintBtn.disabled = !hasItems;
  ui.confirmBtn.disabled = !hasItems || confirmed;
  ui.modalConfirmBtn.disabled = !hasItems || confirmed;
  ui.newBatchBtn.textContent = confirmed ? '新建下一批次' : '新建批次';
}

// ---------- 渲染：校准 ----------
function renderCalibration() {
  const sheet = activeSheet();
  const cal = state.calibrations[sheet.templateId];
  if (!calDraft) calDraft = { logical: cal?.logical || [[0, 0], [sheet.width, 0], [0, sheet.height]], measured: (cal?.measured || cal?.logical || [[0, 0], [sheet.width, 0], [0, sheet.height]]).map((p) => [...p]) };

  ui.calStatus.textContent = cal ? '上次有效：已保存' : '无有效配置（使用恒等）';
  ui.calStatus.className = `badge ${cal ? 'valid' : 'invalid'}`;
  ui.calMatrix.textContent = `matrix[${currentMatrix(sheet).map((v) => (Math.round(v * 1e6) / 1e6)).join(', ')}]  // ${matrixToSvg(currentMatrix(sheet))}`;

  ui.calForm.innerHTML = calDraft.logical.map((lp, i) => `
    <div class="cal-row">
      <span class="cal-tag">十字 ${i + 1}</span>
      <label class="cal-input">逻辑 (${lp[0]}, ${lp[1]}) mm
        <input type="number" step="0.01" data-cal-x="${i}" value="${calDraft.measured[i][0]}" aria-label="十字 ${i + 1} 实测 X 毫米">
      </label>
      <label class="cal-input">实测 Y
        <input type="number" step="0.01" data-cal-y="${i}" value="${calDraft.measured[i][1]}" aria-label="十字 ${i + 1} 实测 Y 毫米">
      </label>
    </div>`).join('');
}

// ---------- 渲染：历史/重印 ----------
function renderHistory() {
  const recs = [...state.records].sort((a, b) => b.confirmedAt.localeCompare(a.confirmedAt));
  if (recs.length === 0) {
    ui.historyList.innerHTML = '<p class="hint">还没有确认完成的打印记录。完成排版并点击“已经印到这张纸”后，这里会出现记录，可对任一记录发起重印。</p>';
    return;
  }
  ui.historyList.innerHTML = recs.map((r) => {
    const label = state.labels[r.labelId];
    const gen = r.lineage?.generation ?? 0;
    const reprintOf = r.lineage?.reprintOf;
    return `
    <div class="history-item">
      <div class="hi-row1">
        <span class="hi-text">${escapeXml(label?.text || r.labelId)}</span>
        <span class="hi-id">${escapeXml(r.labelId)}</span>
        <span class="gen-badge ${gen > 0 ? 'reprint' : ''}">${gen > 0 ? `重印第 ${gen} 代` : '首次打印'}</span>
        <span class="hi-spacer"></span>
        <button type="button" class="icon-btn" data-reprint="${escapeXml(r.printInstanceId)}">重印（新实例/新空槽）</button>
      </div>
      <div class="hi-meta">
        记录 ${escapeXml(r.id)} · 实例 ${escapeXml(r.printInstanceId)}<br>
        纸张 ${escapeXml(r.sheetId)} · 槽位 ${r.slotIndex} · 确认于 ${new Date(r.confirmedAt).toLocaleString('zh-CN')}
        ${reprintOf ? `<br>谱系：原实例 ${escapeXml(reprintOf)} → 本实例（labelId 不变，仍为同一样品）` : ''}
      </div>
    </div>`;
  }).join('');
}

function renderSheetSelect() {
  const sheets = Object.values(state.sheets);
  ui.sheetSelect.innerHTML = sheets.map((s) =>
    `<option value="${escapeXml(s.id)}" ${s.id === activeSheetId ? 'selected' : ''}>${escapeXml(s.id)}（${s.width}×${s.height}mm · 已用 ${s.usedSlots.length}/${slotCount(s)}）</option>`
  ).join('');
  const sheet = activeSheet();
  ui.sheetMeta.textContent = `模板 ${sheet.templateId} · ${sheet.rows}×${sheet.cols} 槽 · 起点 (${sheet.originX},${sheet.originY}) · 格 ${sheet.slotWidth}×${sheet.slotHeight}mm · 间距 ${sheet.gapX}/${sheet.gapY}mm`;
}

function updatePageSizeStyle() {
  const sheet = activeSheet();
  // 放到 <head> 末尾，确保动态 @page 尺寸覆盖 styles.css 中的静态兜底规则。
  document.getElementById('dynamic-page-size')?.remove();
  const styleEl = document.createElement('style');
  styleEl.id = 'dynamic-page-size';
  styleEl.textContent = `@page { size: ${sheet.width}mm ${sheet.height}mm; margin: 0; }`;
  document.head.appendChild(styleEl);
  document.documentElement.style.setProperty('--sheet-w', `${sheet.width}mm`);
  document.documentElement.style.setProperty('--sheet-h', `${sheet.height}mm`);
}

function newConfirmToken() {
  if (globalThis.crypto?.randomUUID) return crypto.randomUUID();
  return `confirm-${Date.now()}-${Math.random().toString(36).slice(2, 10)}`;
}

// 构建当前批次的打印 SVG（屏幕预览与 #print-root 共用）。
function buildCurrentPrintSvg() {
  const sheet = activeSheet();
  const batch = activeBatch();
  const items = batchItems(batch);
  return buildPrintSvg({ sheet, items, matrix: currentMatrix(sheet) });
}

function updatePrintRoot() {
  const batch = activeBatch();
  if (batch && batchItems(batch).length > 0) {
    ui.printRoot.innerHTML = buildCurrentPrintSvg();
  } else {
    ui.printRoot.innerHTML = '';
  }
}

function renderAll() {
  renderSheetSelect();
  renderSheetSvg();
  renderLabelPalette();
  renderBatchPanel();
  renderCalibration();
  renderHistory();
  updatePageSizeStyle();
  updatePrintRoot();
}

// ---------- 排版操作 ----------
function desiredAssignments() {
  const batch = activeBatch();
  return batch ? batch.assignments.map((a) => ({ labelId: a.labelId, slotIndex: a.slotIndex })) : [];
}

async function saveDesired(desired, successMsg) {
  const batch = activeBatch();
  if (!batch) throw new Error('当前没有批次');
  const res = await api(`/api/batches/${batch.id}/layout`, { method: 'PUT', body: { assignments: desired } });
  await refreshState();
  // 服务端可能复用/保留同一批次 id
  activeBatchId = res.batch.id;
  localStorage.setItem('wb-active-batch', activeBatchId);
  renderAll();
  if (successMsg) setMessage(successMsg, 'ok');
  return res;
}

async function placeLabel(labelId, slotIndex) {
  const sheet = activeSheet();
  if (sheet.usedSlots.includes(slotIndex)) {
    setMessage(`槽位 ${slotIndex} 已标记撕掉/已用，不能放入（纸张 ${sheet.id} 的独立 usedSlots）`, 'err');
    return;
  }
  const desired = desiredAssignments().filter((a) => a.labelId !== labelId);
  desired.push({ labelId, slotIndex });
  try {
    await saveDesired(desired, `已把 ${state.labels[labelId]?.text || labelId} 放到槽位 ${slotIndex}`);
    armedLabelId = null;
    renderLabelPalette();
  } catch (err) {
    setMessage(err.data?.exceededSlots ? `${err.message}（超出槽位：${err.data.exceededSlots.join(',')}）` : err.message, 'err');
    await refreshState(); renderAll();
  }
}

async function removeLabel(labelId) {
  const desired = desiredAssignments().filter((a) => a.labelId !== labelId);
  try { await saveDesired(desired, `已移出 ${labelId}（未确认实例已删除，可重新排版）`); }
  catch (err) { setMessage(err.message, 'err'); }
}

async function moveToNextFree(labelId) {
  const sheet = activeSheet();
  const occupied = new Set(desiredAssignments().map((a) => a.slotIndex));
  const total = slotCount(sheet);
  let target = 0;
  while (target < total && (sheet.usedSlots.includes(target) || occupied.has(target))) target++;
  if (target >= total) { setMessage('没有空闲槽位', 'err'); return; }
  await placeLabel(labelId, target);
}

async function assignCheckedToNext() {
  const ids = [...checkedLabels];
  if (ids.length === 0) { setMessage('请先勾选至少一个标签', 'err'); return; }
  const sheet = activeSheet();
  const desired = desiredAssignments().filter((a) => !checkedLabels.has(a.labelId));
  const occupied = new Set(desired.map((a) => a.slotIndex));
  let cursor = 0;
  for (const labelId of ids) {
    while (cursor < slotCount(sheet) && (sheet.usedSlots.includes(cursor) || occupied.has(cursor))) cursor++;
    if (cursor >= slotCount(sheet)) { setMessage('空槽不足，未能全部放入', 'err'); break; }
    desired.push({ labelId, slotIndex: cursor });
    occupied.add(cursor);
    cursor++;
  }
  try {
    await saveDesired(desired, `已把 ${ids.length} 个勾选标签放入最小空槽`);
    checkedLabels.clear();
  } catch (err) { setMessage(err.message, 'err'); await refreshState(); renderAll(); }
}

async function toggleSlotMark(slotIndex, used) {
  const sheet = activeSheet();
  try {
    await api(`/api/sheets/${sheet.id}/slots/${slotIndex}/mark`, { method: 'POST', body: { used } });
    await refreshState();
    renderAll();
    setMessage(`槽位 ${slotIndex} 已${used ? '标记为撕掉/已用' : '取消标记'}（仅纸张 ${sheet.id}）`, 'ok');
  } catch (err) { setMessage(err.message, 'err'); }
}

// ---------- 预览 / 打印 / 确认 ----------
function openPreview() {
  updatePrintRoot();
  ui.previewRoot.innerHTML = buildCurrentPrintSvg();
  ui.previewModal.classList.remove('hidden');
}
function closePreview() { ui.previewModal.classList.add('hidden'); }

function doPrint() {
  updatePrintRoot();
  // 原生浏览器打印；对话框取消/确认都不会回传成功，完成只能由显式确认写入。
  window.print();
  setMessage('打印对话框已关闭：若确实已印到这张纸，请点击“已经印到这张纸”确认；取消对话框不会记录完成。', 'ok');
}

async function confirmPrinted() {
  const batch = activeBatch();
  if (!batch || batch.status === 'confirmed') return;
  ui.confirmBtn.disabled = true;
  ui.modalConfirmBtn.disabled = true;
  if (!confirmToken) confirmToken = newConfirmToken();
  try {
    const res = await api(`/api/batches/${batch.id}/confirm`, {
      method: 'POST',
      body: { clientConfirmId: confirmToken },
    });
    confirmToken = null;
    await refreshState();
    renderAll();
    if (res.alreadyConfirmed || res.idempotent) {
      setMessage('该批次此前已确认过：本次重发未重复消耗槽位、未重复写记录。', 'ok');
    } else {
      setMessage(`已确认 ${res.records.length} 条打印完成；槽位 ${res.sheet.usedSlots.join('、')} 现为纸张 ${res.sheet.id} 的 usedSlots。`, 'ok');
    }
  } catch (err) {
    setMessage(`确认失败：${err.message}（可重试，服务端按批次幂等）`, 'err');
    ui.confirmBtn.disabled = false;
    ui.modalConfirmBtn.disabled = false;
  }
}

// ---------- 校准提交 ----------
async function applyCalibration() {
  const sheet = activeSheet();
  const logical = calDraft.logical.map((p) => [...p]);
  const measured = [0, 1, 2].map((i) => [
    Number(ui.calForm.querySelector(`[data-cal-x="${i}"]`).value),
    Number(ui.calForm.querySelector(`[data-cal-y="${i}"]`).value),
  ]);
  if (measured.some((p) => !Number.isFinite(p[0]) || !Number.isFinite(p[1]))) {
    ui.calError.classList.remove('hidden');
    ui.calError.textContent = '请填全三个十字的实测 X/Y 数字坐标（毫米）。';
    return;
  }
  ui.calApplyBtn.disabled = true;
  try {
    const res = await api(`/api/sheets/${sheet.id}/calibration`, { method: 'POST', body: { logical, measured } });
    ui.calError.classList.add('hidden');
    await refreshState();
    calDraft = null;
    renderAll();
    setMessage(`校准已通过并保存：${matrixToSvg(res.matrix)}（预览与打印均使用该变换）`, 'ok');
  } catch (err) {
    const data = err.data || {};
    const lines = (data.errors || [{ message: err.message }]).map((e) => `<li>${escapeXml(e.message)}</li>`).join('');
    const slots = data.exceededSlots?.length ? `<p><b>超出的槽位：${data.exceededSlots.join('、')}</b></p>` : '';
    ui.calError.classList.remove('hidden');
    ui.calError.innerHTML = `<b>校准被拒绝，已保留上次有效配置。</b>${slots}<ul>${lines}</ul>`;
    setMessage('校准失败：' + err.message, 'err');
    await refreshState(); // 服务端未改配置，刷新以确保界面回到上次有效矩阵
    renderCalibration();
  } finally {
    ui.calApplyBtn.disabled = false;
  }
}

// ---------- 重印 ----------
async function reprint(originInstanceId) {
  const sheet = activeSheet();
  try {
    const res = await api('/api/reprints', {
      method: 'POST',
      body: { originPrintInstanceId: originInstanceId, sheetId: sheet.id },
    });
    activeSheetId = res.batch.sheetId;
    activeBatchId = res.batch.id;
    localStorage.setItem('wb-active-sheet', activeSheetId);
    localStorage.setItem('wb-active-batch', activeBatchId);
    await refreshState();
    calDraft = null;
    renderAll();
    setMessage(`已发起重印：新实例 ${res.instance.id} 关联原实例 ${res.origin.id} 与 labelId ${res.instance.labelId}，分配新空槽 ${res.instance.slotIndex}；原纸 usedSlots 未改动，确认后才消耗新槽。`, 'ok');
  } catch (err) {
    setMessage(`重印失败：${err.message}`, 'err');
  }
}

// ---------- 事件绑定 ----------
function bindEvents() {
  ui.sheetSelect.addEventListener('change', async () => {
    activeSheetId = ui.sheetSelect.value;
    localStorage.setItem('wb-active-sheet', activeSheetId);
    activeBatchId = '';
    armedLabelId = null;
    selectedSlot = null;
    calDraft = null;
    await ensureDraft();
    renderAll();
  });

  ui.newSheetBtn.addEventListener('click', async () => {
    try {
      const res = await api('/api/sheets', { method: 'POST', body: {} });
      activeSheetId = res.sheet.id;
      activeBatchId = '';
      localStorage.setItem('wb-active-sheet', activeSheetId);
      localStorage.setItem('wb-active-batch', '');
      await refreshState();
      calDraft = null;
      await ensureDraft();
      renderAll();
      setMessage(`已创建同模板新纸张 ${res.sheet.id}，usedSlots 为空，与其他纸张完全独立。`, 'ok');
    } catch (err) { setMessage(err.message, 'err'); }
  });

  ui.newBatchBtn.addEventListener('click', async () => {
    try {
      const res = await api('/api/batches', { method: 'POST', body: { sheetId: activeSheet().id } });
      activeBatchId = res.batch.id;
      localStorage.setItem('wb-active-batch', activeBatchId);
      await refreshState();
      renderAll();
      setMessage('已新建普通批次（若已有普通草稿则复用）。', 'ok');
    } catch (err) { setMessage(err.message, 'err'); }
  });

  ui.modeLayout.addEventListener('click', () => setMode('layout'));
  ui.modeMark.addEventListener('click', () => setMode('mark'));

  ui.clearMarksBtn.addEventListener('click', async () => {
    const sheet = activeSheet();
    if (sheet.usedSlots.length === 0) { setMessage('当前纸张没有撕格标记。', 'ok'); return; }
    if (!window.confirm(`确定清除纸张 ${sheet.id} 的全部 ${sheet.usedSlots.length} 个撕格标记吗？仅影响这张纸。`)) return;
    try {
      for (const idx of [...sheet.usedSlots]) {
        await api(`/api/sheets/${sheet.id}/slots/${idx}/mark`, { method: 'POST', body: { used: false } });
      }
      await refreshState(); renderAll();
      setMessage(`已清除纸张 ${sheet.id} 的撕格标记。`, 'ok');
    } catch (err) { setMessage(err.message, 'err'); }
  });

  // 标签池：勾选 + 点选武装 + 拖放
  ui.labelPalette.addEventListener('change', (e) => {
    const cb = e.target.closest('[data-check-label]');
    if (!cb) return;
    const id = cb.getAttribute('data-check-label');
    if (cb.checked) checkedLabels.add(id); else checkedLabels.delete(id);
  });
  ui.labelPalette.addEventListener('click', (e) => {
    const card = e.target.closest('.label-card');
    if (!card || e.target.closest('input[type="checkbox"]')) return;
    const id = card.getAttribute('data-label-id');
    armedLabelId = armedLabelId === id ? null : id;
    renderLabelPalette();
    if (armedLabelId) setMessage(`已选中 ${state.labels[id]?.text || id}：点击纸面上的空槽放入（或直接拖放）。`, 'ok');
  });
  ui.labelPalette.addEventListener('dragstart', (e) => {
    const card = e.target.closest('.label-card');
    if (!card) return;
    e.dataTransfer.setData('application/x-label-id', card.getAttribute('data-label-id'));
    e.dataTransfer.setData('text/plain', card.getAttribute('data-label-id'));
    e.dataTransfer.effectAllowed = 'move';
  });

  ui.assignNextBtn.addEventListener('click', assignCheckedToNext);

  // 槽位板：点击 / 键盘 / 拖放目标
  ui.sheetSvg.addEventListener('click', (e) => {
    const g = e.target.closest('.slot-group');
    if (!g) return;
    const slotIndex = Number(g.getAttribute('data-slot-index'));
    handleSlotActivate(slotIndex);
  });
  ui.sheetSvg.addEventListener('keydown', (e) => {
    if (e.key !== 'Enter' && e.key !== ' ') return;
    const g = e.target.closest('.slot-group');
    if (!g) return;
    e.preventDefault();
    handleSlotActivate(Number(g.getAttribute('data-slot-index')));
  });
  ui.sheetSvg.addEventListener('dragover', (e) => {
    const g = e.target.closest('.slot-group');
    if (!g) return;
    e.preventDefault();
    e.dataTransfer.dropEffect = 'move';
    ui.sheetSvg.querySelectorAll('.slot-group.drop-hover').forEach((x) => x.classList.remove('drop-hover'));
    g.classList.add('drop-hover');
  });
  ui.sheetSvg.addEventListener('dragleave', (e) => {
    const g = e.target.closest('.slot-group');
    if (g) g.classList.remove('drop-hover');
  });
  ui.sheetSvg.addEventListener('drop', async (e) => {
    const g = e.target.closest('.slot-group');
    if (!g) return;
    e.preventDefault();
    g.classList.remove('drop-hover');
    const labelId = e.dataTransfer.getData('application/x-label-id') || e.dataTransfer.getData('text/plain');
    const slotIndex = Number(g.getAttribute('data-slot-index'));
    if (labelId) await placeLabel(labelId, slotIndex);
  });

  async function handleSlotActivate(slotIndex) {
    if (mode === 'mark') {
      const used = activeSheet().usedSlots.includes(slotIndex);
      await toggleSlotMark(slotIndex, !used);
      return;
    }
    selectedSlot = slotIndex;
    renderSheetSvg();
    if (armedLabelId) {
      await placeLabel(armedLabelId, slotIndex);
    } else {
      const item = batchItems(activeBatch()).find((it) => it.slotIndex === slotIndex);
      if (item) setMessage(`槽位 ${slotIndex}：${item.text}（${item.labelId}）。可在右侧批次列表移出或移到空槽。`, 'ok');
      else setMessage(`选中空槽 ${slotIndex}：先在左侧标签卡片点选一个标签，再点此槽位。`, 'ok');
    }
  }

  // 批次列表：移出 / 移空槽 / 行拖拽移动
  ui.assignmentList.addEventListener('click', async (e) => {
    const removeBtn = e.target.closest('[data-remove]');
    const moveBtn = e.target.closest('[data-move-auto]');
    if (removeBtn) await removeLabel(removeBtn.getAttribute('data-remove'));
    else if (moveBtn) await moveToNextFree(moveBtn.getAttribute('data-move-auto'));
  });
  ui.assignmentList.addEventListener('dragstart', (e) => {
    const row = e.target.closest('.assignment-item');
    if (!row) return;
    const id = row.getAttribute('data-drag-label');
    e.dataTransfer.setData('application/x-label-id', id);
    e.dataTransfer.setData('text/plain', id);
    e.dataTransfer.effectAllowed = 'move';
  });

  // 预览 / 打印 / 确认
  ui.previewBtn.addEventListener('click', openPreview);
  ui.previewClose.addEventListener('click', closePreview);
  ui.previewModal.addEventListener('click', (e) => { if (e.target === ui.previewModal) closePreview(); });
  ui.printBtn.addEventListener('click', doPrint);
  ui.modalPrintBtn.addEventListener('click', doPrint);
  ui.confirmBtn.addEventListener('click', confirmPrinted);
  ui.modalConfirmBtn.addEventListener('click', confirmPrinted);
  window.addEventListener('afterprint', () => {
    // 浏览器在打印或取消后都会触发 afterprint；这里绝不自动确认，只提示用户显式确认。
    setMessage('打印对话框已关闭。只有点击“已经印到这张纸”才会记录完成；取消对话框不会消耗槽位。', 'ok');
  });

  // 校准
  ui.calPrintBtn.addEventListener('click', () => {
    window.open(`/calibration-print?sheetId=${encodeURIComponent(activeSheetId)}`, '_blank', 'noopener');
  });
  ui.calApplyBtn.addEventListener('click', applyCalibration);
  ui.calResetInputsBtn.addEventListener('click', () => { calDraft = null; renderCalibration(); });
  ui.calForm.addEventListener('input', (e) => {
    const xEl = e.target.closest('[data-cal-x]');
    const yEl = e.target.closest('[data-cal-y]');
    if (!calDraft) return;
    if (xEl) calDraft.measured[Number(xEl.getAttribute('data-cal-x'))][0] = Number(xEl.value);
    if (yEl) calDraft.measured[Number(yEl.getAttribute('data-cal-y'))][1] = Number(yEl.value);
  });

  // 历史重印
  ui.historyList.addEventListener('click', async (e) => {
    const btn = e.target.closest('[data-reprint]');
    if (!btn) return;
    await reprint(btn.getAttribute('data-reprint'));
  });
}

function setMode(next) {
  mode = next;
  ui.modeLayout.classList.toggle('active', mode === 'layout');
  ui.modeMark.classList.toggle('active', mode === 'mark');
  ui.modeLayout.setAttribute('aria-pressed', String(mode === 'layout'));
  ui.modeMark.setAttribute('aria-pressed', String(mode === 'mark'));
  ui.modeHint.textContent = mode === 'mark'
    ? '标记模式：点击槽位在“已撕掉/已用”与空槽之间切换。状态只属于当前纸张实例。'
    : '把右侧标签卡片拖到槽位；也可以先点选标签再点槽位。点击已放入的槽位可选中，在右侧调整或移出。';
  ui.sheetSvg.style.cursor = mode === 'mark' ? 'crosshair' : 'default';
  renderSheetSvg();
}

init().catch((err) => {
  setMessage(`工作台初始化失败：${err.message}`, 'err');
  console.error(err);
});
