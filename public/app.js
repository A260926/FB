// public/app.js
// 播报调试台前端：驱动 src/core.mjs 的纯状态机，把 effects 分别呈现为
// “语义通知/合并原因”视图与“aria-live 写入记录”，并把 speak 写入两个固定
// live-region 节点。本文件不使用任何第三方依赖。
import { createAnnouncer, send } from '/core.mjs';

const $ = (id) => document.getElementById(id);

const esc = (v) =>
  String(v ?? '').replace(/[&<>"']/g, (c) => ({
    '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;',
  }[c]));

const CAUSE_LABEL = {
  notify: '新通知立即开播',
  queue: '队列 FIFO 轮到',
  preempt: 'assertive 抢占',
  'resume-latest': '被打断后恢复：读同实体最新状态',
  'resume-replay': '被打断后恢复：无更新，从头重播',
};

const STATUS_LABEL = {
  received: '已接收',
  queued: '待播',
  speaking: '播报中',
  done: '已结束',
  interrupted: '被打断',
  superseded: '被高 revision 取代',
  'terminal-removed': '被终态删除',
  suppressed: '内联已呈现·抑制',
  stale: '过期 revision',
};

const state = {
  ann: createAnnouncer(),
  scene: { id: 'fixture-demo', name: 'fixture-demo', steps: [] },
  stepIndex: 0, // 已执行步骤数（下一个要执行的下标）
  playing: false,
  timer: null,
  stepMs: 700,
  mirror: true,
  writes: [], // effects / 写入日志（最新在前）
  writeSeq: 0,
  regionToken: { polite: 0, assertive: 0 },
  sceneList: [],
  formRevision: 1,
  bgSeq: 0,
};

const liveNodes = {
  polite: $('live-polite'),
  assertive: $('live-assertive'),
};
const lastTextNodes = {
  polite: $('last-polite-text'),
  assertive: $('last-assertive-text'),
};

// ---------- 核心派发与 effects 落地 ----------

function dispatch(event) {
  const result = send(state.ann, event);
  state.ann = result.state;
  for (const effect of result.effects) applyEffect(effect);
  render();
  return result;
}

function applyEffect(effect) {
  state.writeSeq += 1;
  const entry = {
    seq: state.writeSeq,
    time: new Date().toLocaleTimeString('zh-CN', { hour12: false }),
    ...effect,
  };
  state.writes.unshift(entry);
  if (state.writes.length > 200) state.writes.pop();

  if (effect.type === 'speak') {
    writeLiveRegion(effect.priority, effect.text);
  }
}

// 把一段文字写入固定的 live 区域节点。节点本身永不替换；
// 相同文本重播时用“清空 + 下一帧写回”制造可观察的 mutation（尽力触发重复播报）。
function writeLiveRegion(priority, text) {
  const region = priority === 'assertive' ? 'assertive' : 'polite';
  const node = liveNodes[region];
  const token = ++state.regionToken[region];
  lastTextNodes[region].textContent = text;
  if (!state.mirror) return;
  if (node.textContent === text) {
    node.textContent = '';
    requestAnimationFrame(() => {
      if (state.regionToken[region] === token) node.textContent = text;
    });
  } else {
    node.textContent = text;
  }
}

function clearLiveRegions() {
  for (const region of ['polite', 'assertive']) {
    state.regionToken[region] += 1;
    liveNodes[region].textContent = '';
    lastTextNodes[region].textContent = '（尚未写入）';
  }
}

// ---------- 渲染：当前通知 / 队列 / 原因 ----------

function lastSpeakTrace(utteranceId) {
  for (let i = state.ann.trace.length - 1; i >= 0; i -= 1) {
    const t = state.ann.trace[i];
    if (t.t === 'speak' && t.utteranceId === utteranceId) return t;
  }
  return null;
}

