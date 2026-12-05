/*
 * 交互界面。所有渲染都是“当前快照 -> HTML”的纯函数，便于逐周期回放：
 * 前进、后退、跳到某周期、自动播放。数据全部来自 src/core.js 的周期快照。
 */

import {
  Machine,
  exportRecord,
  replayRecord,
  parseProgram,
  REGISTER_NAMES,
} from './core.js';
import { SCENARIOS, SCENARIO_BY_ID, START_PROGRAM, START_CONFIG } from './scenarios.js';

const $ = (id) => document.getElementById(id);
const escapeHtml = (text) =>
  String(text ?? '')
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');

const state = {
  machine: null,
  viewIndex: 0,
  timer: null,
  delayMs: 750,
  savedRecord: null,
  readonly: false,
  scenarios: SCENARIOS,
  lastConfig: START_CONFIG,
  lastProgram: START_PROGRAM,
  initialRegisters: { ...START_CONFIG.initialRegisters },
};

function currentSnapshot() {
  return state.machine.timeline[state.viewIndex] ?? state.machine.lastCycle;
}

function atLatest() {
  return state.viewIndex >= state.machine.timeline.length - 1;
}

function isLive() {
  return !state.readonly && atLatest();
}

function toast(message, kind = '') {
  const el = $('toast');
  el.textContent = message;
  el.className = `toast show ${kind}`;
  clearTimeout(toast.timer);
  toast.timer = setTimeout(() => {
    el.className = 'toast';
  }, 3400);
}

function readNumber(id, fallback, min = 1, max = 64) {
  const value = Number($(id).value);
  if (!Number.isInteger(value) || value < min || value > max) return fallback;
  return value;
}

function configFromForm() {
  return {
    issueWidth: readNumber('cfgIssue', 2, 1, 8),
    commitWidth: readNumber('cfgCommit', 1, 1, 8),
    robSize: readNumber('cfgRob', 8, 1, 32),
    stationCount: readNumber('cfgStations', 2, 1, 8),
    fetchQueueSize: readNumber('cfgQueue', 4, 1, 16),
    latencies: {
      MOVI: readNumber('latMovi', 1, 1, 40),
      ADD: readNumber('latAdd', 2, 1, 40),
      MUL: readNumber('latMul', 6, 1, 40),
      BRANCH: readNumber('latBranch', 1, 1, 40),
      TRAP: readNumber('latTrap', 1, 1, 40),
    },
    initialRegisters: { ...state.initialRegisters },
  };
}

function writeConfigForm(config = {}) {
  $('cfgIssue').value = config.issueWidth ?? 2;
  $('cfgCommit').value = config.commitWidth ?? 1;
  $('cfgRob').value = config.robSize ?? 8;
  $('cfgStations').value = config.stationCount ?? 2;
  $('cfgQueue').value = config.fetchQueueSize ?? 4;
  const lat = config.latencies ?? {};
  $('latMovi').value = lat.MOVI ?? 1;
  $('latAdd').value = lat.ADD ?? 2;
  $('latMul').value = lat.MUL ?? 6;
  $('latBranch').value = lat.BRANCH ?? 1;
  $('latTrap').value = lat.TRAP ?? 1;
  if (config.initialRegisters) state.initialRegisters = { ...config.initialRegisters };
}

function setEditor(text) {
  $('programEditor').value = text;
  updateProgramSummary();
}

function updateProgramSummary() {
  const parsed = parseProgram($('programEditor').value);
  const badge = $('programInfo');
  if (parsed.errors.length) {
    badge.textContent = `解析错误 ${parsed.errors.length} 条`;
    badge.className = 'status-pill bad';
    return parsed;
  }
  badge.textContent = `${parsed.instructionCount} 条指令 · ${parsed.labels.size} 个标签`;
  badge.className = 'status-pill ok';
  return parsed;
}

function showErrors(parsed) {
  const box = $('programErrors');
  if (!parsed || !parsed.errors.length) {
    box.innerHTML = '';
    return parsed;
  }
  box.innerHTML = parsed.errors
    .map((e) => `第 ${e.lineNo} 行：${escapeHtml(e.message)}`)
    .join('\n');
  return null;
}

/* ------------------------------------------------------------------ */
/* 重新开始 / 换段 / 载入                                              */
/* ------------------------------------------------------------------ */