function renderCurrent() {
  const c = state.ann.current;
  const box = $('current-card');
  if (!c) {
    box.innerHTML = '<p class="empty">空闲：当前没有正在播报的 utterance。发送 notify、执行脚本步骤，或用“播报结束”确认上一段后查看推进。</p>';
  } else {
    const rec = state.ann.records[c.id];
    const notice = rec?.notice ?? {};
    const speakTrace = lastSpeakTrace(c.utteranceId);
    box.innerHTML = `
      <div class="current-head">
        <span class="badge priority-${esc(c.priority)}">${c.priority === 'assertive' ? 'assertive · 紧急抢占' : 'polite · 礼貌排队'}</span>
        <span class="utterance-id">utteranceId：<code>${esc(c.utteranceId)}</code></span>
      </div>
      <p class="current-text">${esc(c.text)}</p>
      <dl class="current-meta">
        <dt>notice id</dt><dd><code>${esc(c.id)}</code></dd>
        <dt>entity / revision</dt><dd>${esc(notice.entity)} / r${esc(notice.revision)}</dd>
        <dt>kind / source</dt><dd>${esc(notice.kind)} / ${esc(notice.source)}${notice.errorId ? ` / errorId=${esc(notice.errorId)}` : ''}</dd>
        <dt>本段起因</dt><dd>${esc(CAUSE_LABEL[speakTrace?.cause] ?? speakTrace?.cause ?? '—')}</dd>
      </dl>`;
  }
  const doneBtn = $('done-btn');
  doneBtn.disabled = !c;
  doneBtn.textContent = c ? `🔔 播报结束（done ${c.utteranceId}）` : '🔔 播报结束（done）';
}

function renderQueue() {
  const q = state.ann.queue;
  $('queue-count').textContent = q.length ? `（${q.length} 条）` : '';
  const ol = $('queue-list');
  if (!q.length) {
    ol.innerHTML = '<li class="empty">待播队列为空。</li>';
    return;
  }
  ol.innerHTML = q
    .map((id, i) => {
      const n = state.ann.records[id]?.notice;
      if (!n) return '';
      return `<li class="queue-item">
        <span class="queue-pos">${i + 1}</span>
        <span class="badge kind-${esc(n.kind)}">${esc(n.kind)}</span>
        <span class="q-text" title="${esc(n.text)}">${esc(n.text)}</span>
        <span class="q-id"><code>${esc(id)}</code> · ${esc(n.entity)} r${esc(n.revision)} · <span class="badge priority-${esc(n.priority)}">${esc(n.priority)}</span></span>
      </li>`;
    })
    .join('');
}

const REASON_TYPES = new Set([
  'suppress', 'stale-revision', 'supersede', 'terminal-remove',
  'interrupt', 'resume', 'done-stale', 'same-text-different-entity',
]);

function traceLine(t) {
  switch (t.t) {
    case 'suppress':
      return { cls: 'r-suppress', title: '抑制 suppressed', body: `${esc(t.id)} 的 errorId=<code>${esc(t.errorId)}</code> 已由焦点控件 aria-describedby 呈现：${esc(t.detail || '')}` };
    case 'stale-revision':
      return { cls: 'r-stale', title: '过期丢弃', body: `${esc(t.id)}（${esc(t.entity)} r${esc(t.revision)}）晚于已见 r${esc(t.knownRevision)}，不入队。` };
    case 'supersede':
      return { cls: 'r-merge', title: '高 revision 取代', body: `<code>${esc(t.removedId)}</code>（${esc(t.entity)} r${esc(t.removedRevision)}，未开播）被 <code>${esc(t.byId)}</code>（r${esc(t.byRevision)}）取代。` };
    case 'terminal-remove':
      return { cls: 'r-merge', title: '终态删除未播进度', body: `<code>${esc(t.removedId)}</code>（${esc(t.entity)} r${esc(t.removedRevision)}）被终态 <code>${esc(t.byId)}</code>（${esc(t.terminalKind)} r${esc(t.byRevision)}）从队列删除。` };
    case 'interrupt':
      return { cls: 'r-interrupt', title: 'assertive 抢占', body: `<code>${esc(t.id)}</code>（${esc(t.priority)} / ${esc(t.utteranceId)}）被 <code>${esc(t.byId)}</code> 立即打断；已播历史保留。` };
    case 'resume':
      return {
        cls: 'r-resume',
        title: t.mode === 'latest' ? '恢复时读最新状态' : '恢复时从头重播',
        body: t.mode === 'latest'
          ? `被打断的 <code>${esc(t.interruptedId)}</code> 恢复时改读同实体最新通知 <code>${esc(t.usedId)}</code>，不重播旧文本。`
          : `被打断的 <code>${esc(t.interruptedId)}</code> 之后没有更新，使用新 utteranceId 重播一次。`,
      };
    case 'done-stale':
      return { cls: 'r-stale', title: '迟到 done 已忽略', body: `done 的 <code>${esc(t.utteranceId)}</code> 与当前 <code>${esc(t.currentUtteranceId ?? '—')}</code> 不匹配，不结束新播报。` };
    case 'same-text-different-entity':
      return { cls: 'r-info', title: '同文不同实体·不去重', body: `<code>${esc(t.id)}</code>（${esc(t.entity)}）与 <code>${esc(t.otherId)}</code>（${esc(t.otherEntity)}）文本相同但实体不同，两条都保留。` };
    default:
      return null;
  }
}