function resetView(keepArchitecturalState, reason) {
  const parsed = updateProgramSummary();
  if (!showErrors(parsed)) return false;
  const config = configFromForm();
  let machine;
  try {
    if (keepArchitecturalState && state.machine && !state.readonly && typeof state.machine.replaceProgram === 'function') {
      // 在现有机器上换段：必须放弃全部未提交状态，重命名表回到已提交值。
      machine = state.machine;
      machine.replaceProgram(parsed.sourceText, reason, { keepArchitecturalState: true });
      machine.config = Object.freeze({
        ...machine.config,
        ...config,
        latencies: Object.freeze({ ...config.latencies }),
        initialRegisters: Object.freeze({ ...machine.config.initialRegisters }),
      });
      const stationCount = machine.config.stationCount;
      machine.stations = Array.from({ length: stationCount }, (_, i) => ({ name: `S${i}`, tag: null, refs: [] }));
      // 换段快照必须按新结构参数重新渲染（保留站数量可能变化）。
      const snap = machine.lastCycle;
      snap.stations = machine.stations.map((s) => ({
        name: s.name,
        tag: null,
        index: null,
        text: null,
        state: '空',
        remaining: 0,
        sources: [],
      }));
      snap.robCapacity = machine.config.robSize;
    } else {
      machine = new Machine(parsed.sourceText, config);
    }
  } catch (error) {
    $('programErrors').innerHTML = escapeHtml(error.message);
    toast(error.message, 'bad');
    return false;
  }
  stopPlay();
  state.machine = machine;
  state.readonly = false;
  state.viewIndex = machine.timeline.length - 1;
  state.lastConfig = config;
  state.lastProgram = parsed.sourceText;
  renderAll();
  toast(keepArchitecturalState ? '已清空未提交状态，换入下一段程序' : '已从复位状态重新开始', 'ok');
  return true;
}

function restart() {
  resetView(false, '重新开始');
}

function changeProgram() {
  if (state.readonly) {
    toast('当前是只读记录，请先“重新开始”', 'bad');
    return;
  }
  resetView(true, '暂停后改下一段程序（清空全部未提交状态）');
}

/* ------------------------------------------------------------------ */
/* 单步 / 播放                                                         */
/* ------------------------------------------------------------------ */

function stepOnce() {
  if (!state.machine) return;
  if (state.readonly) {
    if (!atLatest()) state.viewIndex += 1;
    renderAll();
    return;
  }
  if (!atLatest()) {
    state.viewIndex += 1;
    renderAll();
    return;
  }
  const snapshot = state.machine.step();
  if (!snapshot) {
    toast(state.machine.trapReported ? '已报告异常并停机' : '程序已结束', '');
    renderAll();
    return;
  }
  state.viewIndex = state.machine.timeline.length - 1;
  renderAll();
}
function stepBack() {
  if (!state.machine || state.viewIndex <= 0) return;
  stopPlay();
  state.viewIndex -= 1;
  renderAll();
}

function runToEnd() {
  if (!state.machine || state.readonly) {
    if (state.readonly) {
      state.viewIndex = state.machine.timeline.length - 1;
      renderAll();
    }
    return;
  }
  stopPlay();
  if (!state.machine.isFinished()) {
    state.machine.runToEnd();
  }
  state.viewIndex = state.machine.timeline.length - 1;
  renderAll();
}

function togglePlay() {
  if (state.timer) {
    stopPlay();
    renderAll();
    return;
  }
  if (!state.machine) return;
  state.delayMs = Number($('speedSelect').value) || 750;
  const tick = () => {
    if (state.readonly || !atLatest()) {
      if (!atLatest()) {
        state.viewIndex += 1;
      } else {
        stopPlay();
        renderAll();
        return;
      }
    } else {
      const snapshot = state.machine.step();
      if (!snapshot) {
        stopPlay();
        renderAll();
        return;
      }
      state.viewIndex = state.machine.timeline.length - 1;
    }
    renderAll();
    if (state.timer) state.timer = setTimeout(tick, state.delayMs);
  };
  state.timer = setTimeout(tick, state.delayMs);
  $('btnPlay').textContent = '暂停播放';
  $('btnPlay').classList.add('active');
  renderButtons(currentSnapshot());
}

function stopPlay() {
  if (state.timer) clearTimeout(state.timer);
  state.timer = null;
  $('btnPlay').textContent = '自动播放';
  $('btnPlay').classList.remove('active');
}

/* ------------------------------------------------------------------ */
/* 保存 / 载入 / 重放                                                   */
/* ------------------------------------------------------------------ */