function renderReasons() {
  const ul = $('reasons-list');
  const items = state.ann.trace.filter((t) => REASON_TYPES.has(t.t));
  if (!items.length) {
    ul.innerHTML = '<li class="empty">暂无合并/抑制/抢占事件。执行序列或手动操作后，这里会解释每条通知的去向。</li>';
    return;
  }
  ul.innerHTML = items
    .slice(-60)
    .reverse()
    .map((t) => {
      const line = traceLine(t);
      if (!line) return '';
      return `<li class="reason-item ${line.cls}"><span class="r-title">${line.title}</span><span class="r-detail">${line.body}</span></li>`;
    })
    .join('');
}

function renderRecords() {
  const box = $('records-list');
  if (!state.ann.notices.length) {
    box.innerHTML = '<p class="empty">还没有收到通知。</p>';
    return;
  }
  box.innerHTML = state.ann.notices
    .map((n) => {
      const r = state.ann.records[n.id];
      const plays = (r?.plays ?? [])
        .map((p) => `${esc(p.utteranceId)}→${p.ended === 'done' ? 'done' : p.ended === 'interrupt' ? 'interrupt' : '未结束'}`)
        .join('；');
      return `<div class="record-item">
        <div class="record-top">
          <span class="record-id">${esc(n.id)}</span>
          <span class="badge kind-${esc(n.kind)}">${esc(n.kind)}</span>
          <span class="badge priority-${esc(n.priority)}">${esc(n.priority)}</span>
          <span class="status-badge status-${esc(r?.status ?? 'received')}">${esc(STATUS_LABEL[r?.status] ?? r?.status ?? '?')}</span>
        </div>
        <div class="record-text">${esc(n.text)}</div>
        <div class="record-meta">entity=${esc(n.entity)} · revision=${esc(n.revision)} · source=${esc(n.source)}${n.errorId ? ` · errorId=${esc(n.errorId)}` : ''} · at=${esc(n.at ?? '—')} · 到达#${r?.arrivalSeq ?? '?'}</div>
        ${r?.mergeReason ? `<div class="record-reason">↳ ${esc(r.mergeDetail || r.mergeReason)}</div>` : ''}
        ${plays ? `<div class="record-plays">播放记录：${plays}</div>` : ''}
      </div>`;
    })
    .join('');
}

function renderWrites() {
  const ul = $('writes-list');
  if (!state.writes.length) {
    ul.innerHTML = '<li class="empty">尚无 effect。speak 会在这里记录目标区域与 utteranceId；interrupt / suppress 也会留痕。</li>';
    return;
  }
  ul.innerHTML = state.writes
    .slice(0, 80)
    .map((w) => {
      if (w.type === 'speak') {
        const region = w.priority === 'assertive' ? 'assertive' : 'polite';
        return `<li class="write-item w-speak-${region}">
          <div class="write-head">
            <span class="write-time">${esc(w.time)}</span>
            <span class="badge priority-${esc(w.priority)}">speak → #live-${region}</span>
            <span class="queue-id"><code>${esc(w.utteranceId)}</code> · notice <code>${esc(w.id)}</code></span>
          </div>
          <div class="write-detail">写入文字：${esc(w.text)}${state.mirror ? '（已写入固定节点）' : '（镜像关闭：仅记录意图）'}</div>
        </li>`;
      }
      if (w.type === 'interrupt') {
        return `<li class="write-item w-interrupt">
          <div class="write-head"><span class="write-time">${esc(w.time)}</span><span class="badge priority-assertive">interrupt</span><span class="queue-id">被打断 notice <code>${esc(w.id)}</code></span></div>
          <div class="write-detail">抢占效果：旧播报段立即终止（其旧 utteranceId 的迟到 done 将被忽略）。</div>
        </li>`;
      }
      return `<li class="write-item w-suppress">
        <div class="write-head"><span class="write-time">${esc(w.time)}</span><span class="badge status-suppressed">suppress</span><span class="queue-id">notice <code>${esc(w.id)}</code>${w.errorId ? ` · errorId=<code>${esc(w.errorId)}</code>` : ''}</span></div>
        <div class="write-detail">${esc(w.reason === 'inline-describedby' ? '内联错误已由 aria-describedby 呈现，不产生 speak，不写入 live 区域。' : '通知被抑制。')}</div>
      </li>`;
    })
    .join('');
}

// ---------- 渲染：序列编辑器 ----------

function field(label, fieldName, value, { type = 'text', full = false, options = null, placeholder = '', list = null } = {}) {
  const safeValue = esc(value);
  const control = options
    ? `<select data-field="${fieldName}">${options
        .map((o) => `<option value="${esc(o.value)}"${String(o.value) === String(value) ? ' selected' : ''}>${esc(o.label)}</option>`)
        .join('')}</select>`
    : type === 'textarea'
      ? `<textarea data-field="${fieldName}" rows="1" placeholder="${esc(placeholder)}">${safeValue}</textarea>`
      : `<input type="${type}" data-field="${fieldName}" value="${safeValue}" placeholder="${esc(placeholder)}"${list ? ` list="${esc(list)}"` : ''}>`;
  return `<label class="${full ? 'full' : ''}">${esc(label)}${control}</label>`;
}

function renderSteps() {
  const list = $('steps-list');
  const steps = state.scene.steps;
  if (!steps.length) {
    list.innerHTML = '<p class="empty">序列为空。用下方按钮添加 notify / focus / done 步骤，或载入内置脚本。</p>';
    return;
  }
  list.innerHTML = steps
    .map((step, i) => {
      const cls = i < state.stepIndex ? 'step-card step-done' : i === state.stepIndex ? 'step-card step-next' : 'step-card';
      let body = '';
      if (step.type === 'notify' && step.notice) {
        const n = step.notice;
        body = `<div class="step-fields">
          ${field('id', 'id', n.id)}
          ${field('entity', 'entity', n.entity)}
          ${field('revision', 'revision', n.revision, { type: 'number' })}
          ${field('kind', 'kind', n.kind, { options: ['progress', 'success', 'error', 'info'].map((v) => ({ value: v, label: v })) })}
          ${field('priority', 'priority', n.priority, { options: [{ value: 'polite', label: 'polite（礼貌）' }, { value: 'assertive', label: 'assertive（紧急）' }] })}
          ${field('at', 'at', n.at ?? 0, { type: 'number' })}
          ${field('source', 'source', n.source, { placeholder: 'upload / form', list: 'source-options' })}
          ${field('errorId（表单错误关联）', 'errorId', n.errorId ?? '')}
          ${field('text', 'text', n.text, { type: 'textarea', full: true })}
        </div>`;
      } else if (step.type === 'focus') {
        body = `<div class="step-fields">
          ${field('describedErrorIds（逗号分隔）', 'describedErrorIdsText', (step.describedErrorIds ?? []).join(', '), { full: true, placeholder: 'format, payment' })}
        </div>`;
      } else {
        body = `<p class="panel-hint" style="margin:0">执行时发送 <code>{type:'done', utteranceId: 当前播报的 utteranceId}</code>；若当时没有正在播报的段则跳过。${step.note ? esc(step.note) : ''}</p>`;
      }
      return `<div class="${cls}" data-i="${i}">
        <div class="step-head">
          <span class="step-index">步骤 ${i + 1}</span>
          <span class="step-type type-${esc(step.type)}">${esc(step.type)}</span>
          ${step.type === 'done' && step.note ? `<span class="step-note">${esc(step.note)}</span>` : ''}
          <span class="step-actions">
            <button class="btn tiny" type="button" data-action="step-up" data-i="${i}" title="上移">↑</button>
            <button class="btn tiny" type="button" data-action="step-down" data-i="${i}" title="下移">↓</button>
            <button class="btn tiny" type="button" data-action="step-delete" data-i="${i}" title="删除">✕</button>
          </span>
        </div>
        ${body}
      </div>`;
    })
    .join('');
}

function renderStateJson() {
  const snapshot = {
    current: state.ann.current,
    resume: state.ann.resume,
    queue: state.ann.queue,
    focus: state.ann.focus,
    entityRevision: state.ann.entityRevision,
    stats: state.ann.stats,
    trace: state.ann.trace,
  };
  $('state-json').textContent = JSON.stringify(snapshot, null, 2);
}