function saveRecord() {
  if (!state.machine || state.readonly) {
    toast('只读记录不能再保存；请先重新开始', 'bad');
    return;
  }
  const record = exportRecord(state.machine, {
    title: $('recordTitle').value.trim(),
    note: `运行到第 ${state.machine.cycle} 周期`,
  });
  state.savedRecord = record;
  const blob = new Blob([JSON.stringify(record, null, 2)], { type: 'application/json' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = `ooo-record-${record.traceDigest}.json`;
  document.body.appendChild(a);
  a.click();
  a.remove();
  URL.revokeObjectURL(url);
  $('btnReplaySaved').disabled = false;
  $('btnShowSaved').disabled = false;
  $('savedInfo').textContent = `已保存 ${record.timeline.length} 个周期快照 · 摘要 ${record.traceDigest}`;
  $('savedInfo').className = 'status-pill ok';
  toast('记录已下载，并留在内存中可直接重放', 'ok');
}

function replaySaved() {
  if (!state.savedRecord) {
    toast('还没有保存的记录', 'bad');
    return;
  }
  const result = replayRecord(state.savedRecord);
  renderReplayOutcome(result);
}

function loadRecordFile(file) {
  const reader = new FileReader();
  reader.onload = () => {
    let record;
    try {
      record = JSON.parse(String(reader.result));
    } catch {
      toast('文件不是合法 JSON', 'bad');
      return;
    }
    if (record?.kind !== 'ooo-lab-record') {
      toast('不是本工具保存的记录（缺少 kind）', 'bad');
      return;
    }
    state.savedRecord = record;
    $('btnReplaySaved').disabled = false;
    $('btnShowSaved').disabled = false;
    $('savedInfo').textContent = `已载入记录“${record.title || '(无标题)'}” · 摘要 ${record.traceDigest}`;
    $('savedInfo').className = 'status-pill ok';
    if (record.program) setEditor(record.program);
    if (record.config) writeConfigForm(record.config);
    renderReplayOutcome(null);
    toast('已载入记录。可“重放并核对”或“查看保存时间线”', 'ok');
  };
  reader.onerror = () => toast('读取文件失败', 'bad');
  reader.readAsText(file);
}

function showSavedTimeline() {
  if (!state.savedRecord?.timeline?.length) {
    toast('没有可查看的保存时间线', 'bad');
    return;
  }
  stopPlay();
  const record = state.savedRecord;
  const timeline = record.timeline;
  state.machine = {
    timeline,
    lastCycle: timeline.at(-1),
    config: record.config,
    trapReported: Boolean(record.summary?.trapReported),
    summary: () => record.summary ?? {},
    isFinished: () => true,
    step: () => null,
  };
  state.readonly = true;
  state.viewIndex = timeline.length - 1;
  renderAll();
  toast('只读浏览保存的周期快照', '');
}

function renderReplayOutcome(result) {
  const box = $('replayResult');
  if (!result) {
    box.className = 'report-box';
    box.innerHTML = '<span class="hint">尚未重放。</span>';
    return;
  }
  if (!result.ok) {
    box.className = 'report-box reported';
    box.innerHTML = `<b>重放失败</b><br>${result.errors.map(escapeHtml).join('<br>')}`;
    return;
  }
  if (result.identical) {
    box.className = 'report-box none';
    box.innerHTML =
      `<b>重放与保存记录逐周期一致</b><br>共 ${result.machine.timeline.length} 个快照；摘要 ` +
      `<span class="mono">${result.digest}</span> 与保存值一致。程序最终状态：` +
      `${result.machine.trapReported ? '已报告异常' : '无报告异常'}，提交 ${result.machine.commitHistory.length} 条。`;
    return;
  }
  box.className = 'report-box reported';
  let detail =
    `<b>重放与保存记录不一致</b><br>快照数量保存 ${state.savedRecord?.timeline?.length ?? '?'}、重放 ${result.machine.timeline.length}；` +
    `摘要 <span class="mono">${escapeHtml(result.digest)}</span> ≠ 保存值 <span class="mono">${escapeHtml(result.expectedDigest)}</span>。`;
  if (result.firstDifference) {
    const d = result.firstDifference;
    if (d.saved && d.replayed) {
      detail +=
        `<br>首个差异在快照 #${d.index}（周期 ${d.cycle}）。<br>保存：` +
        `<div class="mono" style="max-height:80px;overflow:auto">${escapeHtml(JSON.stringify(d.saved).slice(0, 500))}</div>` +
        `<br>重放：<div class="mono" style="max-height:80px;overflow:auto">${escapeHtml(JSON.stringify(d.replayed).slice(0, 500))}</div>`;
    } else {
      detail += `<br>快照数量不同：保存 ${d.savedLength}，重放 ${d.replayedLength}。`;
    }
  }
  box.innerHTML = detail;
}

/* ------------------------------------------------------------------ */
/* 渲染                                                                */
/* ------------------------------------------------------------------ */

function renderAll() {
  if (!state.machine) return;
  const snap = currentSnapshot();
  renderHeader(snap);
  renderRename(snap);
  renderRob(snap);
  renderStations(snap);
  renderPipeline(snap);
  renderTimeline();
  renderStats(snap);
  renderReport(snap);
  renderEvents();
  renderButtons(snap);
}

function renderHeader(snap) {
  const cycleText = snap.kind === 'setup' ? '复位' : snap.kind === 'replace' ? '换段' : '周期';
  $('cycleBadge').innerHTML = `<b>${snap.kind === 'setup' ? 0 : snap.cycle}</b><span>${cycleText}</span>`;
  $('snapIndex').textContent = `${state.viewIndex + 1} / ${state.machine.timeline.length}`;
  const mode = state.readonly ? 'readonly' : isLive() ? 'live' : 'history';
  const modeEl = $('viewMode');
  modeEl.textContent = mode === 'live' ? '实时执行（最新快照）' : mode === 'history' ? '历史快照（只读回看）' : '只读：保存的时间线';
  modeEl.className = `status-pill ${mode === 'live' ? 'run' : 'warn'}`;
  $('pcLabel').textContent = snap.pc ?? 'END';
  $('nextTagLabel').textContent = snap.nextTag ?? '—';
  const notice = $('replaceNotice');
  if (snap.replaced) {
    notice.style.display = '';
    notice.innerHTML =
      `<b>${escapeHtml(snap.replaced.reason)}</b>：已清空 ${snap.replaced.discardedRob.length} 项 ROB、` +
      `${snap.replaced.discardedTraps.length} 条挂起 TRAP、${snap.replaced.discardedQueue.length} 条队列项；` +
      `${snap.replaced.keepArchitecturalState
        ? '重命名表回到已提交状态，架构寄存器保留已提交结果。'
        : '架构寄存器同时复位为初值。'}`;
  } else {
    notice.style.display = 'none';
  }
}

function srcChips(sources) {
  return sources
    .map((s) => {
      if (s.kind === 'imm') return `<span class="chip arch">${escapeHtml(s.name)}=${escapeHtml(s.display)}</span>`;
      if (s.kind === 'arch') {
        return `<span class="chip arch">${escapeHtml(s.name)}=${escapeHtml(s.reg)}@${escapeHtml(s.value)}</span>`;
      }
      if (s.ready) {
        return `<span class="chip ready">${escapeHtml(s.name)} ← ${escapeHtml(s.tag)}=${escapeHtml(s.value)}</span>`;
      }
      return `<span class="chip wait">${escapeHtml(s.name)} 等待 ${escapeHtml(s.tag)}</span>`;
    })
    .join('');
}

function renderRename(snap) {
  $('renameGrid').innerHTML = REGISTER_NAMES.map((reg) => {
    const mapping = snap.rename[reg];
    const isRob = mapping.startsWith('#');
    return `<div class="rename-cell">
      <div class="reg">${reg}</div>
      <div class="map ${isRob ? 'rob' : 'arch'}">${escapeHtml(mapping)}</div>
      <div class="val">架构值 ${escapeHtml(snap.arch[reg])}</div>
    </div>`;
  }).join('');
}

function renderRob(snap) {
  const rows = [];
  const cap = snap.robCapacity;
  for (let i = 0; i < cap; i += 1) {
    const entry = snap.rob[i];
    if (!entry) {
      rows.push(`<div class="rob-row empty"><span class="tag">空</span><span class="pc">ROB 项 ${i}</span><span class="body">—</span><span class="right"></span></div>`);
      continue;
    }
    const head = i === 0;
    const stateClass = entry.trapArmed
      ? 'state-trap'
      : entry.state === 'done'
        ? 'state-done'
        : entry.state === 'busy'
          ? 'state-busy'
          : 'state-pending';
    rows.push(`<div class="rob-row ${head ? 'head' : ''}">
      <span class="tag">${escapeHtml(entry.tag)}</span>
      <span class="pc" title="${escapeHtml(entry.pc)}">${escapeHtml(entry.pc)}</span>
      <span class="body">
        <div class="text">${escapeHtml(entry.text)}${entry.dest ? ` <span class="chip tag">→ ${escapeHtml(entry.dest)}@${escapeHtml(entry.tag)}</span>` : ''}</div>
        <div class="srcs">${srcChips(entry.sources) || '<span class="hint">无源操作数</span>'}</div>
      </span>
      <span class="right">
        <span class="state ${stateClass}">${escapeHtml(entry.stateText)}</span>
        ${entry.value !== null ? `<span class="value">结果 ${escapeHtml(entry.value)}</span>` : ''}
        <span class="rob-cap">${head ? '队首 · 下一提交' : ''}</span>
      </span>
    </div>`);
  }
  $('robList').innerHTML = rows.join('');
  const count = $('robCount');
  count.textContent = `${snap.rob.length} / ${cap}`;
  count.className = `status-pill ${snap.rob.length >= cap ? 'bad' : snap.rob.length > 0 ? 'run' : ''}`;
}

function renderStations(snap) {
  $('stationList').innerHTML = snap.stations
    .map((st) => {
      if (!st.tag) {
        return `<div class="station empty"><div class="head"><span class="name">${escapeHtml(st.name)} 保留站</span><span>空</span></div></div>`;
      }
      const busy = st.state.startsWith('执行中');
      return `<div class="station ${busy ? 'busy' : ''}">
        <div class="head"><span class="name">${escapeHtml(st.name)} 保留站</span><span class="owner">${escapeHtml(st.tag)}</span></div>
        <div class="op">${escapeHtml(st.text)} <span class="hint">${escapeHtml(st.state)}</span></div>
        <div class="srcs">${srcChips(st.sources)}</div>
        ${busy ? `<div class="rem">剩余 ${st.remaining} 周期</div>` : ''}
      </div>`;
    })
    .join('');
  const use = $('stationUse');
  use.textContent = `${snap.stations.filter((s) => s.tag).length} / ${snap.stations.length}`;
  use.className = `status-pill ${snap.stations.every((s) => s.tag) ? 'warn' : ''}`;
}

function renderPipeline(snap) {
  if (snap.kind === 'setup') {
    $('pipelineGrid').innerHTML = '<p class="hint">复位快照：机器处于初始状态，按“单步前进”开始取指。</p>';
    $('eventCount').textContent = '0 条活动';
    return;
  }
  const items = [];
  for (const c of snap.commits) {
    const kind = c.kind === 'trap' ? 'ev-report' : c.kind === 'branch-mispredict' ? 'ev-squash' : 'ev-commit';
    items.push(`<span class="${kind}">提交 ${escapeHtml(c.tag)}（ROB 队首）：${escapeHtml(c.detail)}${
      c.wrote ? `；架构 ${escapeHtml(c.wrote.reg)}=${escapeHtml(c.wrote.value)} 生效` : ''
    }</span>`);
  }
  for (const s of snap.squashes) {
    items.push(
      `<span class="ev-squash">回退：${escapeHtml(s.reason)}</span>` +
        `<div class="squash-detail">丢弃 ${s.victims.length} 条${
          s.victims.length
            ? `：${s.victims
                .map((v) => `<span class="chip bad">${escapeHtml(v.tag)} ${escapeHtml(v.text)}${v.trapArmed ? '（TRAP 已挂起）' : ''}</span>`)
                .join(' ')}`
            : ''
        }${
          s.exception
            ? '；异常已在队首提交，PC 停在出错指令并停机'
            : s.redirect
              ? `；取指重定向到 ${escapeHtml(s.redirect.label)}`
              : ''
        }</div>` +
        (s.mappingChanges.length
          ? `<div class="squash-detail">重命名恢复：${escapeHtml(s.mappingChanges.join('；'))}</div>`
          : ''),
    );
  }
  if (snap.fetchRedirect && !snap.squashes.some((s) => s.redirect)) {
    items.push(`<span class="ev-squash">取指重定向 → ${escapeHtml(snap.fetchRedirect.label)}</span>`);
  }
  for (const c of snap.completions) {
    if (c.kind === 'trap') {
      items.push(`<span class="ev-trap">执行完成 ${escapeHtml(c.tag)}：TRAP 异常挂起；尚未成为队首，不报告</span>`);
    } else if (c.kind === 'branch') {
      items.push(
        `<span class="ev-complete">执行完成 ${escapeHtml(c.tag)}：分支${c.branch.taken ? '跳转' : '不跳转'}到 ${escapeHtml(c.branch.targetLabel)}` +
          `${c.branch.mispredict ? '，与预测（不跳转）不符，等提交时回退' : '，与预测一致'}</span>`,
      );
    } else {
      items.push(`<span class="ev-complete">写回 ${escapeHtml(c.tag)}：${escapeHtml(c.reg)}=${escapeHtml(c.value)}（只写 ROB，未生效）</span>`);
      for (const w of c.woken) {
        items.push(
          `<span class="ev-complete">　唤醒：<span class="chip ready">${escapeHtml(w.station)}.${escapeHtml(w.consumer)}.${escapeHtml(w.operand)} ← ${escapeHtml(w.tag)}</span></span>`,
        );
      }
    }
  }
  for (const s of snap.executeStart) {
    items.push(`<span class="ev-complete">开始执行 ${escapeHtml(s.tag)}（${escapeHtml(s.station)}，延迟 ${s.latency} 周期）</span>`);
  }
  for (const i of snap.issue) {
    items.push(
      `<span class="ev-issue">发射 ${escapeHtml(i.tag)} → ${escapeHtml(i.station)}：${escapeHtml(i.text)}` +
        `${i.renamed ? ` <span class="chip tag">${escapeHtml(i.renamed)}</span>` : ''}</span>`,
    );
  }
  for (const f of snap.fetch) {
    items.push(`<span class="ev-issue">取指 ${escapeHtml(f.pc)} → 译码队列：${escapeHtml(f.text)}</span>`);
  }
  for (const st of snap.stalls) {
    items.push(`<span class="ev-stall">停顿（${escapeHtml(st.stage)}）：${escapeHtml(st.detail)}</span>`);
  }
  $('pipelineGrid').innerHTML = items.join('<br>') || '<p class="hint">本周期各阶段均无活动。</p>';
  $('eventCount').textContent = `${items.length} 条活动`;
}

function renderTimeline() {
  const tl = state.machine.timeline;
  $('timelineBody').innerHTML = tl
    .map((snap, index) => {
      const cls = index === state.viewIndex ? 'this-cycle' : '';
      if (snap.kind === 'setup') {
        return `<tr class="${cls}"><td class="mono">复位</td><td class="mono">—</td>` +
          `<td><span class="ev">初始化：重命名表指向架构值，ROB / 保留站 / 译码队列为空</span></td>` +
          `<td class="mono">0</td><td class="mono">0/${snap.robCapacity}</td><td class="mono">—</td><td class="mono">—</td></tr>`;
      }
      if (snap.kind === 'replace') {
        return `<tr class="${cls}"><td class="mono">换段@${snap.cycle}</td><td class="mono">${escapeHtml(snap.pc)}</td>` +
          `<td><span class="ev ev-squash">${escapeHtml(snap.replaced?.reason ?? '换段')}：清空 ${snap.replaced?.discardedRob?.length ?? 0} 项 ROB / ` +
          `${snap.replaced?.discardedTraps?.length ?? 0} 条挂起 TRAP / ${snap.replaced?.discardedQueue?.length ?? 0} 条队列项` +
          `${snap.replaced?.keepArchitecturalState === false ? '；架构寄存器复位' : '；保留已提交架构结果'}</span></td>` +
          `<td class="mono">0</td><td class="mono">0/${snap.robCapacity}</td><td class="mono">—</td><td class="mono">${escapeHtml(snap.arch?.r1 ?? '')}</td></tr>`;
      }
      const events = [];
      for (const f of snap.fetch) events.push(`<span class="ev ev-issue">取指 ${escapeHtml(f.pc)}</span>`);
      for (const i of snap.issue) events.push(`<span class="ev ev-issue">发射 ${escapeHtml(i.tag)}@${escapeHtml(i.station)}</span>`);
      for (const c of snap.completions) {
        const label = c.kind === 'trap' ? '完成(TRAP挂起)' : c.kind === 'branch' ? '完成(分支)' : '完成';
        events.push(`<span class="ev ev-complete">${label} ${escapeHtml(c.tag)}</span>`);
      }
      for (const c of snap.commits) {
        const kind = c.kind === 'trap' ? 'ev-report' : c.kind === 'branch-mispredict' ? 'ev-squash' : 'ev-commit';
        const label = c.kind === 'trap' ? '提交(TRAP→异常)' : c.kind === 'branch-mispredict' ? '提交(分支→回退)' : '提交';
        events.push(`<span class="ev ${kind}">${label} ${escapeHtml(c.tag)}</span>`);
      }
      for (const s of snap.squashes) {
        events.push(
          `<span class="ev ev-squash">丢弃 ${escapeHtml(s.victims.map((v) => v.tag).join(' ') || '无')}${
            s.exception ? '·停机(PC=出错指令)' : ''
          }</span>`,
        );
      }
      for (const st of snap.stalls) events.push(`<span class="ev ev-stall">停顿·${escapeHtml(st.kind)}</span>`);
      const robText = snap.rob.length ? snap.rob.map((r) => `${r.tag}:${r.stateText}`).join(' / ') : '空';
      return `<tr class="${cls}"><td class="mono">${snap.cycle}</td><td class="mono">${escapeHtml(snap.pc)}</td>` +
        `<td>${events.join('') || '<span class="hint">无活动</span>'}</td>` +
        `<td class="mono">${snap.rob.length}</td><td class="mono">${escapeHtml(robText)}</td>` +
        `<td class="mono">${escapeHtml(snap.rename.r1 ?? '')}</td><td class="mono">${escapeHtml(snap.arch.r1 ?? '')}</td></tr>`;
    })
    .join('');
  $('timelineCount').textContent = `${tl.length} 个快照`;
}

function renderStats(snap) {
  const summary = typeof state.machine.summary === 'function' ? state.machine.summary() : {};
  const finished = snap.finished || snap.halted;
  const stats = [
    ['已提交指令', snap.commitCount ?? 0, ''],
    ['已提交标签', (snap.committedTags ?? []).join(' ') || '—', 'mono'],
    ['ROB 峰值', snap.maxRobOccupancy ?? summary.maxRobOccupancy ?? 0, ''],
    ['保留站占用', `${snap.stations.filter((s) => s.tag).length}/${snap.stations.length}`, ''],
    ['分支错预测', snap.branchMispredicts ?? summary.branchMispredicts ?? 0, 'warn'],
    ['丢弃条数', snap.squashCount ?? summary.squashedCount ?? 0, ''],
    ['异常报告', snap.trapReported ? '已报告' : finished ? '无' : '未报告', snap.trapReported ? 'bad' : finished ? 'ok' : 'warn'],
  ];
  $('statsGrid').innerHTML = stats
    .map(([k, v, cls]) => `<div class="stat"><div class="k">${k}</div><div class="v ${cls}">${escapeHtml(v)}</div></div>`)
    .join('');
}

function renderReport(snap) {
  const box = $('reportBox');
  const report = snap.report ?? { status: 'pending', message: '尚无已提交异常' };
  const traps = snap.traps ?? [];
  let extra = '';
  if (traps.length) {
    extra = `<br><span class="hint">ROB 中的 TRAP：${traps
      .map((t) => `${t.tag}${t.armed ? '（执行完成，异常挂起）' : '（未执行完成）'}${t.isHead ? '（队首）' : ''}`)
      .join('；')}</span>`;
  }
  if (report.status === 'reported') {
    box.className = 'report-box reported';
    box.innerHTML =
      `<b>已报告精确异常</b>：${escapeHtml(report.label)}（指令 #${report.index}，${escapeHtml(report.pc)}）` +
      `在周期 ${report.cycle} 成为 ROB 队首并提交。<br>${escapeHtml(report.message)}${extra}`;
  } else if (report.status === 'pending') {
    box.className = 'report-box pending';
    box.innerHTML =
      `<b>未报告异常</b>：TRAP 执行完成只把异常挂起；必须成为 ROB 队首并提交后才报告。当前仍无提交异常。${extra}`;
  } else {
    box.className = 'report-box none';
    box.innerHTML = `<b>无异常</b>：${escapeHtml(report.message)}${extra}`;
  }
}

function renderEvents() {
  const log = [];
  for (let i = 0; i <= state.viewIndex; i += 1) {
    const s = state.machine.timeline[i];
    if (s.kind === 'setup') {
      log.push(`<div class="e"><span class="c">复位</span>${escapeHtml((s.events ?? [])[0]?.detail ?? '')}</div>`);
      continue;
    }
    for (const e of s.events ?? []) {
      let cls = '';
      if (e.type.includes('trap') || e.type.includes('flush')) cls = 'ev-squash';
      else if (e.type === 'branch-redirect') cls = 'ev-squash';
      else if (e.type === 'commit-write') cls = 'ev-commit';
      else if (e.type === 'rename') cls = 'ev-issue';
      else if (e.type === 'wakeup') cls = 'ev-complete';
      log.push(
        `<div class="e"><span class="c">${s.kind === 'replace' ? '换段' : s.cycle}</span>` +
          `<span class="${cls}">${escapeHtml(e.detail)}</span></div>`,
      );
    }
  }
  $('eventLog').innerHTML = log.join('') || '<div class="e hint">暂无事件</div>';
  $('eventLog').scrollTop = $('eventLog').scrollHeight;
}

function renderButtons(snap) {
  const finished = Boolean(snap.finished || snap.halted);
  const latest = atLatest();
  $('btnStep').disabled = false;
  $('btnBack').disabled = state.viewIndex <= 0;
  $('btnRun').disabled = state.readonly || (finished && latest);
  $('btnPlay').disabled = state.readonly && latest;
  $('btnApply').disabled = false;
  $('btnReplace').disabled = state.readonly;
  $('btnSave').disabled = state.readonly;
  $('btnReplaySaved').disabled = !state.savedRecord;
  $('btnShowSaved').disabled = !state.savedRecord;
  const slider = $('snapSlider');
  slider.max = Math.max(state.machine.timeline.length - 1, 0);
  slider.value = state.viewIndex;
}

/* ------------------------------------------------------------------ */
/* 装配                                                                */
/* ------------------------------------------------------------------ */

function applyScenario() {
  const select = $('scenarioSelect');
  const scenario = state.scenarios[Number(select.value)] ?? state.scenarios[0];
  setEditor(scenario.program.join('\n'));
  const base = configFromForm();
  const next = {
    ...base,
    ...(scenario.config ?? {}),
    latencies: { ...base.latencies, ...(scenario.config?.latencies ?? {}) },
    initialRegisters: { ...base.initialRegisters, ...(scenario.config?.initialRegisters ?? {}) },
  };
  writeConfigForm(next);
  $('scenarioDesc').textContent = scenario.description;
  $('scenarioExpected').textContent = describeExpectations(scenario.expectations);
  // 用一个普通按钮式链接载入并复位，避免嵌套点击处理。
  $('scenarioLink').onclick = () => resetView(false, `载入材料：${scenario.title}`);
}

function describeExpectations(exp = {}) {
  const parts = [];
  if (exp.trapReported !== undefined) parts.push(exp.trapReported ? '应报告 TRAP 异常' : '不应报告 TRAP 异常');
  if (exp.trapIndex !== undefined) parts.push(`异常位置为指令 #${exp.trapIndex}`);
  if (exp.committedProgramIndices) parts.push(`提交指令序号 ${exp.committedProgramIndices.join(', ')}`);
  if (exp.discardedArmedTraps?.length) parts.push(`已挂起但被丢弃的 TRAP ${exp.discardedArmedTraps.join(' ')}`);
  if (exp.finalArch) parts.push(`最终架构值 ${Object.entries(exp.finalArch).map(([r, v]) => `${r}=${v}`).join('，')}`);
  if (exp.maxStationUse !== undefined) parts.push(`保留站占用上限 ${exp.maxStationUse}`);
  if (exp.branchMispredicts !== undefined) parts.push(`分支错预测 ${exp.branchMispredicts} 次`);
  return parts.join('；') || '—';
}

function init() {
  writeConfigForm(START_CONFIG);
  $('scenarioSelect').innerHTML = state.scenarios
    .map((s, i) => `<option value="${i}">${escapeHtml(s.title)}</option>`)
    .join('');
  $('scenarioSelect').value = '0';
  applyScenario();

  $('programEditor').addEventListener('input', updateProgramSummary);
  $('btnApply').addEventListener('click', () => resetView(false, '载入编辑器中的程序'));
  $('btnReplace').addEventListener('click', changeProgram);
  $('btnStep').addEventListener('click', stepOnce);
  $('btnBack').addEventListener('click', stepBack);
  $('btnRun').addEventListener('click', runToEnd);
  $('btnPlay').addEventListener('click', togglePlay);
  $('btnSave').addEventListener('click', saveRecord);
  $('btnReplaySaved').addEventListener('click', replaySaved);
  $('btnReplaySaved').disabled = true;
  $('btnShowSaved').addEventListener('click', showSavedTimeline);
  $('btnShowSaved').disabled = true;
  $('btnLoadFile').addEventListener('click', () => $('recordFile').click());
  $('recordFile').addEventListener('change', (event) => {
    const file = event.target.files?.[0];
    if (file) loadRecordFile(file);
    event.target.value = '';
  });
  $('scenarioSelect').addEventListener('change', applyScenario);
  $('snapSlider').addEventListener('input', () => {
    stopPlay();
    state.viewIndex = Number($('snapSlider').value);
    renderAll();
  });
  document.addEventListener('keydown', (event) => {
    if (event.target.tagName === 'TEXTAREA' || event.target.tagName === 'INPUT' || event.target.tagName === 'SELECT') return;
    if (event.key === 'n' || event.key === ' ') {
      event.preventDefault();
      stepOnce();
    } else if (event.key === 'b') {
      stepBack();
    } else if (event.key === 'r') {
      runToEnd();
    }
  });

  // 先载入材料程序并进入实时执行，停在复位快照。
  resetView(false, '初始载入');
  state.viewIndex = 0;
  renderAll();
}

if (document.readyState === 'loading') {
  document.addEventListener('DOMContentLoaded', init);
} else {
  init();
}