function renderTransport() {
  const total = state.scene.steps.length;
  $('play-btn').disabled = state.playing || total === 0;
  $('pause-btn').disabled = !state.playing;
  $('step-btn').disabled = state.stepIndex >= total;
  $('step-counter').textContent = `步骤 ${Math.min(state.stepIndex, total)} / ${total}`;
  const status = $('play-status');
  if (state.playing) status.textContent = '▶ 播放中（按脚本步骤推进）';
  else if (total > 0 && state.stepIndex >= total) status.textContent = '序列已完成';
  else if (state.stepIndex > 0) status.textContent = '已暂停 / 单步中';
  else status.textContent = '就绪';
}

function render() {
  renderCurrent();
  renderQueue();
  renderReasons();
  renderRecords();
  renderWrites();
  renderSteps();
  renderStateJson();
  renderTransport();
}

// ---------- 播放引擎（显式步骤事件，不做时长估算） ----------

function executeStep(step) {
  if (!step) return;
  if (step.type === 'notify') {
    dispatch({ type: 'notify', notice: step.notice });
  } else if (step.type === 'focus') {
    dispatch({ type: 'focus', describedErrorIds: step.describedErrorIds || [] });
  } else if (step.type === 'done') {
    if (state.ann.current) {
      dispatch({ type: 'done', utteranceId: state.ann.current.utteranceId });
    } else {
      setSceneStatus('done 步骤执行时没有正在播报的 utterance，已跳过该 done。');
    }
  }
}

function tick() {
  if (!state.playing) return;
  const steps = state.scene.steps;
  if (state.stepIndex >= steps.length) {
    pausePlayback();
    setSceneStatus('脚本播放完成。');
    render();
    return;
  }
  executeStep(steps[state.stepIndex]);
  state.stepIndex += 1;
  render();
  state.timer = setTimeout(tick, state.stepMs);
}

function play() {
  if (state.playing) return;
  if (state.scene.steps.length === 0) {
    setSceneStatus('序列为空，请先添加或载入场景。');
    return;
  }
  if (state.stepIndex >= state.scene.steps.length) {
    resetRuntime(false); // 重播：回到序列开头并清空运行时
  }
  state.playing = true;
  render();
  state.timer = setTimeout(tick, 120); // 首个步骤稍作停顿，便于观察初始渲染
}

function pausePlayback() {
  state.playing = false;
  if (state.timer) clearTimeout(state.timer);
  state.timer = null;
}

function stepOnce() {
  pausePlayback();
  const steps = state.scene.steps;
  if (state.stepIndex >= steps.length) return;
  executeStep(steps[state.stepIndex]);
  state.stepIndex += 1;
  render();
}

function resetRuntime(alsoRender = true) {
  pausePlayback();
  state.ann = createAnnouncer();
  state.writes = [];
  state.writeSeq = 0;
  state.stepIndex = 0;
  clearLiveRegions();
  if (alsoRender) render();
}

// ---------- 场景（服务端持久化） ----------

function setSceneStatus(msg, isOk = true) {
  const node = $('scene-status');
  node.textContent = msg;
  node.style.color = isOk ? 'var(--ok)' : '#ff9d9d';
}

function slugify(name) {
  return String(name || '')
    .toLowerCase()
    .replace(/[^a-z0-9]+/g, '-')
    .replace(/^-+|-+$/g, '')
    .slice(0, 48);
}

async function refreshSceneList(preselectId) {
  const res = await fetch('/api/scenes');
  if (!res.ok) throw new Error(`GET /api/scenes ${res.status}`);
  const data = await res.json();
  state.sceneList = data.scenes || [];
  const sel = $('scene-select');
  sel.innerHTML = state.sceneList
    .map((s) => `<option value="${esc(s.id)}">${esc(s.name)}（${s.stepCount} 步）</option>`)
    .join('');
  if (preselectId && state.sceneList.some((s) => s.id === preselectId)) sel.value = preselectId;
}

function applyScene(scene) {
  pausePlayback();
  state.scene = {
    id: scene.id || 'custom-scene',
    name: scene.name || '未命名场景',
    steps: Array.isArray(scene.steps) ? scene.steps : [],
  };
  $('scene-name').value = state.scene.name;
  resetRuntime(false);
  render();
  setSceneStatus(`已载入场景「${state.scene.name}」：${state.scene.steps.length} 个步骤。`);
}

async function loadSceneById(id) {
  const res = await fetch(`/api/scenes/${encodeURIComponent(id)}`);
  if (!res.ok) throw new Error(`GET /api/scenes/${id} ${res.status}`);
  const data = await res.json();
  applyScene(data.scene);
  $('scene-select').value = id;
}

function freshNotice(overrides = {}) {
  return {
    id: `n-${Date.now().toString(36)}-${Math.floor(Math.random() * 1e4)}`,
    entity: 'entity-demo',
    revision: 1,
    kind: 'progress',
    text: '新的模拟通知',
    priority: 'polite',
    at: Date.now(),
    source: 'manual',
    ...overrides,
  };
}

function builtinInlineScene() {
  return {
    id: 'inline-suppress',
    name: '内联错误抑制脚本（内置）',
    steps: [
      { type: 'focus', describedErrorIds: ['format'] },
      {
        type: 'notify',
        notice: {
          id: 'e1', entity: 'form', revision: 1, kind: 'error', text: '请选择格式',
          priority: 'assertive', at: 2, source: 'form', errorId: 'format',
        },
      },
      { type: 'focus', describedErrorIds: [] },
      {
        type: 'notify',
        notice: {
          id: 'e2', entity: 'form', revision: 2, kind: 'error',
          text: '请选择格式（仅支持 PNG / JPG / WebP）',
          priority: 'assertive', at: 4, source: 'form', errorId: 'format',
        },
      },
      { type: 'done' },
    ],
  };
}

async function loadFixtureOnly() {
  const res = await fetch('/fixtures/announcements.json');
  const data = await res.json();
  const scene = {
    id: 'fixtures-only',
    name: 'fixtures/announcements.json（仅 4 条通知）',
    steps: data.notices.map((notice) => ({ type: 'notify', notice })),
  };
  applyScene(scene);
}

async function loadDemoScript() {
  const res = await fetch('/fixtures/announcements.json');
  const data = await res.json();
  const steps = data.notices.map((notice) => ({ type: 'notify', notice }));
  steps.push(
    { type: 'done', note: '确认 e1 结束 → 恢复 upload-a 最新状态 a2' },
    { type: 'done', note: '确认 a2 结束 → b1（不同实体、相同文本）' },
    { type: 'done', note: '确认 b1 结束 → 队列清空' },
  );
  applyScene({ id: 'builtin-demo', name: '内置完整演示脚本（fixture + 3 个 done）', steps });
}

// ---------- 模拟表单与 aria-describedby / focus 联动 ----------

const form = $('demo-form');
const fmtSelect = $('fmt-select');
const errFormat = $('err-format');
const neutralInput = $('neutral-input');
const formStatus = $('form-status');

function describedErrorIdsOf(el) {
  const ids = (el.getAttribute('aria-describedby') || '').split(/\s+/).filter(Boolean);
  const result = [];
  for (const id of ids) {
    const node = document.getElementById(id);
    if (!node) continue;
    const errorId = node.dataset.errorId || id;
    const style = getComputedStyle(node);
    const visible = !node.hidden && style.display !== 'none' && style.visibility !== 'hidden';
    if (visible) result.push(errorId);
  }
  return result;
}

function sendFocusFromElement(el) {
  dispatch({ type: 'focus', describedErrorIds: describedErrorIdsOf(el) });
}

function setFormStatus(msg, ok = false) {
  formStatus.textContent = msg;
  formStatus.classList.toggle('ok', ok);
}

function showInlineFormatError(text) {
  errFormat.textContent = text;
  errFormat.hidden = false;
  fmtSelect.setAttribute('aria-invalid', 'true');
  fmtSelect.setAttribute('aria-describedby', 'err-format');
}

function hideInlineFormatError() {
  errFormat.hidden = true;
  fmtSelect.removeAttribute('aria-invalid');
}

function sendFormBackgroundError(revision, text, idSuffix) {
  state.bgSeq += 1;
  dispatch({
    type: 'notify',
    notice: {
      id: `form-bg-${idSuffix}-${state.bgSeq}`,
      entity: 'form',
      revision,
      kind: 'error',
      text,
      priority: 'assertive',
      at: Date.now(),
      source: 'form',
      errorId: 'format',
    },
  });
}

// 焦点进入表单内任意控件时，把当前 aria-describedby 可见错误 id 列表送给核心。
form.addEventListener('focusin', (e) => {
  if (e.target instanceof Element && e.target.closest('input, select, textarea, button')) {
    sendFocusFromElement(e.target);
  }
});

form.addEventListener('submit', (e) => {
  e.preventDefault();
  if (!fmtSelect.value) {
    const text = '请选择格式';
    showInlineFormatError(text);
    // 用户提交触发的标准校验流程：把焦点移到无效控件（调试台自身从不抢焦点）。
    fmtSelect.focus();
    sendFocusFromElement(fmtSelect); // 保证 focus 先于后台通知到达核心
    state.formRevision = 1;
    sendFormBackgroundError(1, text, 'r1');
    setFormStatus('校验未通过：内联错误已由 aria-describedby 呈现并聚焦格式控件；同 errorId 后台通知应显示 suppressed，live 区域不应重复播报。');
  } else {
    hideInlineFormatError();
    setFormStatus(`校验通过：已选择 ${fmtSelect.options[fmtSelect.selectedIndex].text}（演示，不发起上传）。`, true);
  }
});

$('focus-away-btn').addEventListener('click', () => {
  neutralInput.focus();
  sendFocusFromElement(neutralInput);
  setFormStatus('焦点已移到中性输入框：focus.describedErrorIds 为空；旧的被抑制错误不会补播。');
});

$('bg-resend-btn').addEventListener('click', () => {
  // 点击按钮本身会把焦点移到按钮上（无 describedby）；这里把焦点交回格式控件，
  // 使“当前焦点控件的 aria-describedby 正在呈现该内联错误”的前提成立，再重发。
  showInlineFormatError(errFormat.textContent || '请选择格式');
  fmtSelect.focus();
  sendFocusFromElement(fmtSelect);
  sendFormBackgroundError(state.formRevision, errFormat.textContent || '请选择格式', 'resend');
  setFormStatus('焦点已回到格式控件（aria-describedby=err-format 内联错误可见）并重发同 errorId 后台通知：该通知再次被标为 suppressed，不写入 live 区域。');
});

$('bg-newrev-btn').addEventListener('click', () => {
  const next = state.formRevision + 1;
  state.formRevision = next;
  const text = `请选择格式（revision ${next}：仅支持 PNG / JPG / WebP）`;
  showInlineFormatError(text); // 同步更新内联文案
  // 注意：不主动移动焦点；若焦点已离开格式控件（describedErrorIds 为空），新 revision 正常通知。
  sendFormBackgroundError(next, text, 'newrev');
  setFormStatus(`已发送 revision ${next} 的新错误通知；若焦点已离开且不再描述该错误，它会正常 speak 到 assertive 区域。`);
});

// ---------- 控件绑定 ----------

$('play-btn').addEventListener('click', play);
$('pause-btn').addEventListener('click', () => {
  pausePlayback();
  render();
});
$('step-btn').addEventListener('click', stepOnce);
$('reset-btn').addEventListener('click', () => {
  resetRuntime(true);
  setSceneStatus('运行时已重置：核心状态、写入日志与步骤指针归零（场景编辑保留）。');
});
$('done-btn').addEventListener('click', () => {
  if (state.ann.current) dispatch({ type: 'done', utteranceId: state.ann.current.utteranceId });
});
$('stale-done-btn').addEventListener('click', () => {
  dispatch({ type: 'done', utteranceId: `u-stale-${Date.now()}` });
  setSceneStatus('已发送一个不匹配的 done：若当前有播报，它不会结束当前段（见“原因”面板）。');
});
$('pace-select').addEventListener('change', (e) => {
  state.stepMs = Number(e.target.value) || 700;
});
$('mirror-toggle').addEventListener('change', (e) => {
  state.mirror = e.target.checked;
  renderWrites();
});

$('save-scene-btn').addEventListener('click', async () => {
  const name = $('scene-name').value.trim() || '未命名场景';
  const id = slugify(name) || `scene-${Date.now().toString(36)}`;
  state.scene.name = name;
  state.scene.id = id;
  try {
    const res = await fetch(`/api/scenes/${encodeURIComponent(id)}`, {
      method: 'PUT',
      headers: { 'content-type': 'application/json' },
      body: JSON.stringify({ name, steps: state.scene.steps }),
    });
    const data = await res.json();
    if (!res.ok) throw new Error(data.error || res.status);
    await refreshSceneList(id);
    setSceneStatus(`场景已保存：服务端 scenes/${id}.json（${state.scene.steps.length} 步）。`);
  } catch (err) {
    setSceneStatus(`保存失败：${err.message}（请确认 node server.mjs 正在运行）`, false);
  }
});

$('load-scene-btn').addEventListener('click', async () => {
  const id = $('scene-select').value;
  if (!id) return;
  try {
    await loadSceneById(id);
  } catch (err) {
    setSceneStatus(`加载失败：${err.message}`, false);
  }
});

$('delete-scene-btn').addEventListener('click', async () => {
  const id = $('scene-select').value;
  if (!id) return;
  if (!window.confirm(`确定删除服务端场景 ${id}？`)) return;
  try {
    const res = await fetch(`/api/scenes/${encodeURIComponent(id)}`, { method: 'DELETE' });
    if (!res.ok) throw new Error(`DELETE ${res.status}`);
    await refreshSceneList();
    setSceneStatus(`已删除场景 ${id}。`);
  } catch (err) {
    setSceneStatus(`删除失败：${err.message}`, false);
  }
});

$('load-fixture-btn').addEventListener('click', () => {
  loadFixtureOnly().catch((err) => setSceneStatus(`载入 fixture 失败：${err.message}`, false));
});
$('load-demo-btn').addEventListener('click', () => {
  loadDemoScript().catch((err) => setSceneStatus(`载入演示脚本失败：${err.message}`, false));
});
$('load-inline-btn').addEventListener('click', () => applyScene(builtinInlineScene()));

// 序列编辑器：字段提交（input 实时写入模型但不整体重绘，避免编辑丢焦点）。
document.addEventListener('input', (e) => {
  const target = e.target;
  if (!(target instanceof HTMLInputElement || target instanceof HTMLSelectElement || target instanceof HTMLTextAreaElement)) return;
  if (!target.dataset.field) return;
  const card = target.closest('.step-card');
  if (!card) return;
  const i = Number(card.dataset.i);
  const step = state.scene.steps[i];
  if (!step) return;
  const field = target.dataset.field;
  if (step.type === 'notify' && step.notice) {
    step.notice[field] = field === 'revision' || field === 'at' ? Number(target.value) : target.value;
  } else if (step.type === 'focus' && field === 'describedErrorIdsText') {
    step.describedErrorIds = target.value.split(/[,，\s]+/).map((s) => s.trim()).filter(Boolean);
  }
});

// 序列结构按钮（添加 / 上移 / 下移 / 删除），事件委托。
document.addEventListener('click', (e) => {
  const btn = e.target.closest('button[data-action]');
  if (!btn) return;
  const action = btn.dataset.action;
  if (action === 'add-notify') {
    state.scene.steps.push({ type: 'notify', notice: freshNotice() });
    renderSteps();
    return;
  }
  if (action === 'add-focus') {
    state.scene.steps.push({ type: 'focus', describedErrorIds: ['format'] });
    renderSteps();
    return;
  }
  if (action === 'add-done') {
    state.scene.steps.push({ type: 'done' });
    renderSteps();
    return;
  }
  const i = Number(btn.dataset.i);
  const steps = state.scene.steps;
  if (Number.isNaN(i) || !steps[i]) return;
  if (action === 'step-delete') {
    steps.splice(i, 1);
    if (i < state.stepIndex) state.stepIndex -= 1;
    state.stepIndex = Math.max(0, Math.min(state.stepIndex, steps.length));
    render();
  } else if (action === 'step-up' && i > 0) {
    [steps[i - 1], steps[i]] = [steps[i], steps[i - 1]];
    if (state.stepIndex === i) state.stepIndex = i - 1;
    else if (state.stepIndex === i - 1) state.stepIndex = i;
    render();
  } else if (action === 'step-down' && i < steps.length - 1) {
    [steps[i + 1], steps[i]] = [steps[i], steps[i + 1]];
    if (state.stepIndex === i) state.stepIndex = i + 1;
    else if (state.stepIndex === i + 1) state.stepIndex = i;
    render();
  }
});

// ---------- 启动 ----------

async function init() {
  render();
  try {
    await refreshSceneList('fixture-demo');
    await loadSceneById('fixture-demo');
  } catch (err) {
    // 服务未启动或接口异常时，仍提供内置脚本，页面核心功能可离线（通过静态服务器）使用。
    applyScene(builtinInlineScene());
    setSceneStatus(`场景服务不可用（${err.message}）；已载入内置抑制脚本。运行 node server.mjs 可保存场景。`, false);
  }
}

init();
